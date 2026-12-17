// Drive the real Android game-host JNI entry points over real localhost TLS.
// This models the Java provider's decision; it does not emulate Android SAF.
#include "../app/src/main/cpp/wifi_walk_jni.cpp"
#include <chrono>
#include <cstdarg>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

extern "C" {
jlong Java_org_openwalker_app_WifiHost_create(JNIEnv*,jclass,jobject,jstring,jboolean,jstring,jbyteArray);
void Java_org_openwalker_app_WifiHost_destroy(JNIEnv*,jclass,jlong);
void Java_org_openwalker_app_WifiHost_begin(JNIEnv*,jclass,jlong,jint,jint,jint,jlong);
void Java_org_openwalker_app_WifiHost_beginBle(JNIEnv*,jclass,jlong,jobject,jlong);
void Java_org_openwalker_app_WifiHost_dial(JNIEnv*,jclass,jlong,jstring,jlong);
void Java_org_openwalker_app_WifiHost_approve(JNIEnv*,jclass,jlong,jlong,jboolean);
jobjectArray Java_org_openwalker_app_WifiHost_poll(JNIEnv*,jclass,jlong,jlong);
jboolean Java_org_openwalker_app_WifiHost_markFreshDraft(JNIEnv*,jclass,jstring,jstring);
jboolean Java_org_openwalker_app_WifiHost_isUnexposedDraft(JNIEnv*,jclass,jstring,jstring);
jboolean Java_org_openwalker_app_WifiHost_cancellationStored(JNIEnv*,jclass,jstring,jstring);
jboolean Java_org_openwalker_app_WifiHost_receiptStored(JNIEnv*,jclass,jstring,jstring);
}
namespace {
constexpr std::uint32_t ip=0x7f000001u, mask=0xff000000u;
const std::string id="0123456789abcdef0123456789abcdef";
const std::string digest=id+id;
void check(bool ok,const char* why){
    if(!ok){std::cerr<<"Android host FAIL: "<<why<<'\n';std::exit(1);}
}
struct Provider {
    bool departureAllowed=false,returnAllowed=false;
    unsigned departureCalls=0,reviewCalls=0,returnCalls=0,cancelCalls=0;
};
enum class Method { Departure, Review, Return, EmptyReturn, Cancel, Ready, Read, Write, Close };
struct MockRadio {
    std::deque<char> queue;MockRadio* other=nullptr;bool closed=false;
    unsigned attempts=0;
};
Method readyMethod=Method::Ready,readMethod=Method::Read,writeMethod=Method::Write,closeMethod=Method::Close;
Method departureMethod=Method::Departure, reviewMethod=Method::Review;
Method returnMethod=Method::Return, emptyMethod=Method::EmptyReturn, cancelMethod=Method::Cancel;
std::deque<std::string> strings;
std::vector<std::string> array;
template<class J,class T> J as(T* x){return reinterpret_cast<J>(x);}
jstring stringRef(const std::string& s){return as<jstring>(const_cast<std::string*>(&s));}
const std::string& str(jstring s){return *as<const std::string*>(s);}
const char* JNICALL getString(JNIEnv*,jstring s,jboolean*){return str(s).c_str();}
void JNICALL releaseString(JNIEnv*,jstring,const char*){}
jstring JNICALL newString(JNIEnv*,const char* s){strings.emplace_back(s);return stringRef(strings.back());}
jobject JNICALL globalRef(JNIEnv*,jobject o){return o;}
void JNICALL deleteRef(JNIEnv*,jobject){}
jclass JNICALL objectClass(JNIEnv*,jobject o){return as<jclass>(o);}
jclass JNICALL findClass(JNIEnv*,const char*){return as<jclass>(&array);}
jboolean JNICALL exceptionCheck(JNIEnv*){return JNI_FALSE;}
jmethodID JNICALL method(JNIEnv*,jclass,const char* raw,const char* sig){
    const std::string name(raw), signature(sig);
    if(name=="publishDeparture"&&signature=="(Ljava/lang/String;Ljava/lang/String;)Z")return as<jmethodID>(&departureMethod);
    if(name=="reviewReturn"&&signature=="(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;")return as<jmethodID>(&reviewMethod);
    if(name=="publishReturn"&&signature=="(Ljava/lang/String;)Z")return as<jmethodID>(&returnMethod);
    if(name=="publishEmptyReturn"&&signature=="(Ljava/lang/String;Ljava/lang/String;)Z")return as<jmethodID>(&emptyMethod);
    if(name=="discardDeparture"&&signature=="(Ljava/lang/String;)Z")return as<jmethodID>(&cancelMethod);
    if(name=="ready"&&signature=="()Z")return as<jmethodID>(&readyMethod);
    if(name=="read"&&signature=="([B)I")return as<jmethodID>(&readMethod);
    if(name=="write"&&signature=="([B)I")return as<jmethodID>(&writeMethod);
    if(name=="close"&&signature=="()V")return as<jmethodID>(&closeMethod);
    check(false,"unexpected Java callback signature");return nullptr;
}
jboolean JNICALL callBool(JNIEnv*,jobject receiver,jmethodID fn,va_list args){
    if(*as<Method*>(fn)==Method::Ready)return !as<MockRadio*>(receiver)->closed;
    auto& provider=*as<Provider*>(receiver);
    check(str(va_arg(args,jstring))==id,"callback is bound to exact walk ID");
    switch(*as<Method*>(fn)){
        case Method::Departure:
            check(str(va_arg(args,jstring))==digest,"departure proof is bound to the staged image hash");
            ++provider.departureCalls;return provider.departureAllowed;
        case Method::Return:++provider.returnCalls;return provider.returnAllowed;
        case Method::EmptyReturn:
            check(str(va_arg(args,jstring)).find("\"empty_sequence\":1")!=std::string::npos,"registered callback exact sequence");
            ++provider.returnCalls;return provider.returnAllowed;
        case Method::Cancel:++provider.cancelCalls;return JNI_TRUE;
        default:check(false,"unexpected boolean callback");return JNI_FALSE;
    }
}
jint JNICALL callInt(JNIEnv*,jobject receiver,jmethodID fn,va_list args){
    auto& radio=*as<MockRadio*>(receiver);
    auto& bytes=*as<std::string*>(va_arg(args,jbyteArray));
    if(radio.closed)return -1;
    if(*as<Method*>(fn)==Method::Read){
        const auto n=std::min({radio.queue.size(),bytes.size(),std::size_t(13)});
        for(std::size_t i=0;i<n;++i){bytes[i]=radio.queue.front();radio.queue.pop_front();}
        return n?static_cast<jint>(n):radio.other->closed?-1:0;
    }
    check(*as<Method*>(fn)==Method::Write,"expected radio write");
    if(radio.other->closed)return -1;
    if(++radio.attempts%3==0)return 0;
    auto& q=radio.other->queue;
    const auto n=std::min({bytes.size(),std::size_t(20),std::size_t(256*1024)-q.size()});
    q.insert(q.end(),bytes.begin(),bytes.begin()+n);return static_cast<jint>(n);
}
void JNICALL callVoid(JNIEnv*,jobject receiver,jmethodID fn,va_list){
    check(*as<Method*>(fn)==Method::Close,"expected radio close");as<MockRadio*>(receiver)->closed=true;
}
jbyteArray JNICALL newBytes(JNIEnv*,jsize n){strings.emplace_back(n,'\0');return as<jbyteArray>(&strings.back());}
void JNICALL setBytes(JNIEnv*,jbyteArray target,jsize start,jsize n,const jbyte* data){
    auto& bytes=*as<std::string*>(target);check(start>=0&&n>=0&&std::size_t(start+n)<=bytes.size(),"JNI packet copy bounds");
    std::copy_n(data,n,bytes.begin()+start);
}
jobject JNICALL callObject(JNIEnv* env,jobject receiver,jmethodID fn,va_list args){
    check(*as<Method*>(fn)==Method::Review,"expected review callback");
    check(str(va_arg(args,jstring))==id,"return review walk ID");
    check(str(va_arg(args,jstring))==digest,"return review departure hash");
    const auto& json=str(va_arg(args,jstring));
    check(json.find("\"total_steps\":250")!=std::string::npos&&json.find("\"watts\":5")!=std::string::npos,
          "review receives authenticated reward totals");
    ++as<Provider*>(receiver)->reviewCalls;
    return newString(env,"Verified walkthrough fixture");
}
jsize JNICALL arrayLength(JNIEnv*,jarray a){return as<const std::string*>(a)->size();}
void JNICALL byteRegion(JNIEnv*,jbyteArray a,jsize start,jsize length,jbyte* out){
    const auto& s=*as<const std::string*>(a);
    check(start>=0&&length>=0&&static_cast<std::size_t>(start)+length<=s.size(),"session JNI copy bounds");
    std::copy_n(s.data()+start,length,out);
}
jobjectArray JNICALL newObjectArray(JNIEnv*,jsize n,jclass,jobject){array.assign(n,{});return as<jobjectArray>(&array);}
void JNICALL setArray(JNIEnv*,jobjectArray a,jsize i,jobject s){
    as<std::vector<std::string>*>(a)->at(i)=str(as<jstring>(s));
}
JNINativeInterface_ table{};
JNIEnv jni{&table};
void initJni(){
    table.GetStringUTFChars=getString;table.ReleaseStringUTFChars=releaseString;table.NewStringUTF=newString;
    table.NewGlobalRef=globalRef;table.DeleteGlobalRef=deleteRef;table.DeleteLocalRef=deleteRef;
    table.GetObjectClass=objectClass;table.FindClass=findClass;table.ExceptionCheck=exceptionCheck;
    table.GetMethodID=method;table.CallBooleanMethodV=callBool;table.CallObjectMethodV=callObject;
    table.GetArrayLength=arrayLength;table.GetByteArrayRegion=byteRegion;
    table.NewByteArray=newBytes;table.SetByteArrayRegion=setBytes;table.CallIntMethodV=callInt;table.CallVoidMethodV=callVoid;
    table.NewObjectArray=newObjectArray;table.SetObjectArrayElement=setArray;
}
std::uint64_t now(){return std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();}
template<class F> void until(F f,const char* why){
    auto deadline=now()+10000;
    do{if(f())return;std::this_thread::sleep_for(std::chrono::milliseconds(2));}while(now()<deadline);
    check(false,why);
}
struct HostProbe {
    jlong handle;
    std::vector<std::string> view;
    int phase=-1;
    HostProbe(const std::string& root,Provider& p,const std::string* document,MockRadio* radio=nullptr):
        handle(Java_org_openwalker_app_WifiHost_create(&jni,nullptr,as<jobject>(&p),stringRef(root),!document,stringRef(id),
            as<jbyteArray>(const_cast<std::string*>(document)))){
        check(handle!=0,"host controller created");
        if(radio)Java_org_openwalker_app_WifiHost_beginBle(&jni,nullptr,handle,as<jobject>(radio),now());
        else Java_org_openwalker_app_WifiHost_begin(&jni,nullptr,handle,ip,mask,0,now());
    }
    ~HostProbe(){Java_org_openwalker_app_WifiHost_destroy(&jni,nullptr,handle);}
    void tick(){
        strings.clear();const auto r=Java_org_openwalker_app_WifiHost_poll(&jni,nullptr,handle,now());
        check(r!=nullptr,"JNI poll produced a UI snapshot");
        view=*as<std::vector<std::string>*>(r);phase=std::stoi(view.at(0));
    }
    void accept(bool cancel=false){strings.clear();Java_org_openwalker_app_WifiHost_approve(&jni,nullptr,handle,now(),cancel);}
    void dial(const Ipv4Endpoint& endpoint){
        const auto label=formatEndpoint(endpoint);
        Java_org_openwalker_app_WifiHost_dial(&jni,nullptr,handle,stringRef(label),now());
    }
};
void pair(HostProbe& host,ConnectionPilot& peer){
    until([&]{
        peer.tick(now());host.tick();
        check(host.phase!=9&&peer.state()!=PilotState::Error,"pairing remained healthy");
        if(host.phase!=5||peer.state()!=PilotState::Confirm)return false;
        check(peer.pairingCode()&&!host.view[3].empty()&&host.view[3]==formatPairingCode(*peer.pairingCode()),
              "host and peer show the same authenticated pairing code");
        check(peer.approve(now()),"peer confirms pairing");host.accept();return true;
    },"matching confirmations");
}
}
int main(int argc,char** argv){
    check(argc==2||argc==3,"temp directory argument");
    const bool useBle=argc==3&&std::string(argv[2])=="ble";
    const bool mixed=argc==3&&std::string(argv[2])=="mixed";
    initJni();
    const std::string hostRoot=std::string(argv[1])+"/game", walkerRoot=std::string(argv[1])+"/walker";
    const auto home=hostRoot+"/wifi-host-walks/"+id;
    std::filesystem::create_directories(home);
    std::filesystem::create_directories(walkerRoot);
    std::ifstream file("examples/custom-session.json");
    std::string document{std::istreambuf_iterator<char>(file),{}};
    check(!document.empty(),"read session fixture");
    document.insert(document.find('{')+1,"\"transfer\":{\"schema\":1,\"walk_id\":\""+id+
        "\",\"departure_sha256\":\""+digest+"\"},");
    Provider provider;
    check(Java_org_openwalker_app_WifiHost_markFreshDraft(&jni,nullptr,stringRef(hostRoot),stringRef(id)),"stage fresh draft marker");
    auto unexposed=[&]{return Java_org_openwalker_app_WifiHost_isUnexposedDraft(&jni,nullptr,stringRef(hostRoot),stringRef(id));};
    check(unexposed()&&Java_org_openwalker_app_WifiHost_cancellationStored(&jni,nullptr,stringRef(hostRoot),stringRef(id)),
          "fresh draft can be discarded without a remote cancellation");
    auto departure=[&](bool retry){
        const bool radio=useBle||(mixed&&!retry);
        MockRadio a,b;a.other=&b;b.other=&a;
        HostProbe host(hostRoot,provider,&document,radio?&a:nullptr);
        check(retry!=bool(unexposed()),"browsing alone does not mark a fresh draft exposed");
        Flow walker(walkerRoot,false,{});
        if(radio)check(walker.startBle(&jni,as<jobject>(&b),now()),"walker ready on fragmented non-IP stream");
        else{
            check(walker.start(ip,mask,0,now())&&walker.pilot.receiverEndpoint(),"walker ready to receive");
            host.dial(*walker.pilot.receiverEndpoint());
        }
        pair(host,walker.pilot);
        bool confirmed=false;
        until([&]{
            walker.tick(now());host.tick();
            if(walker.phase==11)walker.approve(now());
            if(host.phase==11||host.phase==15){
                check(!confirmed&&host.phase==(retry?15:11),"fresh departure and commit-intent retry UI differ");
                check(!unexposed()&&!Java_org_openwalker_app_WifiHost_cancellationStored(&jni,nullptr,stringRef(hostRoot),stringRef(id)),
                      "an exposed draft cannot be discarded locally");
                check(provider.departureCalls==unsigned(retry),"no provider write callback before final user approval");
                check(ow::wifi::inspect(walkerRoot).state==State::Prepared,"walker is prepared but not active");
                if(retry){host.accept(true);check(provider.cancelCalls==0,"intent cannot be cancelled");}
                confirmed=true;host.accept();
            }
            if(!retry&&host.phase==9)return confirmed;
            check(host.phase!=9&&walker.phase!=9,"departure stayed healthy");
            return retry&&host.phase==12&&walker.phase==12;
        },retry?"verified departure completes":"provider refusal blocks departure");
    };
    departure(false);
    check(provider.departureCalls==1&&ow::wifi::inspect(walkerRoot).state==State::Prepared,
          "false provider callback never activates walker");
    provider.departureAllowed=true;
    departure(true);
    const auto active=ow::wifi::inspect(walkerRoot);
    check(provider.departureCalls==2&&active.state==State::Active&&active.record&&active.record->offer.document==document,
          "verified retry activates exactly the staged walk");
    auto offer=makeReturnOffer(*active.record,ReturnResults{250,5,{},{},{}});
    auto different=makeReturnOffer(*active.record,ReturnResults{251,5,{},{},{}});
    check(offer&&different,"make two different authenticated return results");
    auto receiptStored=[&]{return Java_org_openwalker_app_WifiHost_receiptStored(&jni,nullptr,stringRef(hostRoot),stringRef(id));};
    enum class Result { Refused, Different, Committed, Replay };
    std::optional<ReturnMessage> initialReceipt,emptyReceipt;
    auto transact=[&](Result kind,const ReturnMessage& message){
        // An interrupted BLE publication can resume over TCP, and replay
        // the identical committed receipt over BLE without another write.
        const bool radio=useBle||(mixed&&(kind==Result::Refused||kind==Result::Replay));
        MockRadio a,b;a.other=&b;b.other=&a;
        HostProbe host(hostRoot,provider,nullptr,radio?&a:nullptr);
        ConnectionPilot peer(ReceivePurpose::Return);
        if(radio)check(peer.startConnected(std::make_unique<ow::ble::Stream>(&jni,as<jobject>(&b)),PairSide::Sender,now()),
            "walker connects over fragmented stream for return");
        else{
            host.tick();
            check(!host.view[2].empty(),"host JNI announces return endpoint");
            check(peer.startBrowse(ip,mask,now())&&peer.connect(host.view[2],now()),"walker connects for return");
        }
        pair(host,peer);
        std::unique_ptr<ReturnChannel> channel;
        const auto priorWrites=provider.returnCalls,priorReviews=provider.reviewCalls;
        bool approved=false,received=false;
        until([&]{
            peer.tick(now());host.tick();
            if(!channel&&peer.pairedLink()){
                channel=std::make_unique<ReturnChannel>(*peer.pairedLink(),PairSide::Sender);
                check(channel->queue(message,now()),"send authenticated result");
            }
            if(host.phase==11&&!approved){
                check(kind==Result::Refused||kind==Result::Committed,"only exact unfinished results reach review");
                check(provider.returnCalls==priorWrites&&provider.reviewCalls==priorReviews+1&&(message.emptySequence||!receiptStored()),
                      "review is read-only and cannot emit a receipt");
                check(host.view[4]=="Verified walkthrough fixture","review is displayed through JNI");
                approved=true;host.accept();
            }
            if(channel)if(auto r=channel->tick(now())){
                check(kind==Result::Committed||kind==Result::Replay,"unexpected receipt after rejected return");
                check((message.emptySequence?initialReceipt&&verifyEmptyReturnReceipt(*active.record,*initialReceipt,message,*r):
                    verifyReturnReceipt(*active.record,message,*r))&&receiptStored(),"receipt authenticates the exact result and is durable");
                if(message.emptySequence)emptyReceipt=*r;else initialReceipt=*r;
                received=true;
            }
            if(host.phase==9){
                check(kind==Result::Refused||kind==Result::Different,"unexpected host return failure");
                return true;
            }
            return received&&host.phase==12;
        },"return reached expected state");
        auto wrote=kind==Result::Refused||kind==Result::Committed;
        check(provider.returnCalls==priorWrites+unsigned(wrote)&&provider.reviewCalls==priorReviews+unsigned(wrote),
              "return approval/replay callback counts");
        check(message.emptySequence||receiptStored()==(kind==Result::Committed||kind==Result::Replay),"only successful provider publication can issue a receipt");
    };
    transact(Result::Refused,*offer);
    check(std::filesystem::is_regular_file(home+"/return.offer"),"approved exact results survive failed provider publication");
    transact(Result::Different,*different);
    provider.returnAllowed=true;
    transact(Result::Committed,*offer);
    transact(Result::Replay,*offer);
    check(initialReceipt.has_value(),"original committed receipt retained");
    auto empty=makeEmptyReturnOffer(*active.record,*initialReceipt,ReturnResults{250,5,{},{},{0,1,2},true});
    auto altered=makeEmptyReturnOffer(*active.record,*initialReceipt,ReturnResults{251,5,{},{},{0,1,2},true});
    check(empty&&altered,"registered joined return offers");
    provider.returnAllowed=false;transact(Result::Refused,*empty);transact(Result::Different,*altered);
    provider.returnAllowed=true;transact(Result::Committed,*empty);transact(Result::Replay,*empty);
    check(emptyReceipt.has_value(),"registered exact receipt retained");
    std::cout<<"Android game-host JNI over "<<(mixed?"mixed TCP and fragmented JNI byte stream/TLS":useBle?"fragmented JNI byte stream/TLS":"TCP/TLS")<<": draft exposure, failed departure, commit-intent restart, "
                "authenticated review, failed return, mismatched retry, successful exact retry and receipt replay passed.\n";
}
