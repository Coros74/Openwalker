#include <jni.h>
#include "pwx/walker.hpp"
#include "pwx/step_source.hpp"
#include "pwx/hgss/routes.hpp"
#include "local_profile.hpp"
#include "system_clock.hpp"
#include "pwx/sound_theme.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <fstream>
#include <string>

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
    explicit Runtime(const std::string& dir):store(dir+"/walker"),base(dir+"/walker") {}
    platform::ProfileStore store;
    std::string base;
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
    bool canImportDemoArt() const noexcept {
        const auto view=session->view();
        return !session->transfer() && session->catalog()=="hgss" && view.trainerName=="DEMO" &&
            view.companion.species==1 && view.walkingPokemon;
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
    void time() { if(auto now=clock.now()) game->observeTime(*now); }
    bool save() {
        if(!healthy) return false;
        auto checkpoint=game->checkpoint();
        if(!checkpoint) { healthy=false; return false; }
        profile.walker=*checkpoint;
        profile.systemSteps=steps.counter.baseline();
        healthy=store.save(profile);
        return healthy;
    }
    std::string init() {
        profile.seed=platform::localSeconds();
        profile.walker.rng=static_cast<std::uint32_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        const auto loaded=store.load(profile);
        if(loaded==platform::LoadProfile::Invalid) return "Walker profile damaged; original files preserved.";
        std::string demo,error;
        if(!profile.sessionFingerprint) {
            const auto* course=hgss::course(profile.courseId);
            if(!course) return "Invalid demo course.";
            demo=makeDemoSessionJson("hgss",std::to_string(course->id),course->route(),
                hgss::selectEncounters(*course,profile.seed,profile.type1,profile.type2),
            placeholderBackground(course->backgroundId));
        }
        const bool hasProfile=loaded==platform::LoadProfile::Loaded;
        const auto incoming=base.substr(0,base.rfind('/'))+"/incoming-session.json";
        session=platform::prepareSession(profile,hasProfile,base.c_str(),
            hasProfile?nullptr:incoming.c_str(),true,demo,error);
        if(!session) return error;
        game=std::make_unique<WalkerGame>(session->view());
        if(!game->restore(profile.walker)) return "Invalid walker profile.";
        game->setAudioOutput(&audio);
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
        theme=platform::loadUiTheme(base+".theme.json",error);
        framebuffer.setUiTheme(theme.get());
        soundTheme=platform::loadSoundTheme(base+".sound.json",error);
        time();
        // A new registration starts at an observed hardware baseline.
        // Do not claim steps when our service was stopped or killed.
        if(!save()) return "Unable to save walker profile.";
        return {};
    }
};
std::unique_ptr<Runtime> runtime;
bool ready() noexcept { return runtime && runtime->healthy; }
}
extern "C" {
JNIEXPORT jstring JNICALL Java_org_openwalker_app_NativeWalker_init(JNIEnv* env,jclass,jstring directory) {
    if(runtime) return runtime->healthy?nullptr:env->NewStringUTF("Walker profile could not be saved.");
    if(!directory) return env->NewStringUTF("Missing application storage.");
    const char* chars=env->GetStringUTFChars(directory,nullptr);
    if(!chars) return nullptr;
    std::string dir(chars);
    env->ReleaseStringUTFChars(directory,chars);
    try {
        auto next=std::make_unique<Runtime>(dir);
        auto error=next->init();
        if(!error.empty()) return env->NewStringUTF(error.c_str());
        runtime=std::move(next);
        return nullptr;
    } catch(const std::exception&) {
        return env->NewStringUTF("Unable to initialize walker.");
    }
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
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_canSetDemoNoSleep(JNIEnv*,jclass) {
    return ready()&&runtime->game->canSetDemoNoSleep()&&runtime->canImportDemoArt();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_demoNoSleep(JNIEnv*,jclass,jboolean enabled) {
    return ready()&&runtime->canImportDemoArt()&&runtime->game->setDemoNoSleep(enabled);
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_noSleep(JNIEnv*,jclass) {
    return ready()&&runtime->game->noSleep();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_save(JNIEnv*,jclass) {
    if(!ready()) return JNI_FALSE;
    runtime->time(); return runtime->save();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_resetCounter(JNIEnv*,jclass) {
    if(!ready()) return JNI_FALSE;
    runtime->steps.reset();
    return runtime->save();
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_NativeWalker_sample(JNIEnv*,jclass,jlong total) {
    if(!ready()) return JNI_FALSE;
    if(total<0 || total>UINT32_MAX) return JNI_TRUE;
    runtime->time();
    runtime->steps.accept(static_cast<std::uint32_t>(total));
    runtime->game->addSteps(runtime->steps.pollSteps().value_or(0));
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
