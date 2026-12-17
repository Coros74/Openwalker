// Linux host probe for the actual Android JNI transfer controller, without
// emulator or hardware. Run wifi-walk-smoke.sh against a secure CMake build.
#include "../app/src/main/cpp/wifi_walk_jni.cpp"
#include "../app/src/main/cpp/walker_jni.cpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>

namespace {
// Use a real JNI function table around host-owned string/pixel fixtures:
// exercise the exact launch and frame functions the Android Activity uses.
std::string jniError;
std::array<jint,kScreenWidth*kScreenHeight> drawn{};
const char* JNICALL getString(JNIEnv*,jstring input,jboolean*){
    return reinterpret_cast<const std::string*>(input)->c_str();
}
void JNICALL releaseString(JNIEnv*,jstring,const char*){}
jstring JNICALL newString(JNIEnv*,const char* text){
    jniError=text;
    return reinterpret_cast<jstring>(&jniError);
}
jsize JNICALL arrayLength(JNIEnv*,jarray){return drawn.size();}
void JNICALL setPixels(JNIEnv*,jintArray,jsize start,jsize count,const jint* data){
    std::copy_n(data,count,drawn.begin()+start);
}
JNINativeInterface_ jniTable{};
JNIEnv jni{&jniTable};
void initJni(){
    jniTable.GetStringUTFChars=getString;jniTable.ReleaseStringUTFChars=releaseString;
    jniTable.NewStringUTF=newString;jniTable.GetArrayLength=arrayLength;
    jniTable.SetIntArrayRegion=setPixels;
}
constexpr std::uint32_t ip=0x7f000001u,mask=0xff000000u;
std::uint64_t now(){return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count());}
void check(bool ok,const char* why){if(!ok){std::cerr<<"FAIL: "<<why<<'\n';std::exit(1);}}
template<class Step> void until(Step step,const char* why){
    const auto deadline=now()+10000;
    do{if(step())return;std::this_thread::sleep_for(std::chrono::milliseconds(2));}while(now()<deadline);
    check(false,why);
}
void pair(Flow& android,ConnectionPilot& host){
    until([&]{
        host.tick(now());android.tick(now());
        check(android.phase!=9&&host.state()!=PilotState::Error,"real TLS pairing remains healthy");
        if(host.state()!=PilotState::Confirm||android.phase!=5)return false;
        check(host.pairingCode()&&host.pairingCode()==android.pilot.pairingCode(),"matching committed pairing codes");
        check(host.approve(now()),"external game device approves");
        android.approve(now());return true;
    },"both devices displayed codes");
}
}
int main(int argc,char** argv){
    // Cold launch in a separate process, including the exact startup
    // functions that reopen the immutable wireless journal and session.
    if(argc==3&&std::string_view(argv[2])=="launch"){
        initJni();
        const std::string root=argv[1];
        auto jRoot=reinterpret_cast<jstring>(const_cast<std::string*>(&root));
        check(Java_org_openwalker_app_WifiWalkActivity_nativeState(&jni,nullptr,jRoot)==static_cast<jint>(State::Active),"cold startup sees verified active journal");
        check(Java_org_openwalker_app_NativeWalker_launchWalker(&jni,nullptr,jRoot),"cold startup redirects");
        auto err=Java_org_openwalker_app_NativeWalker_init(&jni,nullptr,jRoot);
        if(err)std::cerr<<jniError<<'\n';
        check(!err&&Java_org_openwalker_app_NativeWalker_remoteWalk(&jni,nullptr),"cold startup loads bound runtime");
        check(Java_org_openwalker_app_NativeWalker_frame(&jni,nullptr,33,false,reinterpret_cast<jintArray>(&drawn)),"cold startup frame");
        return 0;
    }
    check(argc==2,"app-private root argument");
    const std::string root=argv[1];
    std::ifstream file("examples/custom-session.json");
    std::string document{std::istreambuf_iterator<char>(file),{}};
    check(!document.empty(),"read session fixture");
    document.insert(document.find('{')+1,
        "\"transfer\":{\"schema\":1,\"walk_id\":\"0123456789abcdef0123456789abcdef\","
        "\"departure_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"},");
    StrollHandoff hostMachine(PairSide::Sender,[](const HandoffRecord&){return true;});
    check(hostMachine.startHost(document),"host stages typed fixture");
    {
        // A local stroll already in progress must block receiving a Pokémon.
        std::ofstream(root+"/active-local-walk")<<"already walking";
        Flow blocked(root,false,{});
        check(!blocked.start(ip,mask,0,now()),"active local walk protects itself");
        std::filesystem::remove(root+"/active-local-walk");
    }
    auto send=[&](bool interrupted){
        Flow android(root,false,{});
        check(android.start(ip,mask,0,now()),"Android begins Receive");
        ConnectionPilot host(ReceivePurpose::Walk);
        check(host.startBrowse(ip,mask,now())&&host.connect(*android.pilot.receiverEndpoint(),now()),"connect to Android");
        pair(android,host);
        std::unique_ptr<DepartureExchange> departure;
        until([&]{
            host.tick(now());android.tick(now());
            if(!departure&&host.pairedLink())departure=std::make_unique<DepartureExchange>(
                *host.pairedLink(),PairSide::Sender,hostMachine);
            if(!departure)return false;
            departure->tick(now());
            if(android.phase==11){
                check(ow::wifi::inspect(root).state==State::Idle,"offer preview cannot introduce an active walk");
                android.approve(now());
            }
            auto saved=ow::wifi::inspect(root);
            if(interrupted&&saved.state==State::Prepared)return true;
            if(!interrupted&&departure->state()==DepartureState::ReviewCommit)
                check(departure->commitDeparture([](const auto&,const auto&){return true;},now()),"host commit");
            if(android.phase==12&&saved.state==State::Active&&departure->state()==DepartureState::Complete)return true;
            check(android.phase!=9&&departure->state()!=DepartureState::Error,"departure remains healthy");
            return false;
        },"departure completed prescribed phase");
    };
    send(true);
    check(ow::wifi::inspect(root).state==State::Prepared,"loss after prepare cannot launch walker");
    send(false);
    auto saved=ow::wifi::inspect(root);
    check(saved.state==State::Active&&saved.record&&saved.record->offer.document==document,"resume exact session");
    const auto child=fork();
    check(child>=0,"spawn cold startup");
    if(child==0){execl(argv[0],argv[0],root.c_str(),"launch",static_cast<char*>(nullptr));_exit(127);}
    int coldStatus=0;
    check(waitpid(child,&coldStatus,0)==child&&WIFEXITED(coldStatus)&&WEXITSTATUS(coldStatus)==0,"fresh process resumes the active walk");
    initJni();
    // This is the platform entry point missing from the previous network
    // test. An already activated session has to load into the real walker,
    // survive Activity/process restarts and retain its own profile.
    auto jRoot=reinterpret_cast<jstring>(const_cast<std::string*>(&root));
    for(unsigned attempt=0;attempt<3;++attempt){
        runtime.reset();
        check(Java_org_openwalker_app_NativeWalker_launchWalker(&jni,nullptr,jRoot),"active wireless walk opens");
        auto err=Java_org_openwalker_app_NativeWalker_init(&jni,nullptr,jRoot);
        if(err){std::cerr<<jniError<<'\n';}
        check(!err,"actual native walker initialization");
        check(Java_org_openwalker_app_NativeWalker_activeWalk(&jni,nullptr),"active bound walk");
        check(Java_org_openwalker_app_NativeWalker_remoteWalk(&jni,nullptr),"remote walk profile");
        check(Java_org_openwalker_app_NativeWalker_frame(&jni,nullptr,33,false,reinterpret_cast<jintArray>(&drawn)),"first frame");
        check(runtime->save(),"save actual remote checkpoint");
    }
    std::string error;
    auto session=parseWalkSession(document,error);
    check(bool(session),"parse adopted session");
    runtime->game->addSteps(250);check(runtime->save(),"persist actual steps before freeze");
    const auto checkpoint=runtime->game->checkpoint();
    check(checkpoint.has_value(),"checkpoint is settled");
    auto result=makeWalkReturnResult(*session,*checkpoint,session->fingerprint(),error);
    check(result.has_value(),"serialize actual core return result");
    std::optional<Bytes> delivered;
    std::optional<ReturnMessage> previous;
    std::uint32_t expectedSequence=0;
    auto returnResults=[&](bool interrupted){
        Flow android(root,true,interrupted?*result:std::string{});
        check(android.start(ip,mask,0,now()),"Android browses result receivers");
        ConnectionPilot host(ReceivePurpose::Return);
        check(host.startReceive(ip,mask,0,"Test game",now())&&android.pilot.connect(*host.receiverEndpoint(),now()),"connect to host");
        pair(android,host);
        std::unique_ptr<ReturnChannel> channel;
        until([&]{
            host.tick(now());android.tick(now());
            if(!channel&&host.pairedLink())channel=std::make_unique<ReturnChannel>(*host.pairedLink(),PairSide::Receiver);
            if(android.phase==11)android.approve(now());
            if(!channel)return false;
            if(auto msg=channel->tick(now())){
                auto exact=encodeReturn(*msg);
                check(exact.has_value(),"received well-formed results");
                check(ow::wifi::inspect(root).state==(expectedSequence?State::RegisteredFrozen:State::Frozen),"walker frozen before network send");
                check(msg->emptySequence==expectedSequence,"fresh interval on return");
                if(interrupted){delivered=exact;return true;}
                check(exact==delivered,"resume exactly the prior results bytes");
                auto receipt=previous?makeEmptyReturnReceipt(*hostMachine.record(),*previous,*msg,[](auto const&){return true;}):
                    makeReturnReceipt(*hostMachine.record(),*msg,[](auto const&){return true;});
                check(receipt&&channel->queue(*receipt,now()),"game receipt after durable commit");
                previous=receipt;
            }
            check(android.phase!=9&&host.state()!=PilotState::Error,"return remains healthy");
            return android.phase==12;
        },"return reached expected outcome");
    };
    returnResults(true);
    check(ow::wifi::inspect(root).state==State::Frozen,"offline/restart cannot restart or clear frozen walk");
    returnResults(false);
    check(ow::wifi::inspect(root).state==State::Registered,"verified receipt activates registered empty route");
    check(Java_org_openwalker_app_NativeWalker_refreshRemoteWalk(&jni,nullptr),"refresh to verified successor");
    check(!Java_org_openwalker_app_NativeWalker_init(&jni,nullptr,jRoot),"open successor runtime");
    check(Java_org_openwalker_app_NativeWalker_activeWalk(&jni,nullptr)&&
          Java_org_openwalker_app_NativeWalker_registeredWalk(&jni,nullptr)&&
          Java_org_openwalker_app_NativeWalker_cleanRegistered(&jni,nullptr),"registered walker tracks steps and can accept replacement");
    check(runtime->game->trainerName()=="ISAAC"&&!runtime->game->walkingPokemon()&&
          !runtime->game->walkState().totalSteps,"previous route/trainer retained, old steps not credited twice");
    check(ow::wifi::suspendRegistration(root,error)&&ow::wifi::inspect(root).state==State::Registered,
          "clean registration survives cancelled receive");
    runtime->game->addSteps(200);check(runtime->save(),"persist new empty steps");
    check(!Java_org_openwalker_app_NativeWalker_cleanRegistered(&jni,nullptr),"dirty registered cannot receive replacement");
    expectedSequence=1;returnResults(true);returnResults(false);
    check(ow::wifi::inspect(root).state==State::Registered&&ow::wifi::inspect(root).sequence==2,
          "second exact return advances interval");
    check(Java_org_openwalker_app_NativeWalker_refreshRemoteWalk(&jni,nullptr)&&
          !Java_org_openwalker_app_NativeWalker_init(&jni,nullptr,jRoot),"registered runtime changes after second receipt");
    runtime->game->addSteps(300);
    for(unsigned seed=0;;++seed){WalkerRandom random(seed);if(random.next()%100<40){runtime->game->seedRandom(seed);break;}}
    runtime->game->tick(kWakeDisplayMs);runtime->game->tick(kWakeHoldMs,true);
    check(runtime->game->socialOffer()==SocialEvent::Join,"wild companion joins retained route");
    runtime->game->press(Button::Confirm);check(runtime->save(),"joined companion checkpoint");
    auto joined=ow::wifi::checkpointOffer(root,ow::wifi::inspect(root),error);
    check(joined&&joined->results.joined&&joined->results.captures.empty(),"wild join separate from radar slots");
    expectedSequence=2;returnResults(true);returnResults(false);
    check(ow::wifi::inspect(root).state==State::Registered&&ow::wifi::inspect(root).sequence==3,"joined return leaves registered empty walker");
    check(ow::wifi::retireFallback(root,error)&&ow::wifi::retired(root,session->transfer()->walkId),"clean fallback may archive after replacement");
    check(!ow::wifi::persistSession(root,*saved.record),"old offer cannot be reactivated");
    std::cout<<"Android Wi-Fi native controller: prepare/resume, registered empty intervals, wild join, freeze/replay and replacement passed.\n";
}
