#include <3ds.h>
#include "pwx/walker.hpp"
#ifndef PWX_WITH_HGSS_DEMO
#define PWX_WITH_HGSS_DEMO 1
#endif
#if PWX_WITH_HGSS_DEMO
#include "pwx/hgss/routes.hpp"
#include "save_manager.hpp"
#include "picker_chime.hpp"
#include "picker_music.hpp"
#include "walk_enhancements.hpp"
#include "native_local.hpp"
#include "native_progress.hpp"
#include "return_journal.hpp"
#endif
#include "asset_import.hpp"
#include "asset_music.hpp"
#include "asset_art.hpp"
#include "../common/system_clock.hpp"
#include "../common/local_profile.hpp"
#include "native_startup.hpp"
#include "native_controller.hpp"
#include "walker_case.hpp"
#include "walker_case_menu.hpp"
#include "walker_home_menu.hpp"
#include "pwx/sound_theme.hpp"
#include "pwx/step_source.hpp"
#if PWX_WITH_WIFI_TEST
#include "native_remote_walker.hpp"
#include "pwx/host/native_departure.hpp"
#include "native_trainer.hpp"
#include "wireless_board.hpp"
#if PWX_WITH_HGSS_DEMO
#include "native_remote_host.hpp"
#endif
#endif
#include <sys/stat.h>
#include <cerrno>
#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>

namespace {
class ThreeDSStepSource final : public pwx::StepSource {
public:
    explicit ThreeDSStepSource(std::optional<std::uint32_t> baseline):counter_(baseline) {
        active_=R_SUCCEEDED(ptmuInit());
        if(!active_) std::printf("\nPedometer unavailable.\n");
    }
    ~ThreeDSStepSource() override { if(active_) ptmuExit(); }
    std::optional<std::uint32_t> pollSteps() noexcept override {
        if(!active_) return std::nullopt;
        u32 total=0;
        if(R_SUCCEEDED(PTMU_GetTotalStepCount(&total))) {
            reported_=false; return counter_.sample(total);
        }
        // The bottom screen may be graphical; don't write through a stale
        // console framebuffer. A failed sample is retried next poll.
        reported_=true;
        return std::nullopt;
    }
    bool needsAttention() const noexcept { return !active_||reported_; }
    pwx::BatteryStatus battery() const noexcept {
        u8 level=0;
        if(!active_ || R_FAILED(PTMU_GetBatteryLevel(&level)) || level>5)
            return pwx::BatteryStatus::Unknown;
        return level<=1?pwx::BatteryStatus::Low:pwx::BatteryStatus::Normal;
    }
    void rebase(std::optional<std::uint32_t> baseline) noexcept { counter_=pwx::StepCounter(baseline); }
    std::optional<std::uint32_t> baseline() const noexcept { return counter_.baseline(); }
private:
    pwx::StepCounter counter_;
    bool active_=false,reported_=false;
};
class ThreeDSAudio final : public pwx::AudioOutput {
public:
    ThreeDSAudio() {
        if(R_FAILED(ndspInit())) return;
        active_=true;
        samples_=static_cast<std::int16_t*>(linearAlloc(2*pwx::kSoundMaxSamples*sizeof(std::int16_t)));
        if(!samples_) return;
        ndspChnReset(0);
        ndspChnSetFormat(0,NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(0,static_cast<float>(pwx::kSoundRate));
        float mix[12]{}; mix[0]=1.0f; mix[1]=1.0f;
        ndspChnSetMix(0,mix);
    }
    ~ThreeDSAudio() override {
        if(active_) { ndspChnWaveBufClear(0); ndspExit(); }
        if(samples_) linearFree(samples_);
    }
    bool available()const noexcept{return active_;}
    void setTheme(const pwx::SoundTheme* theme) noexcept {theme_=theme;}
    void play(pwx::SoundCue cue,std::uint8_t volume) noexcept override {
        if(!samples_) return;
        ndspChnWaveBufClear(0);
        if(!volume) return;
        for(unsigned i=0;i<buffers_.size();++i) {
            auto& b=buffers_[i];
            if(b.status!=NDSP_WBUF_FREE && b.status!=NDSP_WBUF_DONE) continue;
            auto* data=samples_+i*pwx::kSoundMaxSamples;
            const auto n=pwx::renderSound(data,pwx::kSoundMaxSamples,cue,volume,theme_);
            if(!n)return;
            DSP_FlushDataCache(data,n*sizeof(std::int16_t));
            b={}; b.data_vaddr=data; b.nsamples=n;
            ndspChnWaveBufAdd(0,&b); return;
        }
    }
private:
    bool active_=false;
    const pwx::SoundTheme* theme_=nullptr;
    std::int16_t* samples_=nullptr;
    std::array<ndspWaveBuf,2> buffers_{};
};
#if PWX_WITH_HGSS_DEMO
class NativePickerChime {
public:
    NativePickerChime(bool audioAvailable,unsigned volume) {
        using namespace pwx::platform;
        const auto gain=pickerChimeGain(volume);
        if(!audioAvailable||gain==0)return;
        samples_=static_cast<std::int16_t*>(linearAlloc(kPickerChimeFrames*sizeof(std::int16_t)));
        if(!samples_)return;
        synthesizePickerChime(samples_);
        DSP_FlushDataCache(samples_,kPickerChimeFrames*sizeof(std::int16_t));
        ndspChnReset(channel);
        ndspChnSetFormat(channel,NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(channel,static_cast<float>(kPickerChimeRate));
        float mix[12]={gain,gain};ndspChnSetMix(channel,mix);
    }
    ~NativePickerChime(){
        if(!samples_)return;
        ndspChnWaveBufClear(channel);
        linearFree(samples_);
    }
    NativePickerChime(const NativePickerChime&)=delete;
    NativePickerChime& operator=(const NativePickerChime&)=delete;

    void select() noexcept {
        if(!samples_)return;
        // Keep the same one-voice retrigger behavior as Android. The PCM
        // never changes after initialization; reuse only available descriptors.
        ndspChnWaveBufClear(channel);
        for(auto& buffer:buffers_){
            if(buffer.status!=NDSP_WBUF_FREE&&buffer.status!=NDSP_WBUF_DONE)continue;
            buffer={};
            buffer.data_vaddr=samples_;
            buffer.nsamples=pwx::platform::kPickerChimeFrames;
            ndspChnWaveBufAdd(channel,&buffer);
            return;
        }
    }
private:
    static constexpr int channel=2;
    std::int16_t* samples_=nullptr;
    std::array<ndspWaveBuf,2> buffers_{};
};

#endif

class ThreeDSController final : public pwx::Controller {
public:
    void scan() {
        hidScanInput();
        const u32 keys = hidKeysDown();
        held_=(hidKeysHeld()&KEY_A)!=0;
        exit_ = (keys & KEY_START) != 0;
        count_ = 0;
        index_ = 0;
        circlePosition stick{};
        hidCircleRead(&stick);
        const auto analog = axis_.update(stick.dx, 70, 35);
        if (const auto direction=pwx::platform::walkerDirection(keys,analog))
            events_[count_++] = *direction;
        if (keys & KEY_A) events_[count_++] = pwx::Button::Confirm;
    }
    std::optional<pwx::Button> poll() override {
        if (index_ < count_) return events_[index_++];
        return std::nullopt;
    }
    bool exitRequested() const { return exit_; }
    bool confirmHeld() const noexcept override { return held_; }

private:
    pwx::HorizontalAxis axis_;
    std::array<pwx::Button, 2> events_{};
    std::size_t count_ = 0, index_ = 0;
    bool exit_ = false, held_=false;
};

void beginWalkerMenu(){
    gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM,true);
}

void presentWalkerMenu(const pwx::platform::HomeMenu& menu,std::string_view notice,bool dimmed=false){
    u16 h=0,w=0;
    auto* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&h,&w);
    if(pixels){
        pwx::platform::drawHomeMenu({pixels,w,h},menu,notice);
        if(dimmed)for(std::size_t i=0;i<static_cast<std::size_t>(w)*h*3;++i)
            pixels[i]=static_cast<std::uint8_t>((pixels[i]+64)/2);
    }
}

void present(const pwx::Framebuffer& screen,std::uint8_t contrast,bool awake,
             pwx::platform::WalkerCase skin) {
    // libctru uses a rotated, column-major top framebuffer with BGR bytes.
    u16 rotatedWidth=0,rotatedHeight=0;
    auto* pixels=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,&rotatedWidth,&rotatedHeight);
    pwx::platform::drawWalkerCase(pixels,rotatedHeight,rotatedWidth,screen,contrast,awake,skin);
}

enum class CaseMenuResult { Back, Saved, Failed, Exit };
CaseMenuResult chooseWalkerCase(const pwx::Framebuffer& screen,std::uint8_t contrast,bool awake,
                               const std::string& path,pwx::platform::WalkerCase& active) {
    using namespace pwx::platform;
    struct BottomGraphics {
        BottomGraphics(){
            gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
            gfxSetDoubleBuffering(GFX_BOTTOM,true);
        }
        ~BottomGraphics(){consoleInit(GFX_BOTTOM,nullptr);}
    } bottomGraphics;
    CaseSelection selection{static_cast<unsigned>(active)};
    while(aptMainLoop()){
        hidScanInput();
        const auto keys=hidKeysDown();
        if(keys&KEY_START)return CaseMenuResult::Exit;
        if(keys&KEY_B)return CaseMenuResult::Back;
        if(keys&(KEY_DLEFT|KEY_DUP))selection.move(-1);
        if(keys&(KEY_DRIGHT|KEY_DDOWN))selection.move(1);
        auto touch=CaseTouch::None;
        if(keys&KEY_TOUCH){
            touchPosition point{};
            hidTouchRead(&point);
            touch=selection.touch(point.px,point.py);
        }
        if(touch==CaseTouch::Cancel)return CaseMenuResult::Back;
        if((keys&KEY_A)||touch==CaseTouch::Apply){
            const auto skin=static_cast<WalkerCase>(selection.option);
            if(skin!=active&&!saveWalkerCase(path,skin))return CaseMenuResult::Failed;
            active=skin;
            return CaseMenuResult::Saved;
        }
        u16 h=0,w=0;
        auto* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&h,&w);
        if(pixels)drawCaseMenu({pixels,w,h},selection.option,static_cast<unsigned>(active));
        present(screen,contrast,awake,static_cast<WalkerCase>(selection.option));
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    return CaseMenuResult::Exit;
}
} // namespace

// The bounded peer roster/team and dual-slot profile serialization use
// value snapshots. Reserve enough stack for nested codec/save calls.
extern "C" { unsigned int __stacksize__=1024*1024; }

int main() {
    gfxInitDefault();
    gfxSet3D(false);
    consoleInit(GFX_BOTTOM, nullptr);
    const auto quitWithError=[](const char* message) {
        consoleInit(GFX_BOTTOM,nullptr);
        std::printf("\n%s\nPress START to exit.\n",message);
        while(aptMainLoop()) {
            hidScanInput(); if(hidKeysDown()&KEY_START) break; gspWaitForVBlank();
        }
        gfxExit(); return 1;
    };
    constexpr const char* current="sdmc:/3ds/OpenWalker";
    constexpr const char* legacy="sdmc:/3ds/PokewalkerX";
    const auto currentBase=std::string(current)+"/walker";
    const auto legacyBase=std::string(legacy)+"/walker";
    auto base=pwx::platform::nativeProfileDataPresent(currentBase)?currentBase:
        pwx::platform::nativeProfileDataPresent(legacyBase)?legacyBase:currentBase;
    // Also retain an unconsumed incoming session from the prior directory
    // when no walk has started and no new incoming file was supplied.
    if(base==currentBase && !pwx::platform::nativeProfileDataPresent(currentBase) &&
       !pwx::platform::profileFilePresent(std::string(current)+"/incoming-session.json") &&
       pwx::platform::profileFilePresent(std::string(legacy)+"/incoming-session.json")) base=legacyBase;
    const auto* folder=base==legacyBase?legacy:current;
    if(mkdir(folder,0777)!=0 && errno!=EEXIST)
        return quitWithError("Cannot create local walker folder.");
    const auto incoming=std::string(folder)+"/incoming-session.json";
    const auto casePath=std::string(folder)+"/walker-case.cfg";
    auto skin=pwx::platform::loadWalkerCase(casePath);
    pwx::platform::LocalProfile fresh;
    fresh.seed=pwx::platform::localSeconds();
    fresh.walker.rng=static_cast<std::uint32_t>(svcGetSystemTick());
    std::string legacyDemo,error;
#if PWX_WITH_HGSS_DEMO
    // Only for checking a legacy pre-fingerprint cache. Never start one.
    {
        pwx::platform::LocalProfile old=fresh;
        pwx::platform::ProfileStore previous(base);
        if(previous.load(old)==pwx::platform::LoadProfile::Loaded && !old.sessionFingerprint &&
           pwx::platform::profileFilePresent(base+".session.json")){
            const auto* course=pwx::hgss::course(old.courseId);
            if(!course)return quitWithError("Invalid legacy walker course.");
            legacyDemo=pwx::makeDemoSessionJson("hgss",std::to_string(course->id),course->route(),
                pwx::hgss::selectEncounters(*course,old.seed,old.type1,old.type2),
                pwx::placeholderBackground(course->backgroundId));
        }
    }
#endif
#if PWX_WITH_HGSS_DEMO
    if(mkdir(current,0777)!=0&&errno!=EEXIST)return quitWithError("Cannot open OpenWalker data folder.");
    pwx::platform::NativeLocal local(current);
    if(!local.read(error))return quitWithError(error.c_str());
#endif
#if PWX_WITH_WIFI_TEST
    using pwx::platform::RemoteWalkerState;
    auto remote=pwx::platform::inspectNativeRemoteWalker(current,error);
    const auto remoteRegistered=[&]{return remote==RemoteWalkerState::Registered||remote==RemoteWalkerState::RegisteredFrozen;};
    const auto remoteActive=[&]{return remote==RemoteWalkerState::Active||remote==RemoteWalkerState::Frozen||remoteRegistered();};
    const auto remoteFrozen=[&]{return remote==RemoteWalkerState::Frozen||remote==RemoteWalkerState::RegisteredFrozen;};
    if(remote==RemoteWalkerState::Error)return quitWithError(error.c_str());
#if PWX_WITH_HGSS_DEMO
    if(remote!=RemoteWalkerState::Idle&&local.busy()){
        // Only an explicitly suspended clean registration may coexist with
        // a pending replacement. A completed replacement retires fallback.
        if(local.fallbackRegistration()&&
           (remote==RemoteWalkerState::Active||remote==RemoteWalkerState::Frozen)){
            if(!pwx::platform::retirePriorNativeLocal(current,local,error))return quitWithError(error.c_str());
        }else if(remote==RemoteWalkerState::Registered&&pwx::platform::nativeRemoteFallbackPresent(current)&&
                 local.active()&&!local.registered()){
            if(!pwx::platform::retireNativeRemoteForLocal(current,local,error))return quitWithError(error.c_str());
            remote=pwx::platform::inspectNativeRemoteWalker(current,error);
            if(remote!=RemoteWalkerState::Idle)return quitWithError("Conflicting registration; files preserved.");
        }else if(!(local.fallbackRegistration()&&remote==RemoteWalkerState::Prepared)&&
                 !(remote==RemoteWalkerState::Registered&&pwx::platform::nativeRemoteFallbackPresent(current)&&!local.active())){
            return quitWithError("Conflicting local and wireless walks; files preserved.");
        }
    }
#endif
#endif
    const auto frozenTransfer=[&]{
        bool frozen=false;
#if PWX_WITH_WIFI_TEST
        frozen=remoteFrozen()||remote==RemoteWalkerState::Prepared;
#endif
#if PWX_WITH_HGSS_DEMO
        frozen=frozen||(local.busy()&&(!local.active()||local.returning()));
#endif
        return frozen;
    };
    const auto loadWalker=[&]() -> std::unique_ptr<pwx::platform::NativeStartup> {
#if PWX_WITH_WIFI_TEST
        if(remoteActive())return pwx::platform::openNativeRemoteWalker(current,error);
#endif
#if PWX_WITH_HGSS_DEMO
        if(local.active()){
            auto result=std::make_unique<pwx::platform::NativeStartup>();
            result->session=local.session(error);
            if(!result->session)return {};
            result->store=std::make_unique<pwx::platform::ProfileStore>(local.profilePath());
            if(result->store->load(result->profile)!=pwx::platform::LoadProfile::Loaded||
               result->profile.sessionFingerprint!=result->session->fingerprint()){
                error="Local checkpoint missing or mismatched; files preserved.";return {};
            }
            return result;
        }
#endif
        return pwx::platform::openNativeWalker(base,incoming,fresh,legacyDemo,error);
    };
    auto startup=loadWalker();
    if(!startup)return quitWithError(error.c_str());
    const auto walkerView=[&](const pwx::platform::NativeStartup& initial){
        auto view=initial.view();
#if PWX_WITH_WIFI_TEST
        if(remoteActive())view.transferLocked=true;
#endif
#if PWX_WITH_HGSS_DEMO
        if(local.active())view.transferLocked=true;
#endif
        return view;
    };
    auto game=std::make_unique<pwx::WalkerGame>(walkerView(*startup));
    if(!game->restore(startup->profile.walker))return quitWithError("Invalid walker profile; files preserved.");
#if PWX_WITH_WIFI_TEST
    if(remoteRegistered())game->setRegisteredEmpty(true);
#endif
#if PWX_WITH_HGSS_DEMO
    game->localReturnAvailable(local.active());
    if(local.registered())game->setRegisteredEmpty(true);
#endif
    ThreeDSStepSource steps(startup->profile.systemSteps);
    ThreeDSAudio audio;
    game->setAudioOutput(&audio);
    ThreeDSController controller;
    pwx::Framebuffer screen;
    pwx::platform::NativeAssetStore assets(base+".assets");
    assets.load();
    std::unique_ptr<pwx::UiTheme> theme;
    std::unique_ptr<pwx::SoundTheme> soundTheme;
    const auto applyAssets=[&]{
        const auto& imported=assets.current();
        if(imported.icons.empty())theme=pwx::platform::loadUiTheme(base+".theme.json",error);
        else theme=pwx::parseUiTheme(imported.icons,error);
        if(!error.empty())std::printf("Ignoring invalid UI theme: %s\n",error.c_str());
        screen.setUiTheme(theme.get());
        if(imported.sounds.empty()){
            soundTheme=pwx::platform::loadSoundTheme(base+".sound.json",error);
            if(!soundTheme&&error.empty())
                soundTheme=pwx::platform::loadSoundTheme(std::string(folder)+"/native-sound-scores.json",error);
        }else soundTheme=pwx::parseSoundTheme(imported.sounds,error);
        if(!error.empty())std::printf("Ignoring invalid sound theme: %s\n",error.c_str());
        audio.setTheme(soundTheme.get());

    };
    applyAssets();
    pwx::platform::SystemClock clock;
    const auto readSteps=[&] {
        if(frozenTransfer())return;
        if(auto time=clock.now()) game->observeTime(*time);
        if(auto count=steps.pollSteps()) game->addSteps(*count);
        game->setBatteryStatus(steps.battery());
    };
    const auto save=[&] {
        if(frozenTransfer())return true;
        const auto saved=game->checkpoint();
        if(!saved) return false;
        startup->profile.walker=*saved; startup->profile.systemSteps=steps.baseline();
        return startup->store->save(startup->profile);
    };
    readSteps(); // establish/restore the device counter before crediting any steps
    if(!save()) return quitWithError("Cannot save walker profile.");
#if PWX_WITH_HGSS_DEMO || PWX_WITH_WIFI_TEST
    const auto reloadWalker=[&]{
        auto next=loadWalker();
        if(!next)return false;
        auto nextGame=std::make_unique<pwx::WalkerGame>(walkerView(*next));
#if PWX_WITH_HGSS_DEMO
        nextGame->localReturnAvailable(local.active());
        if(local.registered())nextGame->setRegisteredEmpty(true);
#endif
        if(!nextGame->restore(next->profile.walker)){error="Invalid local checkpoint.";return false;}
#if PWX_WITH_WIFI_TEST
        if(remoteRegistered())nextGame->setRegisteredEmpty(true);
#endif
        nextGame->setAudioOutput(&audio);
        game=std::move(nextGame);
        startup=std::move(next);
        steps.rebase(startup->profile.systemSteps);
        return true;
    };
#endif
#if PWX_WITH_WIFI_TEST
    const auto cleanRegistered=[&]{
        return game->registeredEmpty()&&!frozenTransfer()&&!game->walkingPokemon()&&
            !game->walkState().totalSteps&&!game->walkState().watts&&
            !game->inventory().count()&&!game->captures().count()&&!game->peers().giftCount();
    };
    const auto setReceiveAvailable=[&]{
        const bool remoteEmpty=remote==RemoteWalkerState::Registered&&!game->walkingPokemon();
        bool allowed=(startup->unregistered()||cleanRegistered()||remoteEmpty)&&!frozenTransfer();
#if PWX_WITH_HGSS_DEMO
        const bool localEmpty=local.registered()&&!game->walkingPokemon()&&!frozenTransfer();
        allowed=(allowed&&!local.busy())||localEmpty;
#endif
        game->setReceiveAvailable(allowed);
        game->remoteReturnAvailable(remoteActive());
    };
    setReceiveAvailable();
#endif
    pwx::platform::HomeMenu menu(PWX_WITH_HGSS_DEMO != 0,PWX_WITH_WIFI_TEST != 0);
    std::string menuNotice;
#if PWX_WITH_HGSS_DEMO
    if(local.busy()&&(!local.active()||local.returning()))
        menuNotice="Transfer pending. Close the game, then choose Transfer Recovery to resume.";
#endif
#if PWX_WITH_WIFI_TEST
    if(remoteFrozen())menuNotice="Return pending. Use Transfer Recovery to retry.";
    else if(remote==RemoteWalkerState::Prepared)menuNotice="Receive pending. Use Transfer Recovery to reconnect.";
#endif
    bool stepWarning=false;
    beginWalkerMenu();
    u64 previous=osGetTime(), lastSample=previous,lastSaved=previous;
    bool ok=true;
    const auto drawWalker=[&]{
        game->draw(screen);
        if(startup->unregistered()&&game->awake()&&game->screen()==pwx::Screen::Home){
            screen.text((pwx::kScreenWidth-pwx::Framebuffer::textWidth("NOT LINKED"))/2,12,"NOT LINKED");
            screen.text((pwx::kScreenWidth-pwx::Framebuffer::textWidth("NO POKEMON"))/2,31,"NO POKEMON");
        }
    };
    while (aptMainLoop()) {
        controller.scan();
        if (controller.exitRequested()) break;
        using pwx::platform::HomeAction;
        const auto keys=hidKeysDown();
        const bool noticeWasOpen=!menuNotice.empty();
        std::optional<HomeAction> action;
        if(noticeWasOpen){
            if(keys&(KEY_A|KEY_B|KEY_Y))menuNotice.clear();
            if(keys&KEY_TOUCH){
                touchPosition touch{};hidTouchRead(&touch);
                if(touch.px>=118&&touch.px<202&&touch.py>=172&&touch.py<197)menuNotice.clear();
            }
        }else{
            if(keys&KEY_DUP)menu.move(-1);
            else if(keys&KEY_DDOWN)menu.move(1);
            if(keys&KEY_TOUCH){
                touchPosition touch{};hidTouchRead(&touch);action=menu.touch(touch.px,touch.py);
            }else if(keys&KEY_Y)action=menu.action();
#if PWX_WITH_HGSS_DEMO
            if(local.active()&&!frozenTransfer()&&game->returnDestination()==pwx::ReturnDestination::LocalSave)
                action=HomeAction::LocalReturn;
#endif
        }
#if PWX_WITH_WIFI_TEST
        setReceiveAvailable();
        if(!noticeWasOpen&&!frozenTransfer()&&game->peerRequested()){
            bool saveFailed=false;
            const auto verifiedSave=[&]{
                pwx::platform::LocalProfile verify;
                pwx::platform::ProfileStore reader(startup->store->basePath());
                const bool ok=save()&&reader.load(verify)==pwx::platform::LoadProfile::Loaded&&
                    pwx::platform::encodeProfile(verify)==pwx::platform::encodeProfile(startup->profile);
                saveFailed=saveFailed||!ok;return ok;
            };
            const auto scope=startup->store->basePath()+":"+std::to_string(startup->profile.sessionFingerprint);
            const auto stay=pwx::platform::runNativeTrainerEncounter(*game,current,scope,
                std::string(startup->view().trainerName),verifiedSave,readSteps,
                startup->session?startup->session->trainerRecords():pwx::PeerExtensions{},error,
                [&](const pwx::Framebuffer& panel){
                    present(panel,game->settings().contrast,true,skin);
                    presentWalkerMenu(menu,{});
                });
            if(saveFailed)return quitWithError("Could not verify trainer checkpoint. Reopen to recover.");
            if(game->peerRequested())game->press(pwx::Button::Confirm);
            if(!stay)break;
            beginWalkerMenu();if(!error.empty())menuNotice=error;
            previous=osGetTime();readSteps();lastSample=previous;continue;
        }
        const bool receiveRequest=!noticeWasOpen&&game->receiveRequested();
        const bool returnRequest=!noticeWasOpen&&remoteActive()&&
            game->returnDestination()==pwx::ReturnDestination::AnotherDevice;
        bool localNeedsRecovery=false;
#if PWX_WITH_HGSS_DEMO
        localNeedsRecovery=local.busy()&&(!local.active()||local.returning());
#endif
        if(receiveRequest||returnRequest||(action==HomeAction::Recovery&&remote!=RemoteWalkerState::Idle&&!localNeedsRecovery)){
            error.clear();
            if(!remoteFrozen())readSteps();
            if(!save())return quitWithError("Cannot checkpoint the current walker.");
            bool receive=receiveRequest;
            if(!receiveRequest&&!returnRequest){
                enum class RecoveryChoice { Receive, Return, Game, Back };
                std::vector<std::string> labels;
                std::vector<RecoveryChoice> choices;
                const auto add=[&](RecoveryChoice choice,const char* label){choices.push_back(choice);labels.emplace_back(label);};
                if(!remoteFrozen())add(RecoveryChoice::Receive,"Resume receiving Pokemon");
                if(remoteActive())add(RecoveryChoice::Return,"Resume sending walk results");
#if PWX_WITH_HGSS_DEMO
                add(RecoveryChoice::Game,"Game save recovery");
#endif
                add(RecoveryChoice::Back,"Back");
                const auto option=pwx::platform::wireless_board::choose("Transfer recovery",
                    "Reconnect using the same device.",labels);
                if(option==-2)break;
                if(option<0||choices[option]==RecoveryChoice::Back){beginWalkerMenu();continue;}
#if PWX_WITH_HGSS_DEMO
                if(choices[option]==RecoveryChoice::Game){
                    if(!pwx::platform::runNativeRemoteRecovery(current))break;
                    beginWalkerMenu();previous=osGetTime();readSteps();lastSample=previous;continue;
                }
#endif
                receive=choices[option]==RecoveryChoice::Receive;
            }
            bool stay=true;
            if(receive){
                // The walker owns both screens during an incoming transfer.
                // Keep the case geometry and home cards intact; the LCD
                // uses only horizontal navigation and Confirm. The lower
                // menu is dimmed and its touch/Y controls are not polled.
                beginWalkerMenu();
                const auto paintReceive=[&](const pwx::Framebuffer& panel){
                    present(panel,game->settings().contrast,true,skin);
                    presentWalkerMenu(menu,{},true);
                };
                const bool resuming=remote==RemoteWalkerState::Prepared;
                const bool remoteEmpty=remote==RemoteWalkerState::Registered&&!game->walkingPokemon();
                bool localEmpty=false;
#if PWX_WITH_HGSS_DEMO
                localEmpty=local.replaceableRegistration()&&!game->walkingPokemon();
#endif
                bool blocked=!resuming&&(remoteFrozen()||(!startup->unregistered()&&!cleanRegistered()&&!remoteEmpty&&!localEmpty)||
                    (remoteActive()&&!remoteEmpty));
#if PWX_WITH_HGSS_DEMO
                if(!resuming&&local.busy()&&(!localEmpty||!local.suspendRegistrationForReview(error)))blocked=true;
#endif
                if(blocked){if(error.empty())error="Finish the current walk or return first.";}
                else stay=pwx::platform::receiveNativeRemoteWalk(current,startup->profile,error,paintReceive);
                if(stay&&!error.empty()){
                    stay=pwx::platform::showNativeReceiveNotice(paintReceive,error);
                    error.clear();
                }
            }else if(remoteActive()){
                // The adapter reads the exact already-persisted checkpoint,
                // or the frozen offer on retry; never rederive from UI state.
                stay=pwx::platform::returnNativeRemoteWalk(current,error);
            }else error="No wireless stroll to return.";
            std::string inspectError;
            const auto updated=pwx::platform::inspectNativeRemoteWalker(current,inspectError);
            if(updated==RemoteWalkerState::Error)return quitWithError(inspectError.c_str());
#if PWX_WITH_HGSS_DEMO
            if(updated==RemoteWalkerState::Active&&local.fallbackRegistration()&&
               !pwx::platform::retirePriorNativeLocal(current,local,error))
                return quitWithError(error.c_str());
#endif
            const bool changed=updated!=remote;
            remote=updated;
            // A successful registered return advances the interval even
            // when the enum stays Registered. Reload the actual profile.
            const bool refreshed=changed||returnRequest||(!receive&&remoteRegistered());
            if(refreshed&&!reloadWalker())return quitWithError(error.c_str());
            if(!refreshed&&(receiveRequest||returnRequest))game->press(pwx::Button::Confirm);
            setReceiveAvailable();
            if(!stay)break;
            beginWalkerMenu();
            if(!error.empty())menuNotice=error;
            else if(remoteFrozen())menuNotice="Return pending. Use Transfer Recovery to retry.";
            previous=osGetTime();lastSample=previous;continue;
        }
#endif
        if(action==HomeAction::Exit)break;
        if(action){
            menuNotice.clear();
            // Existing source pickers and wireless transfers use libctru's
            // console. Switch formats before entering and back on every exit.
            consoleInit(GFX_BOTTOM,nullptr);
        }
        if(action==HomeAction::Case){
            drawWalker();
            const auto result=chooseWalkerCase(screen,game->settings().contrast,game->awake(),casePath,skin);
            if(result==CaseMenuResult::Exit)break;
            beginWalkerMenu();
            if(result==CaseMenuResult::Failed)menuNotice="Could not save walker case.";
            previous=osGetTime();readSteps();lastSample=previous;continue;
        }
        if(action==HomeAction::ImportPack){
            const auto result=pwx::platform::runAssetImport(folder,assets);
            if(result==pwx::platform::ImportExit::ExitApp)break;
            if(result==pwx::platform::ImportExit::Applied){
                applyAssets();
                game->wakeAfterLocalConfiguration();
            }
            beginWalkerMenu();
            previous=osGetTime();readSteps();lastSample=previous;
            continue;
        }
#if PWX_WITH_WIFI_TEST && PWX_WITH_HGSS_DEMO
        if(action==HomeAction::ReceiveResults){
            if(!pwx::platform::runNativeReceiveWalkResults(current))break;
            beginWalkerMenu();previous=osGetTime();readSteps();lastSample=previous;continue;
        }
#endif
#if PWX_WITH_WIFI_TEST && !PWX_WITH_HGSS_DEMO
        if(action==HomeAction::Recovery){
            menuNotice="No interrupted wireless walk to resume.";
            beginWalkerMenu();continue;
        }
#endif
#if PWX_WITH_HGSS_DEMO
        const bool pendingRecovery=(action==HomeAction::Recovery||action==HomeAction::SendPokemon)&&local.busy()&&(!local.active()||local.returning());
        if(action==HomeAction::Recovery&&!pendingRecovery){
#if PWX_WITH_WIFI_TEST
            if(!pwx::platform::runNativeRemoteRecovery(current))break;
#else
            menuNotice="No interrupted local transfers to resume.";
#endif
            beginWalkerMenu();previous=osGetTime();readSteps();lastSample=previous;continue;
        }
        const bool selectingNewWalk=action==HomeAction::SendPokemon&&!pendingRecovery;
        const bool cleanReplacement=game->registeredEmpty()&&!frozenTransfer()&&!game->walkingPokemon()&&
            !game->walkState().totalSteps&&!game->walkState().watts&&!game->inventory().count()&&
            !game->captures().count()&&!game->peers().giftCount();
        const bool unlinked=!local.busy()&&startup->unregistered()
#if PWX_WITH_WIFI_TEST
            &&remote==RemoteWalkerState::Idle
#endif
            ;
        const bool localReplacement=!frozenTransfer()&&game->registeredEmpty()&&!game->walkingPokemon()&&
            (local.replaceableRegistration()
#if PWX_WITH_WIFI_TEST
              ||remote==RemoteWalkerState::Registered
#endif
            );
        const bool localAvailable=unlinked||cleanReplacement||localReplacement;
#if PWX_WITH_WIFI_TEST
        const bool wirelessAvailable=unlinked||cleanReplacement;
#else
        const bool wirelessAvailable=false;
#endif
        if(selectingNewWalk&&!localAvailable&&!wirelessAvailable){
            menuNotice="Return the current Pokemon or finish a pending transfer in Transfer Recovery first.";
            beginWalkerMenu();previous=osGetTime();readSteps();lastSample=previous;continue;
        }
#if PWX_WITH_WIFI_TEST
        if(selectingNewWalk){
            const auto gate=pwx::platform::openNativeSend(current);
            if(gate==pwx::platform::NativeDepartureGate::Exit)break;
            if(gate!=pwx::platform::NativeDepartureGate::Choose){
                beginWalkerMenu();previous=osGetTime();readSteps();lastSample=previous;continue;
            }
        }
#endif
        if(action==HomeAction::SendPokemon||
           action==HomeAction::LocalReturn||pendingRecovery){
            bool changed=false;
            error.clear();
            pwx::platform::PickerMusic music(assets.musicPath(),audio.available()&&game->settings().volume!=0);
            if(action==HomeAction::LocalReturn||pendingRecovery){
                readSteps();
                if(!save())return quitWithError("Cannot checkpoint the current walk.");
                if(pendingRecovery){
                    const auto choice=pwx::platform::wireless_board::choose("Transfer recovery",
                        "A local transfer needs to resume.\nClose the game/emulator first.\nNo new transfer will be started.",
                        {"Resume transfer","Keep pending"},true,"Game saves");
                    if(choice==-2)break;
                    if(choice==0){
                        const pwx::platform::TransferProgress progress("Resuming your transfer...", "Checking the transfer journal and save.");
                        music.update(true);
                        changed=local.resume(error);
#if PWX_WITH_WIFI_TEST
                        if(changed&&local.active()&&!local.registered()&&remote==RemoteWalkerState::Registered){
                            if(!pwx::platform::retireNativeRemoteForLocal(current,local,error))return quitWithError(error.c_str());
                            remote=pwx::platform::inspectNativeRemoteWalker(current,error);
                        }
#endif
                        music.update(false);
                    }
                }else{
                    const auto checkpoint=game->checkpoint();
                    if(!checkpoint){
                        menuNotice="Finish the current activity before returning.";
                        beginWalkerMenu();continue;
                    }
                    pwx::host::HgssRewards details;
                    details.encounterSeed=startup->profile.seed;
                    const auto now=std::time(nullptr);
                    if(const auto* date=std::localtime(&now)){
                        details.year=1900+date->tm_year;details.month=1+date->tm_mon;details.day=date->tm_mday;
                    }
                    if(!pwx::platform::runSaveSourcePicker([&](const std::string& path,
                        const std::vector<std::uint8_t>& bytes,std::string& notice){
                        auto summary=[&]{
                            const pwx::platform::TransferProgress progress("Preparing your stroll journal...", "Checking the selected game save.");
                            music.update(true);
                            return local.previewReturn(bytes,*checkpoint,details,notice);
                        }();
                        if(!summary){music.update(false);return false;}
                        const auto choice=pwx::platform::reviewLocalReturn(
                            *summary,*checkpoint,[&]{music.update(true);});
                        // Cancellation is a completed navigation action, not a
                        // failed save selection. Return to the walker unchanged.
                        if(choice!=0){music.update(false);notice.clear();return true;}
                        const pwx::platform::TransferProgress progress("Returning your Pokemon...", "Backing up and verifying the game save.");
                        changed=local.finish(path,bytes,*checkpoint,details,notice);
                        music.update(false);
                        if(!changed&&local.returning()){error=notice;return true;}
                        return changed;
                    }))break;
                }
                if(changed&&!reloadWalker())return quitWithError(error.c_str());
                if(!changed&&game->returnDestination()==pwx::ReturnDestination::LocalSave)game->press(pwx::Button::Confirm);
                beginWalkerMenu();
                if(changed&&local.registered())menuNotice="Returned to game. Your empty walker is ready.";
                else if(!error.empty())menuNotice=error;
                previous=osGetTime();readSteps();lastSample=previous;continue;
            }
            const auto boxArt=[&](const pwx::Encounter& mon,pwx::platform::BoxPreviewPixels& pixels){
                using namespace pwx::platform;
                if(readNativeBoxIcon(assets.current().boxes,mon,pixels))return true;
                // Older packs remain usable: center the monochrome walker
                // fallback in a 32x32 transparent box icon.
                NativeWalkArt art;art.load(assets.current().sprites,{},0,mon,{});
                const auto selected=art.selected();
                const auto small=selected.companion.small[0],large=selected.companion.large[0];
                if(!small.valid()&&!large.valid())return false;
                constexpr std::array<BoxPixel,4> palette{{boxPixel(238,240,217),boxPixel(182,188,158),
                    boxPixel(119,125,99),boxPixel(39,48,39)}};
                pixels.fill(0);
                for(int y=0;y<pwx::kSmallHeight;++y)for(int x=0;x<pwx::kSmallWidth;++x){
                    const auto shade=static_cast<unsigned>(small.valid()?small.pixels[y*pwx::kSmallWidth+x]:
                        large.pixels[(2*y)*pwx::kPokemonWidth+2*x]);
                    if(shade<palette.size())pixels[(y+4)*kBoxIconSize+x]=palette[shade];
                }
                return true;
            };
            {
                NativePickerChime chime(audio.available(),game->settings().volume);
                pwx::platform::SaveSelection selection;
                selection=[&](const std::string& path,
                    const std::vector<std::uint8_t>& bytes,unsigned box,unsigned slot,unsigned route,std::string& notice){
                    pwx::LocalWalkRules enhancements;
                    auto method=pwx::platform::DepartureMethod::Back;
                    do{
                        if(!pwx::platform::chooseWalkEnhancements(enhancements,
                            [&](bool playing){music.update(playing);}))return false;
                        method=pwx::platform::chooseDepartureMethod(localAvailable,wirelessAvailable,
                            [&](bool playing){music.update(playing);});
                    }while(method==pwx::platform::DepartureMethod::Back);
                    if(method==pwx::platform::DepartureMethod::Exit)return false;
                    {
                        const pwx::platform::TransferProgress progress("Preparing your selection...", "Saving the current walker state.");
                        readSteps();
                        if(!save()){notice="Cannot checkpoint the walker.";return false;}
                    }
#if PWX_WITH_WIFI_TEST
                    if(method!=pwx::platform::DepartureMethod::Local)
                        return pwx::platform::sendNativeWalk(current,assets.current(),path,bytes,box,slot,route,notice,enhancements,
                            method==pwx::platform::DepartureMethod::Wifi?pwx::platform::NativeConnection::Wifi:
                                pwx::platform::NativeConnection::LocalWireless);
#endif
                    const pwx::platform::NativeRemoteOrigin* origin=nullptr;
#if PWX_WITH_WIFI_TEST
                    pwx::platform::NativeLocalTargetReview remoteReview;
                    if(remote==RemoteWalkerState::Registered){
                        auto plan=pwx::host::stageHgssDeparture(bytes.data(),bytes.size(),{box,slot},route,notice);
                        auto tag=plan?pwx::host::makeHgssSaveTag(plan->binding):std::nullopt;
                        if(!tag)return false;
                        remoteReview=pwx::platform::reviewNativeLocalTarget(current,*tag);
                        using Decision=pwx::host::HgssReplacement;
                        if(remoteReview.decision==Decision::Blocked){notice=remoteReview.message;return false;}
                        if(remoteReview.decision==Decision::Discard||remoteReview.decision==Decision::Carry){
                            bool discard=remoteReview.decision==Decision::Discard;
                            const auto chosen=pwx::platform::wireless_board::choose(
                                discard?"Switch game saves?":"Keep your walk rewards",remoteReview.message,
                                discard?std::vector<std::string>{"Keep rewards","Discard rewards and switch saves"}:
                                    std::vector<std::string>{"Go back","Continue"},false,"Game saves");
                            if(chosen!=1){notice.clear();return false;}
                        }
                        if(!pwx::platform::suspendNativeRemoteRegistration(current,notice,true))return false;
                        origin=&remoteReview.origin;
                    }
#endif
                    using pwx::platform::LocalReplacement;
                    const auto replacement=local.reviewReplacement(bytes,{box,slot},route,notice);
                    if(replacement==LocalReplacement::Blocked)return false;
                    const bool discard=replacement==LocalReplacement::Discard;
                    if(discard){
                        const auto choice=pwx::platform::wireless_board::choose("Switch game saves?",
                            "These rewards belong to the previous save.\n"+local.pendingRewardSummary()+
                            "\nYou can return them to that save instead.",
                            {"Keep rewards","Discard rewards and switch saves"},false,"Game saves");
                        if(choice!=1){notice.clear();return false;}
                    }else if(replacement==LocalReplacement::Carry){
                        const auto choice=pwx::platform::wireless_board::choose("Keep your walk rewards",
                            "Your unclaimed rewards will come back with this stroll.\n"+local.pendingRewardSummary(),
                            {"Continue","Go back"},true,"Game saves");
                        if(choice!=0){notice.clear();return false;}
                    }
                    const pwx::platform::TransferProgress progress("Preparing your stroll...", "Creating and verifying a save backup.\nSaving your Pokemon to the walker.");
                    pwx::platform::NativeWalkArt art;
                    changed=local.depart(path,bytes,{box,slot},route,pwx::platform::localSeconds(),
                        svcGetSystemTick(),startup->profile,[&](const pwx::Encounter& mon,
                        const pwx::SessionEncounters& encounters,unsigned background,
                        pwx::SelectedSessionArt& out,pwx::SpriteView& routeArt){
                            art.load(assets.current().sprites,assets.current().routes,background,mon,encounters);
                            out=art.selected();if(art.route().valid())routeArt=art.route();
                        },notice,enhancements,discard,origin);
#if PWX_WITH_WIFI_TEST
                    if(changed&&remote==RemoteWalkerState::Registered){
                        if(!pwx::platform::retireNativeRemoteForLocal(current,local,notice)){
                            error=notice;return true;
                        }
                        remote=pwx::platform::inspectNativeRemoteWalker(current,notice);
                    }
#endif
                    if(!changed&&local.busy()){error=notice;return true;}
                    return changed;
                };
                if (!pwx::platform::runSaveManager(boxArt,[&](bool playing){music.update(playing);},selection,[&]{chime.select();})) break;
            }
#if PWX_WITH_WIFI_TEST
            if(changed&&remoteRegistered())return quitWithError("Could not retire prior registration. Restart to recover.");
#endif
            if(changed&&!reloadWalker())return quitWithError(error.c_str());
            beginWalkerMenu();
            if(changed)menuNotice="Local stroll started.";
            else if(!error.empty())menuNotice=error;
            previous=osGetTime();
            readSteps();
            lastSample=previous;
            continue;
        }
#endif
        const auto wattsBefore=game->walkState().watts;
        bool input=false;
        const bool menuConsumesInput=noticeWasOpen||frozenTransfer();
        if(!menuConsumesInput)
            while (const auto button = controller.poll()) { game->press(*button); input=true; }
        const auto now = osGetTime();
        const auto delta = now >= previous ? std::min<u64>(now - previous, 1000) : 0;
        previous = now;
        if(now<lastSample || now-lastSample>=1000) {
            readSteps(); lastSample=now;
            if(steps.needsAttention()&&!stepWarning&&menuNotice.empty()){
                menuNotice="Step counter unavailable. OpenWalker will retry.";
                stepWarning=true;
            }
            if(!steps.needsAttention())stepWarning=false;
        }
        if(!frozenTransfer())game->tick(static_cast<std::uint32_t>(delta),!menuConsumesInput&&controller.confirmHeld());
        // Save on input/settled balance changes and periodically. Any gap in
        // device sampling is credited next time from the persisted baseline.
        if(input || (wattsBefore!=game->walkState().watts && game->screen()==pwx::Screen::Battle) ||
           now<lastSaved || now-lastSaved>=30000) {
            if(!save()) { ok=false; break; }
            lastSaved=now;
        }
        drawWalker();
        present(screen,game->settings().contrast,game->awake(),skin);
        presentWalkerMenu(menu,menuNotice);
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    readSteps();
    if(ok) ok=save();
    if(!ok) return quitWithError("Unable to save walker profile.");
    gfxExit();
    return 0;
}

