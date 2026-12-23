#include "pwx/trainer_lcd.hpp"
#include <jni.h>
#include "pwx/walker.hpp"
#include "pwx/step_source.hpp"
#include "pwx/hgss/routes.hpp"
#include "local_profile.hpp"
#include "local_registration.hpp"
#include "../../../../../3ds/native_startup.hpp"
#include "system_clock.hpp"
#include "pwx/sound_theme.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <fstream>
#include <string>
#include <stdexcept>
#ifdef OW_WIFI_WALK
#include "wifi_walk_store.hpp"
#include "ble_stream.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/transport/walker_peer_exchange.hpp"
#include "pwx/transport/stroll_handoff.hpp"
#endif

namespace {
using namespace pwx;
// All JNI entry points run on the Android main thread (Activity and Service).
// The session owns the sprites for the entire lifetime of the game.
struct AndroidAudio final : AudioOutput {
    int pending=-1;
    void play(SoundCue cue, std::uint8_t volume) noexcept override {
        pending=volume==0?0:1+static_cast<int>(cue)+kSoundCueCount*(volume-1);
    }
};
struct AndroidSteps final : StepSource {
    StepCounter counter;
    std::optional<std::uint32_t> pending;
    void accept(std::uint32_t total) { pending=counter.sample(total); }
    void reset() { counter=StepCounter{}; pending.reset(); }
    std::optional<std::uint32_t> pollSteps() noexcept override {
        auto value=pending; pending.reset(); return value;
    }
};
struct Runtime {
    explicit Runtime(const std::string& dir,const std::string& selectedBase,const std::string& incomingFile,bool isLocal,bool isRemote,bool isRegistered,std::string registration,std::uint32_t registeredSequence):
        local(isLocal),remote(isRemote),registered(isRegistered),registrationId(std::move(registration)),sequence(registeredSequence),store(std::make_unique<platform::ProfileStore>(selectedBase)),base(selectedBase),root(dir),incoming(incomingFile) {}
    bool local,remote,registered;
    std::string registrationId;
    std::uint32_t sequence=0;
    std::unique_ptr<platform::ProfileStore> store;
    std::string base,root,incoming;
    platform::LocalProfile profile;
    std::unique_ptr<WalkSession> session;
    std::unique_ptr<UiTheme> theme;
    std::unique_ptr<SoundTheme> soundTheme;
    std::unique_ptr<WalkerGame> game;
    AndroidAudio audio;
    AndroidSteps steps;
    platform::SystemClock clock;
    Framebuffer framebuffer;
    bool healthy=true;
    using DemoLarge=std::array<Shade,kPokemonWidth*kPokemonHeight>;
    using DemoSmall=std::array<Shade,kSmallWidth*kSmallHeight>;
    std::array<DemoLarge,2> demoLarge{};
    std::array<DemoSmall,2> demoSmall{};
    std::array<std::array<DemoSmall,2>,3> demoEncounters{};
    std::array<DemoLarge,2> demoJoining{};
    DemoSmall demoRoute{};
    bool canImportDemoArt() const noexcept {
        if(!session)return false;
        const auto view=session->view();
        return !session->transfer() && session->catalog()=="hgss" && view.trainerName=="DEMO" &&
            view.companion.species==1 && view.walkingPokemon;
    }
    int demoBackgroundId() const {
        if(!canImportDemoArt())return 0;
        for(const auto& course:hgss::courses())
            if(session->routeId()==std::to_string(course.id))
                return static_cast<int>(course.backgroundId);
        return 0;
    }
    static constexpr std::size_t demoArtBytes=2*(kPokemonWidth*kPokemonHeight+kSmallWidth*kSmallHeight);
    bool demoArt(std::string_view text,bool apply) noexcept {
        if(!canImportDemoArt())return false;
        auto art=session->view().sprites;
        if(text.empty())return !apply || game->setDemoCompanionArt(art,"BULBASAUR");
        if(text.size()!=demoArtBytes)return false;
        for(char c:text)if(c!='.' && (c<'0'||c>'3'))return false;
        if(!apply)return true;
        std::size_t offset=0;
        const auto fill=[&](auto& dst){
            for(auto& p:dst){const char c=text[offset++];p=c=='.'?Shade::Transparent:static_cast<Shade>(c-'0');}
        };
        for(unsigned f=0;f<2;++f){fill(demoLarge[f]);art.pokemon[f]={kPokemonWidth,kPokemonHeight,demoLarge[f].data(),demoLarge[f].size()};}
        for(unsigned f=0;f<2;++f){fill(demoSmall[f]);art.small[f]={kSmallWidth,kSmallHeight,demoSmall[f].data(),demoSmall[f].size()};}
        return game->setDemoCompanionArt(art,"BULBASAUR");
    }
    // One bit per present pair: A, B and C small sprites, then C large
    // sprites for the empty-walker joining event. Absent pairs retain the
    // original session artwork. This is device-local appearance only.
    static constexpr std::size_t demoEncounterBytes=1+6*kSmallWidth*kSmallHeight+2*kPokemonWidth*kPokemonHeight;
    bool demoEncounterArt(std::string_view text,bool apply) noexcept {
        if(!canImportDemoArt())return false;
        auto art=session->view().sprites;
        if(text.empty())return !apply || game->setDemoEncounterArt(art);
        const auto flags=static_cast<unsigned char>(text.front());
        if(flags&~15u)return false;
        std::size_t expected=1;
        for(unsigned i=0;i<3;++i)if(flags&(1u<<i))expected+=2*kSmallWidth*kSmallHeight;
        if(flags&8u)expected+=2*kPokemonWidth*kPokemonHeight;
        if(text.size()!=expected)return false;
        for(std::size_t i=1;i<text.size();++i)
            if(text[i]!='.' && (text[i]<'0'||text[i]>'3'))return false;
        if(!apply)return true;
        std::size_t offset=1;
        const auto fill=[&](auto& dst){
            for(auto& p:dst){const char c=text[offset++];p=c=='.'?Shade::Transparent:static_cast<Shade>(c-'0');}
        };
        for(unsigned group=0;group<3;++group){
            if(!(flags&(1u<<group)))continue;
            for(unsigned frame=0;frame<2;++frame){
                auto& pixels=demoEncounters[group][frame];
                fill(pixels);
                art.wildSmall[group][frame]={kSmallWidth,kSmallHeight,pixels.data(),pixels.size()};
            }
        }
        if(flags&8u)for(unsigned frame=0;frame<2;++frame){
            auto& pixels=demoJoining[frame];
            fill(pixels);
            art.joiningLarge[frame]={kPokemonWidth,kPokemonHeight,pixels.data(),pixels.size()};
        }
        return game->setDemoEncounterArt(art);
    }
    void time() { if(auto now=clock.now()) game->observeTime(*now); }
    bool save() {
        if(!healthy) return false;
        auto checkpoint=game->checkpoint();
        if(!checkpoint) { healthy=false; return false; }
        profile.walker=*checkpoint;
        profile.systemSteps=steps.counter.baseline();
        healthy=store->save(profile);
        return healthy;
    }
    std::string init() {
        profile.seed=platform::localSeconds();
        profile.walker.rng=static_cast<std::uint32_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        std::string error;
        if(!local&&!remote){
            // Use a separate empty profile and preserve any prior demo or
            // genuinely imported session. The legacy document is migration
            // input only; a fresh empty walker never generates demo rewards.
            std::string legacyDemo;
            if(platform::profileFilePresent(base+".session.json")){
                auto prior=profile;
                if(store->load(prior)==platform::LoadProfile::Loaded&&!prior.sessionFingerprint){
                    const auto* course=hgss::course(prior.courseId);
                    if(!course)return "Invalid legacy walker course; files preserved.";
                    legacyDemo=makeDemoSessionJson("hgss",std::to_string(course->id),course->route(),
                        hgss::selectEncounters(*course,prior.seed,prior.type1,prior.type2),
                        placeholderBackground(course->backgroundId));
                }
            }
            auto startup=platform::openNativeWalker(base,incoming,profile,legacyDemo,error);
            if(!startup)return error;
            profile=std::move(startup->profile);
            store=std::move(startup->store);
            session=std::move(startup->session);
        }else{
            const auto loaded=store->load(profile);
            if(loaded==platform::LoadProfile::Invalid)return "Walker profile damaged; original files preserved.";
            const bool hasProfile=loaded==platform::LoadProfile::Loaded;
            session=platform::prepareSession(profile,hasProfile,base.c_str(),
                (registered||(hasProfile&&!remote))?nullptr:incoming.c_str(),false,{},error);
            if(!session)return error;
        }
        game=std::make_unique<WalkerGame>(session?session->view():platform::unregisteredNativeView());
        if(!game->restore(profile.walker)) return "Invalid walker profile.";
        game->setAudioOutput(&audio);
        game->localReturnAvailable(local&&session&&(registered||session->transfer().has_value()));
        if(registered)game->setRegisteredEmpty(true);
        game->remoteReturnAvailable(remote&&session&&(registered||session->transfer().has_value()));
        if(canImportDemoArt()){
            demoArt({},true); // identify the test companion without corrupting saved session bytes
            std::ifstream imported(base+".demo-art.txt",std::ios::binary);
            if(imported){
                std::array<char,demoArtBytes+1> bytes{};
                imported.read(bytes.data(),bytes.size());
                if(imported.gcount()==static_cast<std::streamsize>(demoArtBytes))
                    demoArt(std::string_view(bytes.data(),demoArtBytes),true);
            }
        }
        theme=platform::loadUiTheme(root+"/walker.theme.json",error);
        framebuffer.setUiTheme(theme.get());
        soundTheme=platform::loadSoundTheme(root+"/walker.sound.json",error);
        time();
        // Keep the checkpoint pair intact when the process is recreated.
        // The service resets the baseline before registering unless this is
        // Android restarting tracking for the same profile and boot.
        steps.counter=StepCounter{profile.systemSteps};
        if(!save()) return "Unable to save walker profile.";
        return {};
    }
};
std::unique_ptr<Runtime> runtime;
bool ready() noexcept { return runtime && runtime->healthy; }
struct ProfilePath {std::string base,incoming;bool local=false,remote=false;std::string id;bool registered=false;std::uint32_t sequence=0;};
ProfilePath profilePath(const std::string& dir) {
    const auto marker=dir+"/active-local-walk";
    bool local=platform::profileFilePresent(marker);
#ifdef OW_WIFI_WALK
    {
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        const auto saved=ow::wifi::inspect(dir);
        if(saved.state==ow::wifi::State::Error||saved.state==ow::wifi::State::Recovery)throw std::runtime_error(saved.error);
        if(saved.state==ow::wifi::State::Active||saved.state==ow::wifi::State::Frozen||
           saved.state==ow::wifi::State::Registered||saved.state==ow::wifi::State::RegisteredFrozen){
            if(local){
                // A new local departure may supersede only the clean remote
                // fallback explicitly suspended before its save write.
                std::string error;
                if(saved.state!=ow::wifi::State::Registered||saved.chainPath!=ow::wifi::fallback(dir)||
                   !ow::wifi::retireFallback(dir,error))
                    throw std::runtime_error("Conflicting linked walks; original files preserved.");
            }else{
                const auto& id=saved.record->offer.walkId;
                const auto folder=ow::wifi::folder(dir,id);
                return {ow::wifi::profileBase(dir,*saved.record,saved.sequence),folder+"/session.json",false,true,id,saved.sequence!=0,saved.sequence};
            }
        }
    }
#endif
    if(!local){
        std::string error;auto reg=ow::local::read(dir,error);
        if(!error.empty())throw std::runtime_error(error);
        if(reg)return {ow::local::base(dir,reg->id,reg->sequence),{},true,false,reg->id,true,reg->sequence};
        return {dir+"/walker",dir+"/incoming-session.json",false,false,{}};
    }
    std::ifstream file(marker,std::ios::binary);
    std::array<char,33> id{};
    file.read(id.data(),id.size());
    if(file.gcount()!=32||!std::all_of(id.begin(),id.begin()+32,[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))
        throw std::runtime_error("Local walk marker is damaged; original files preserved.");
    auto folder=dir+"/local-walks/"+std::string(id.data(),32);
    return {folder+"/walker",folder+"/session.json",true,false,std::string(id.data(),32)};
}
}
#ifdef OW_WIFI_WALK
namespace {
using namespace pwx::transport;
struct TrainerFlow {
    Runtime* const owner=runtime.get();
    PairSide side;
    ConnectionPilot pilot{ReceivePurpose::TrainerExchange};
    std::unique_ptr<WalkerPeerExchange> controller;
    std::unique_ptr<PeerExchange> exchange;
    std::string error;
    explicit TrainerFlow(bool receiver):side(receiver?PairSide::Receiver:PairSide::Sender){}
    bool current()const{return ready()&&owner==runtime.get();}
    void start(JNIEnv* env,jobject radio,jint ip,jint mask,jint broadcast,jlong now){
        if(!current()||!owner->game->peerRequested()){error="Open Connect from the walker first.";return;}
        const auto key=owner->base+":"+std::to_string(owner->profile.sessionFingerprint);
        auto scope=handoffSha256(reinterpret_cast<const std::uint8_t*>(key.data()),key.size());
        if(!scope){error="Cannot verify walker profile.";return;}
        controller=std::make_unique<WalkerPeerExchange>(*owner->game,owner->root+"/peer-exchanges",*scope,
            [this]{
                if(!current()||!owner->save())return false;
                platform::ProfileStore reader(owner->base);platform::LocalProfile verified;
                owner->healthy=reader.load(verified)==platform::LoadProfile::Loaded&&
                    platform::encodeProfile(verified)==platform::encodeProfile(owner->profile);
                return owner->healthy;
            },[this]{if(current())owner->time();},owner->session?owner->session->trainerRecords():PeerExtensions{});
        if(!controller->initialize()){error=controller->error();return;}
        if(radio)pilot.startConnected(std::make_unique<ow::ble::Stream>(env,radio),side,now);
        else pilot.startTrainerRoster(ip,mask,broadcast,owner->game->trainerName(),now);
    }
    void approve(jlong now){
        if(!current())return;
        if(exchange)exchange->approve(now);else pilot.approve(now);
    }
    std::vector<std::string> tick(jlong now){
        if(!error.empty()||!current())return {"9",error.empty()?"Walker checkpoint unavailable. Reopen the walker.":error,"","",""};
        auto state=pilot.tick(now);
        if(!exchange&&state==PilotState::Paired){
            exchange=controller->connect(*pilot.pairedLink(),pilot.side());
            if(!exchange)return {"9","Could not start trainer encounter.","","",""};
        }
        if(exchange){
            switch(exchange->tick(now)){
                case PeerExchangeState::Review:return {"11","","","",std::string(exchange->pair()->remote.record.trainer.trainer.view())+
                    (controller->replayOnly()?"\nAlready met today. Verify the previous encounter?":"\nBoth trainers must accept.")};
                case PeerExchangeState::Complete:return {"12",controller->replayOnly()?"Previous encounter verified. No extra reward.":"Trainer encounter complete.","","",""};
                case PeerExchangeState::Error:return {"9",controller->error().empty()?exchange->error():controller->error(),"","",""};
                default:return {"10","Waiting for both trainers to confirm...","","",""};
            }
        }
        auto code=pilot.pairingCode();auto address=pilot.receiverEndpoint();
        std::vector<std::string> out{std::to_string(int(state)),pilot.message(),address?formatEndpoint(*address):"",code?formatPairingCode(*code):"",""};
        if(pilot.waitingForTrainer())out[0]="18";
        else if(state==PilotState::Browsing)for(auto& c:pilot.candidates(now)){
            out.push_back(c.beacon.deviceName);out.push_back(trainerRosterKey(c));
        }
        return out;
    }
};
}
#endif
extern "C" {
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_peerName(JNIEnv* env,jclass){
#ifdef OW_WIFI_WALK
    if(ready()&&runtime->game->peerRequested())return env->NewStringUTF(std::string(runtime->game->trainerName()).c_str());
#endif
    (void)env;return nullptr;
}
#ifdef OW_WIFI_WALK
JNIEXPORT jlong JNICALL Java_org_openwalker_app_TrainerLcd_nativeTrainerStart(JNIEnv* env,jclass,jboolean receiver,
    jobject adapter,jint ip,jint mask,jint broadcast,jlong now){
    try{auto flow=std::make_unique<TrainerFlow>(receiver);flow->start(env,adapter,ip,mask,broadcast,now);
        return reinterpret_cast<std::uintptr_t>(flow.release());}catch(...){return 0;}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_TrainerLcd_nativeTrainerClose(JNIEnv*,jclass,jlong h){
    delete reinterpret_cast<TrainerFlow*>(h);
}
JNIEXPORT void JNICALL Java_org_openwalker_app_TrainerLcd_nativeTrainerApprove(JNIEnv*,jclass,jlong h,jlong now){
    try{reinterpret_cast<TrainerFlow*>(h)->approve(now);}catch(...){}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_TrainerLcd_nativeTrainerConnect(JNIEnv* env,jclass,jlong h,jstring label,jlong now){
    const char* chars=env->GetStringUTFChars(label,nullptr);
    if(chars){
        try{
            auto& pilot=reinterpret_cast<TrainerFlow*>(h)->pilot;
            for(const auto& peer:pilot.candidates(now))if(trainerRosterKey(peer)==chars){
                pilot.selectTrainer(peer.beacon.id,peer.ipv4,now);break;
            }
        }catch(...){}
        env->ReleaseStringUTFChars(label,chars);
    }
}
JNIEXPORT jobjectArray JNICALL Java_org_openwalker_app_TrainerLcd_nativeTrainerTick(JNIEnv* env,jclass,jlong h,jlong now){
    try{
        const auto entries=reinterpret_cast<TrainerFlow*>(h)->tick(now);
        auto cls=env->FindClass("java/lang/String");if(!cls)return nullptr;
        auto out=env->NewObjectArray(static_cast<jsize>(entries.size()),cls,nullptr);if(!out)return nullptr;
        for(std::size_t i=0;i<entries.size();++i){auto str=env->NewStringUTF(entries[i].c_str());if(!str)return nullptr;
            env->SetObjectArrayElement(out,i,str);env->DeleteLocalRef(str);}
        return out;
    }catch(...){return nullptr;}
}
#endif

JNIEXPORT void JNICALL Java_org_openwalker_app_TrainerLcd_nativeDraw(JNIEnv* env,jclass,jintArray output,
    jstring message,jstring row,jboolean arrows,jstring code,jstring position,jstring heading){
    if(!output||env->GetArrayLength(output)!=pwx::kScreenWidth*pwx::kScreenHeight)return;
    const auto get=[&](jstring value){
        if(!value)return std::string{};
        const auto* bytes=env->GetStringUTFChars(value,nullptr);
        if(!bytes)return std::string{};
        std::string text(bytes);env->ReleaseStringUTFChars(value,bytes);return text;
    };
    pwx::Framebuffer panel;
    pwx::drawTrainerLcd(panel,get(message),get(row),arrows,get(code),get(position),get(heading));
    std::array<jint,pwx::kScreenWidth*pwx::kScreenHeight> pixels{};
    for(std::size_t i=0;i<pixels.size();++i){
        const auto c=pwx::lcdColor(panel.pixels()[i],ready()?runtime->game->settings().contrast:4);
        pixels[i]=static_cast<jint>(0xff000000u|static_cast<unsigned>(c.r)<<16|static_cast<unsigned>(c.g)<<8|c.b);
    }
    env->SetIntArrayRegion(output,0,pixels.size(),pixels.data());
}

JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_init(JNIEnv* env,jclass,jstring directory) {
    if(!directory) return env->NewStringUTF("Missing application storage.");
    const char* chars=env->GetStringUTFChars(directory,nullptr);
    if(!chars) return nullptr;
    std::string dir(chars);
    env->ReleaseStringUTFChars(directory,chars);
    try {
        auto paths=profilePath(dir);
        if(runtime&&runtime->base==paths.base)return runtime->healthy?nullptr:env->NewStringUTF("Walker profile could not be saved.");
        if(runtime&&runtime->session&&runtime->session->transfer())
            return env->NewStringUTF("Another linked walk is active; original files preserved.");
        auto next=std::make_unique<Runtime>(dir,paths.base,paths.incoming,paths.local,paths.remote,paths.registered,paths.id,paths.sequence);
        auto error=next->init();
        if(!error.empty()) return env->NewStringUTF(error.c_str());
        if(paths.local||paths.remote){
            if(!next->session||(paths.registered?
                next->session->transfer().has_value()||next->session->view().walkingPokemon:
                !next->session->transfer()||next->session->transfer()->walkId!=paths.id))
                return env->NewStringUTF("Walk session binding differs; original files preserved.");
        }
        runtime=std::move(next);
        return nullptr;
    } catch(const std::exception& e) {
        return env->NewStringUTF(e.what());
    }
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_activeWalk(JNIEnv*,jclass) {
    return runtime&&runtime->session&&(runtime->registered||runtime->session->transfer().has_value());
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_registeredWalk(JNIEnv*,jclass){
    return ready()&&runtime->registered;
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_emptyRegistration(JNIEnv*,jclass){
    return ready()&&runtime->registered&&!runtime->game->walkingPokemon()&&!runtime->game->captures().count();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_registeredCompanion(JNIEnv*,jclass){
    return ready()&&runtime->registered&&runtime->game->walkingPokemon();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_cleanRegistered(JNIEnv*,jclass){
    return ready()&&runtime->registered&&!runtime->game->walkingPokemon()&&
        !runtime->game->walkState().totalSteps&&!runtime->game->walkState().watts&&
        !runtime->game->inventory().count()&&!runtime->game->captures().count()&&!runtime->game->peers().giftCount();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_launchWalker(JNIEnv* env,jclass cls,jstring directory) {
    const auto needsWalker=[] {
        return !ready() || (runtime->session&&runtime->session->transfer().has_value()&&!runtime->registered);
    };
    if(!directory) return JNI_TRUE;
    const auto* chars=env->GetStringUTFChars(directory,nullptr);
    if(!chars)return JNI_TRUE;
    try {
        const std::string dir(chars);
        env->ReleaseStringUTFChars(directory,chars);
        chars=nullptr;
        auto paths=profilePath(dir);
        if(!paths.local&&!paths.remote&&!runtime&&!platform::nativeProfileDataPresent(paths.base) &&
           !platform::profileFilePresent(paths.incoming)) return JNI_FALSE;
        // Validate through the same session/checkpoint loader used on resume.
        // Invalid state belongs in WalkerActivity's error screen, never the hub.
        const auto error=Java_org_openwalker_app_NativeWalker_init(env,cls,directory);
        return error!=nullptr || needsWalker();
    } catch(const std::exception&) {
        if(chars)env->ReleaseStringUTFChars(directory,chars);
        return JNI_TRUE;
    }
}
JNIEXPORT void JNICALL Java_org_openwalker_app_NativeWalker_setReceiveAvailable(JNIEnv*,jclass,jboolean available) {
    if(ready())runtime->game->setReceiveAvailable(available==JNI_TRUE&&(!runtime->session||
        (runtime->registered&&!runtime->game->walkingPokemon()&&!runtime->game->captures().count())));
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_receiveRequested(JNIEnv*,jclass) {
    return ready()&&runtime->game->receiveRequested();
}
JNIEXPORT jint JNICALL Java_org_openwalker_app_NativeWalker_returnDestination(JNIEnv*,jclass) {
    if(!ready())return 0;
    auto intent=runtime->game->returnDestination();
    if(!intent)return 0;
    return *intent==ReturnDestination::LocalSave?1:2;
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_remoteWalk(JNIEnv*,jclass) {
    return ready()&&runtime->remote&&runtime->session&&(runtime->registered||runtime->session->transfer().has_value());
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_localReturnResult(JNIEnv* env,jclass) {
    if(!ready()||!runtime->session||!runtime->save())return nullptr;
    std::string error;
    if(runtime->registered){
        const auto data=emptyWalkReturnData(*runtime->session,runtime->profile.walker,runtime->profile.sessionFingerprint,error);
        if(!data)return nullptr;
        if(runtime->remote)return env->NewStringUTF("registered-empty");
        auto exact=ow::local::result(runtime->root,runtime->registrationId,runtime->sequence,error);
        return exact?env->NewStringUTF(exact->c_str()):nullptr;
    }
    if(!runtime->session->transfer())return nullptr;
    auto result=makeWalkReturnResult(*runtime->session,runtime->profile.walker,
        runtime->profile.sessionFingerprint,error);
    if(result)ow::appendReturnSupplement(*result,pwx::host::encodeHgssTrainerCards(pwx::host::pendingHgssTrainerCards(runtime->profile.walker.peer)));
    return result?env->NewStringUTF(result->c_str()):nullptr;
}
JNIEXPORT jintArray JNICALL Java_org_openwalker_app_NativeWalker_journalArt(JNIEnv* env,jclass,jint kind,jint encounter,jint frame) {
    if(!ready()||!runtime->session||kind<0||kind>3||frame<0||frame>1||(kind==1&&(encounter<0||encounter>2)))return nullptr;
    constexpr int w=kSmallWidth,h=kSmallHeight;
    std::array<jint,w*h> pixels{};
    auto art=runtime->session->view().sprites;
    SpriteView sprite{};
    if(kind==0){
        sprite=art.small[frame];
        if(!sprite.valid())sprite=art.pokemon[frame];
    }else if(kind==1)sprite=art.wildSmall[encounter][frame];
    const auto argb=[](Shade shade)->jint{
        if(shade==Shade::Transparent)return 0;
        auto c=lcdColor(shade);
        return static_cast<jint>(0xff000000u|(static_cast<unsigned>(c.r)<<16)|
            (static_cast<unsigned>(c.g)<<8)|c.b);
    };
    if(sprite.valid()&&((sprite.width==w&&sprite.height==h)||(sprite.width==2*w&&sprite.height==2*h))){
        const int scale=sprite.width/w;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x)
            pixels[y*w+x]=argb(sprite.pixels[(y*scale)*sprite.width+x*scale]);
    }else{
        // Reuse the same imported theme art or original core fallback,
        // without mutating the live framebuffer or ticking the simulation.
        const auto icon=kind==2?UiIcon::ItemDetail:kind==3?UiIcon::GiftDetail:UiIcon::EncounterFallback;
        Framebuffer a,b;
        a.setUiTheme(runtime->theme.get());b.setUiTheme(runtime->theme.get());
        a.clear(Shade::Background);b.clear(Shade::Light);
        drawUiIcon(a,icon,0,0);drawUiIcon(b,icon,0,0);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const auto p=a.at(x,y),q=b.at(x,y);
            if(p==q)pixels[y*w+x]=argb(p);
        }
    }
    auto result=env->NewIntArray(pixels.size());
    if(result)env->SetIntArrayRegion(result,0,pixels.size(),pixels.data());
    return result;
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_retainLocalSuccessor(JNIEnv* env,jclass,jstring root,jstring id,jint sequence,jstring result){
    if(!root||!id||sequence<0)return JNI_FALSE;
    auto a=env->GetStringUTFChars(root,nullptr),b=env->GetStringUTFChars(id,nullptr);
    if(!a||!b){if(a)env->ReleaseStringUTFChars(root,a);if(b)env->ReleaseStringUTFChars(id,b);return JNI_FALSE;}
    std::string path(a),walk(b),error,frozen;env->ReleaseStringUTFChars(root,a);env->ReleaseStringUTFChars(id,b);
    if(result){const auto c=env->GetStringUTFChars(result,nullptr);if(!c)return JNI_FALSE;frozen=c;env->ReleaseStringUTFChars(result,c);}
    try{return ow::local::successor(path,walk,static_cast<std::uint32_t>(sequence),frozen,error);}catch(...){return JNI_FALSE;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_hasRemoteRegistration(JNIEnv* env,jclass,jstring root){
#ifdef OW_WIFI_WALK
    if(!root)return JNI_FALSE;
    auto chars=env->GetStringUTFChars(root,nullptr);if(!chars)return JNI_FALSE;
    std::string path(chars);env->ReleaseStringUTFChars(root,chars);
    try{
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        const auto saved=ow::wifi::inspect(path);
        return saved.state==ow::wifi::State::Active||saved.state==ow::wifi::State::Frozen||
            saved.state==ow::wifi::State::Registered||saved.state==ow::wifi::State::RegisteredFrozen;
    }catch(...){return JNI_FALSE;}
#else
    (void)env;(void)root;return JNI_FALSE;
#endif
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_cleanLocalRegistration(JNIEnv* env,jclass,jstring root){
    if(!root)return JNI_FALSE;
    auto a=env->GetStringUTFChars(root,nullptr);if(!a)return JNI_FALSE;
    std::string path(a),error;env->ReleaseStringUTFChars(root,a);
    try{return ow::local::clean(path,error);}catch(...){return JNI_FALSE;}
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_localReplacementResult(JNIEnv* env,jclass,jstring root){
    if(!root)return nullptr;
    auto a=env->GetStringUTFChars(root,nullptr);if(!a)return nullptr;
    std::string path(a),error;env->ReleaseStringUTFChars(root,a);
    try{
        auto data=ow::local::replaceableResult(path,error);
        return data?env->NewStringUTF(data->c_str()):nullptr;
    }catch(...){return nullptr;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_finishLocalWalk(JNIEnv* env,jclass,jstring id) {
    if(!runtime||!runtime->session||!runtime->session->transfer())return JNI_TRUE;
    if(runtime->remote)return JNI_TRUE; // An old local completion cannot clear a wireless walk.
    if(!id)return JNI_FALSE;
    const char* text=env->GetStringUTFChars(id,nullptr);
    if(!text)return JNI_FALSE;
    bool match=runtime->session->transfer()->walkId==text;
    env->ReleaseStringUTFChars(id,text);
    if(match)runtime.reset();
    return match;
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_refreshRemoteWalk(JNIEnv*,jclass) {
#ifdef OW_WIFI_WALK
    if(!runtime||!runtime->remote)return JNI_TRUE;
    if(!runtime->session||runtime->registrationId.empty())return JNI_FALSE;
    try {
        auto paths=profilePath(runtime->root);
        if(paths.remote){
            if(runtime->base==paths.base)return JNI_TRUE;
            if(paths.id!=runtime->registrationId&&!ow::wifi::retired(runtime->root,runtime->registrationId))return JNI_FALSE;
            // A verified successor or a new replacement is now authoritative.
            runtime.reset();return JNI_TRUE;
        }
        if(!ow::wifi::retired(runtime->root,runtime->registrationId))return JNI_FALSE;
        runtime.reset();
        return JNI_TRUE;
    } catch(const std::exception&) {return JNI_FALSE;}
#else
    return JNI_TRUE;
#endif
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_theme(JNIEnv* env,jclass,jbyteArray bytes,jboolean apply) {
    if(!ready())return env->NewStringUTF("Walker is not ready.");
    if(!bytes){
        if(apply){runtime->framebuffer.setUiTheme(nullptr);runtime->theme.reset();runtime->game->wakeAfterLocalConfiguration();}
        return nullptr;
    }
    const auto length=env->GetArrayLength(bytes);
    if(length<=0 || static_cast<std::size_t>(length)>kMaxUiThemeBytes)return env->NewStringUTF("Theme file size outside limit.");
    try {
        std::string doc(static_cast<std::size_t>(length),'\0'),error;
        env->GetByteArrayRegion(bytes,0,length,reinterpret_cast<jbyte*>(doc.data()));
        if(env->ExceptionCheck())return nullptr;
        auto theme=parseUiTheme(doc,error);
        if(!theme)return env->NewStringUTF(error.c_str());
        if(apply){
            runtime->theme=std::move(theme);
            runtime->framebuffer.setUiTheme(runtime->theme.get());
            runtime->game->wakeAfterLocalConfiguration();
        }
        return nullptr;
    } catch(const std::exception&){return env->NewStringUTF("Could not load theme.");}
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_soundTheme(JNIEnv* env,jclass,jbyteArray bytes,jboolean apply) {
    if(!ready())return env->NewStringUTF("Walker is not ready.");
    if(!bytes){if(apply){runtime->soundTheme.reset();runtime->audio.pending=0;runtime->game->wakeAfterLocalConfiguration();}return nullptr;}
    const auto length=env->GetArrayLength(bytes);
    if(length<=0||static_cast<std::size_t>(length)>kMaxSoundThemeBytes)return env->NewStringUTF("Sound theme file size outside limit.");
    try {
        std::string doc(static_cast<std::size_t>(length),'\0'),error;
        env->GetByteArrayRegion(bytes,0,length,reinterpret_cast<jbyte*>(doc.data()));
        if(env->ExceptionCheck())return nullptr;
        auto theme=parseSoundTheme(doc,error);
        if(!theme)return env->NewStringUTF(error.c_str());
        if(apply){runtime->soundTheme=std::move(theme);runtime->audio.pending=0;runtime->game->wakeAfterLocalConfiguration();}
        return nullptr;
    }catch(const std::exception&){return env->NewStringUTF("Could not load sound theme.");}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_canImportDemoArt(JNIEnv*,jclass) {
    return ready()&&runtime->canImportDemoArt();
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_demoArt(JNIEnv* env,jclass,jbyteArray bytes,jboolean apply) {
    if(!ready()||!runtime->canImportDemoArt())return env->NewStringUTF("Bulbasaur demo artwork is available only in the demo, not a transferred walk.");
    if(!bytes){
        if(!runtime->demoArt({},apply))return env->NewStringUTF("Unable to restore default artwork.");
        if(apply)runtime->game->wakeAfterLocalConfiguration();
        return nullptr;
    }
    const auto n=env->GetArrayLength(bytes);
    if(n!=static_cast<jsize>(Runtime::demoArtBytes))return env->NewStringUTF("Expected two 64x48 and two 32x24 demo frames.");
    std::array<char,Runtime::demoArtBytes> data{};
    env->GetByteArrayRegion(bytes,0,n,reinterpret_cast<jbyte*>(data.data()));
    if(env->ExceptionCheck())return nullptr;
    if(!runtime->demoArt(std::string_view(data.data(),data.size()),apply))
        return env->NewStringUTF("Invalid demo sprite pixels.");
    if(apply)runtime->game->wakeAfterLocalConfiguration();
    return nullptr;
}
JNIEXPORT jint JNICALL Java_org_openwalker_app_NativeWalker_demoBackgroundId(JNIEnv*,jclass) {
    return ready()?runtime->demoBackgroundId():0;
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_demoRouteArt(JNIEnv* env,jclass,jbyteArray bytes,jboolean apply) {
    if(!ready() || !runtime->demoBackgroundId())
        return env->NewStringUTF("Route art is available only for the built-in demo.");
    auto art=runtime->session->view().sprites.route;
    if(bytes){
        constexpr auto count=kRouteWidth*kRouteHeight;
        if(env->GetArrayLength(bytes)!=count)return env->NewStringUTF("Invalid route artwork size.");
        std::array<jbyte,count> data{};
        env->GetByteArrayRegion(bytes,0,count,data.data());
        if(env->ExceptionCheck())return nullptr;
        for(auto c:data)if(c!='.' && (c<'0'||c>'3'))return env->NewStringUTF("Invalid route artwork pixels.");
        if(apply){
            for(std::size_t i=0;i<data.size();++i)
                runtime->demoRoute[i]=data[i]=='.'?Shade::Transparent:static_cast<Shade>(data[i]-'0');
            art={kRouteWidth,kRouteHeight,runtime->demoRoute.data(),runtime->demoRoute.size()};
        }
    }
    if(apply){
        if(!runtime->game->setDemoRouteArt(art))return env->NewStringUTF("Unable to apply route artwork.");
        runtime->game->wakeAfterLocalConfiguration();
    }
    return nullptr;
}
// The adapter asks the actual persisted session for identities; it never
// infers species from a route seed or a numbered ROM archive filename.
JNIEXPORT jintArray JNICALL Java_org_openwalker_app_NativeWalker_demoEncounterKeys(JNIEnv* env,jclass) {
    if(!ready() || !runtime->canImportDemoArt())return nullptr;
    const auto entries=runtime->session->view().encounters;
    std::array<jint,12> keys{};
    for(unsigned i=0;i<entries.size();++i){
        keys[i*4]=entries[i].species;
        keys[i*4+1]=entries[i].form;
        keys[i*4+2]=entries[i].gender;
        keys[i*4+3]=entries[i].shiny?1:0;
    }
    auto result=env->NewIntArray(static_cast<jsize>(keys.size()));
    if(result)env->SetIntArrayRegion(result,0,static_cast<jsize>(keys.size()),keys.data());
    return result;
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_demoEncounterArt(JNIEnv* env,jclass,jbyteArray bytes,jboolean apply) {
    if(!ready() || !runtime->canImportDemoArt())
        return env->NewStringUTF("Encounter artwork is available only in the demo, not a transferred walk.");
    if(!bytes){
        if(!runtime->demoEncounterArt({},apply))return env->NewStringUTF("Unable to restore default encounter artwork.");
        if(apply)runtime->game->wakeAfterLocalConfiguration();
        return nullptr;
    }
    const auto n=env->GetArrayLength(bytes);
    if(n<1 || static_cast<std::size_t>(n)>Runtime::demoEncounterBytes)
        return env->NewStringUTF("Invalid encounter artwork size.");
    std::array<char,Runtime::demoEncounterBytes> data{};
    env->GetByteArrayRegion(bytes,0,n,reinterpret_cast<jbyte*>(data.data()));
    if(env->ExceptionCheck())return nullptr;
    if(!runtime->demoEncounterArt(std::string_view(data.data(),static_cast<std::size_t>(n)),apply))
        return env->NewStringUTF("Invalid encounter sprite frames.");
    if(apply)runtime->game->wakeAfterLocalConfiguration();
    return nullptr;
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_canSetDemoNoSleep(JNIEnv*,jclass) {
    return ready()&&runtime->game->canSetDemoNoSleep()&&runtime->canImportDemoArt();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_demoNoSleep(JNIEnv*,jclass,jboolean enabled) {
    return ready()&&runtime->canImportDemoArt()&&runtime->game->setDemoNoSleep(enabled);
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_noSleep(JNIEnv*,jclass) {
    return ready()&&runtime->game->noSleep();
}
JNIEXPORT void JNICALL Java_org_openwalker_app_NativeWalker_resumeNoSleep(JNIEnv*,jclass,jint awayMs) {
    if(!ready())return;
    runtime->time();
    runtime->game->resumeNoSleep(static_cast<std::uint32_t>(std::clamp(awayMs,0,90000)));
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_save(JNIEnv*,jclass) {
    if(!ready()) return JNI_FALSE;
    runtime->time(); return runtime->save();
}
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_trackingProfile(JNIEnv* env,jclass) {
    if(!ready()||!runtime->session)return nullptr;
    const auto key=runtime->base+"|"+std::to_string(runtime->profile.sessionFingerprint)+"|"+std::to_string(runtime->sequence);
    return env->NewStringUTF(key.c_str());
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_resetCounter(JNIEnv*,jclass) {
    if(!ready()) return JNI_FALSE;
    runtime->steps.reset();
    return runtime->save();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_sample(JNIEnv*,jclass,jlong total) {
    if(!ready()) return JNI_FALSE;
    if(!runtime->session||total<0||total>UINT32_MAX)return JNI_TRUE;
    runtime->time();
    runtime->steps.accept(static_cast<std::uint32_t>(total));
    runtime->game->addSteps(runtime->steps.pollSteps().value_or(0));
    if(runtime->registered&&runtime->game->walkState().totalSteps)runtime->game->setReceiveAvailable(false);
    return runtime->save();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_press(JNIEnv*,jclass,jint button) {
    if(!ready()) return JNI_FALSE;
    if(button<0 || button>2) return JNI_TRUE;
    runtime->time();
    runtime->game->press(static_cast<Button>(button));
    return runtime->save();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_frame(JNIEnv* env,jclass,jint elapsed,jboolean held,jintArray result) {
    if(!ready() || !result || env->GetArrayLength(result)!=kScreenWidth*kScreenHeight) return JNI_FALSE;
    runtime->time();
    runtime->game->tick(static_cast<std::uint32_t>(std::clamp(elapsed,0,90000)),held);
    runtime->game->draw(runtime->framebuffer);
    if(!runtime->session&&runtime->game->awake()&&runtime->game->screen()==Screen::Home){
        const auto line=[](int y,const char* text){
            runtime->framebuffer.text((kScreenWidth-Framebuffer::textWidth(text))/2,y,text);
        };
        line(12,"NOT LINKED");line(31,"NO POKEMON");
    }
    std::array<jint,kScreenWidth*kScreenHeight> pixels{};
    const auto contrast=runtime->game->settings().contrast;
    const auto awake=runtime->game->awake();
    for(std::size_t i=0;i<pixels.size();++i) {
        const auto c=lcdColor(runtime->framebuffer.pixels()[i],contrast,awake);
        pixels[i]=static_cast<jint>(0xff000000u|(static_cast<unsigned>(c.r)<<16)|
                     (static_cast<unsigned>(c.g)<<8)|c.b);
    }
    env->SetIntArrayRegion(result,0,pixels.size(),pixels.data());
    return JNI_TRUE;
}
JNIEXPORT jint JNICALL Java_org_openwalker_app_NativeWalker_takeSound(JNIEnv*,jclass) {
    if(!ready()) return -1;
    const int sound=runtime->audio.pending;
    runtime->audio.pending=-1; return sound;
}
JNIEXPORT jshortArray JNICALL Java_org_openwalker_app_NativeWalker_tone(JNIEnv* env,jclass,jint sound) {
    if(!ready()||sound<1||sound>static_cast<int>(kSoundCueCount*2))return nullptr;
    try {
        std::vector<std::int16_t> data(kSoundMaxSamples);
        const auto size=renderSound(data.data(),data.size(),static_cast<SoundCue>((sound-1)%kSoundCueCount),
            static_cast<std::uint8_t>(1+(sound-1)/kSoundCueCount),runtime->soundTheme.get());
        auto output=env->NewShortArray(static_cast<jsize>(size));
        if(output)env->SetShortArrayRegion(output,0,static_cast<jsize>(size),data.data());
        return output;
    } catch(const std::exception&){return nullptr;}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_NativeWalker_battery(JNIEnv*,jclass,jint level) {
    if(ready()) runtime->game->setBatteryStatus(level<0?BatteryStatus::Unknown:
        level<=10?BatteryStatus::Low:BatteryStatus::Normal);
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_awake(JNIEnv*,jclass) {
    return ready() && runtime->game->awake();
}
}
