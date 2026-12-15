#include <3ds.h>
#include "pwx/walker.hpp"
#ifndef PWX_WITH_HGSS_DEMO
#define PWX_WITH_HGSS_DEMO 1
#endif
#if PWX_WITH_HGSS_DEMO
#include "pwx/hgss/routes.hpp"
#include "save_manager.hpp"
#endif
#include "asset_import.hpp"
#include "asset_music.hpp"
#include "asset_art.hpp"
#include "../common/system_clock.hpp"
#include "../common/local_profile.hpp"
#include "native_startup.hpp"
#include "pwx/sound_theme.hpp"
#include "pwx/step_source.hpp"
#if PWX_WITH_WIFI_TEST
#include "wifi_pilot.hpp"
#endif
#include <sys/stat.h>
#include <cerrno>
#include <algorithm>
#include <array>
#include <cstdio>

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
        if(!reported_) { std::printf("\nStep counter read failed; will retry.\n"); reported_=true; }
        return std::nullopt;
    }
    pwx::BatteryStatus battery() const noexcept {
        u8 level=0;
        if(!active_ || R_FAILED(PTMU_GetBatteryLevel(&level)) || level>5)
            return pwx::BatteryStatus::Unknown;
        return level<=1?pwx::BatteryStatus::Low:pwx::BatteryStatus::Normal;
    }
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
class PickerMusic {
public:
    PickerMusic(std::string path,bool enabled):path_(std::move(path)),enabled_(enabled){}
    ~PickerMusic(){stop();}
    void update(bool playing){
        if(!enabled_)return;
        if(!playing){if(attempted_)stop();attempted_=false;return;}
        if(!attempted_){attempted_=true;start();}
        if(!file_)return;
        for(unsigned j=0;j<buffers_.size();++j){
            const auto i=next_;
            auto& b=buffers_[i];
            if(b.status!=NDSP_WBUF_FREE&&b.status!=NDSP_WBUF_DONE)break;
            auto* out=pcm_+i*kFrames*2;
            unsigned filled=0;
            while(filled<kFrames){
                if(frame_==info_.end){
                    frame_=info_.begin;
                    if(std::fseek(file_,info_.offset+frame_*info_.channels*2,SEEK_SET)){stop();return;}
                }
                const auto frames=std::min<unsigned>(kFrames-filled,info_.end-frame_);
                if(std::fread(out+filled*info_.channels,info_.channels*2,frames,file_)!=frames){stop();return;}
                frame_+=frames;filled+=frames;
            }
            b={};b.data_vaddr=out;b.nsamples=filled;
            DSP_FlushDataCache(out,filled*info_.channels*2);
            ndspChnWaveBufAdd(1,&b);
            next_=(next_+1)%buffers_.size();
        }
    }
private:
    static constexpr unsigned kFrames=4096;
    std::string path_;
    bool enabled_=false,attempted_=false;
    std::FILE* file_=nullptr;
    std::int16_t* pcm_=nullptr;
    pwx::platform::WaveInfo info_;
    std::uint32_t frame_=0;
    unsigned next_=0;
    std::array<ndspWaveBuf,3> buffers_{};
    void stop(){
        if(pcm_)ndspChnWaveBufClear(1);
        if(pcm_){linearFree(pcm_);pcm_=nullptr;}
        if(file_){std::fclose(file_);file_=nullptr;}
    }
    void start(){
        for(const auto& path:{path_,path_+".previous"}){
            file_=std::fopen(path.c_str(),"rb");
            if(file_&&pwx::platform::inspectPickerWave(file_,info_))break;
            if(file_)std::fclose(file_);
            file_=nullptr;
        }
        if(!file_)return;
        pcm_=static_cast<std::int16_t*>(linearAlloc(kFrames*2*buffers_.size()*sizeof(std::int16_t)));
        if(!pcm_||std::fseek(file_,info_.offset,SEEK_SET)){stop();return;}
        buffers_={};next_=0;frame_=0;
        ndspChnReset(1);
        ndspChnSetFormat(1,info_.channels==2?NDSP_FORMAT_STEREO_PCM16:NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(1,static_cast<float>(info_.rate));
        float mix[12]={0.55f,0.55f};ndspChnSetMix(1,mix);
    }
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
        if (keys & KEY_DLEFT) events_[count_++] = pwx::Button::Left;
        else if (keys & KEY_DRIGHT) events_[count_++] = pwx::Button::Right;
        else if (analog) events_[count_++] = *analog;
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

void showWalkerControls() {
    consoleClear();
    std::printf("OpenWalker\n\nD-pad/Circle Pad: Left/Right\nA: Confirm\nSTART: Exit\n");
#if PWX_WITH_WIFI_TEST
    std::printf("X: Wi-Fi connection test\n");
#endif
#if PWX_WITH_HGSS_DEMO
    std::printf("Y: Manage Game Saves (read-only)\n");
#endif
    std::printf("SELECT: Import asset pack (ZIP)\n");
    std::printf("\nNo Pokemon game saves modified.\n");
}

void present(const pwx::Framebuffer& screen,std::uint8_t contrast,bool awake) {
    // libctru's RGB8 framebuffer is column-major, bottom-to-top, BGR bytes.
    // The 3DS top screen is 400x240 in landscape; gfxGetFramebuffer reports
    // the rotated memory dimensions (240x400).
    u16 rotatedWidth = 0, rotatedHeight = 0;
    u8* pixels = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &rotatedWidth, &rotatedHeight);
    if (!pixels) return;
    const int width = rotatedHeight, height = rotatedWidth;
    const int scale = std::min(width / pwx::kScreenWidth, height / pwx::kScreenHeight);
    if (scale < 1) return;
    const int x0 = (width - pwx::kScreenWidth * scale) / 2;
    const int y0 = (height - pwx::kScreenHeight * scale) / 2;
    for (int x = 0; x < width; ++x) {
        for (int y = 0; y < height; ++y) {
            pwx::RGB color{36, 44, 38};
            if (x >= x0 && x < x0 + pwx::kScreenWidth * scale &&
                y >= y0 && y < y0 + pwx::kScreenHeight * scale) {
                color = pwx::lcdColor(screen.at((x - x0) / scale, (y - y0) / scale),contrast,awake);
            }
            const auto offset = static_cast<std::size_t>(x * height + (height - 1 - y)) * 3;
            pixels[offset] = color.b;
            pixels[offset+1] = color.g;
            pixels[offset+2] = color.r;
        }
    }
}
} // namespace

// The bounded peer roster/team and dual-slot profile serialization use
// value snapshots. Reserve enough stack for nested codec/save calls.
extern "C" { unsigned int __stacksize__=1024*1024; }

int main() {
    gfxInitDefault();
    gfxSet3D(false);
    consoleInit(GFX_BOTTOM, nullptr);
    showWalkerControls();
    const auto quitWithError=[](const char* message) {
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
    auto startup=pwx::platform::openNativeWalker(base,incoming,fresh,legacyDemo,error);
    if(!startup)return quitWithError(error.c_str());
    auto& profile=startup->profile;
    auto& store=*startup->store;
    pwx::WalkerGame game(startup->view());
    if(!game.restore(profile.walker))return quitWithError("Invalid walker profile; files preserved.");
    ThreeDSStepSource steps(profile.systemSteps);
    ThreeDSAudio audio;
    game.setAudioOutput(&audio);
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
        if(auto time=clock.now()) game.observeTime(*time);
        if(auto count=steps.pollSteps()) game.addSteps(*count);
        game.setBatteryStatus(steps.battery());
    };
    const auto save=[&] {
        const auto saved=game.checkpoint();
        if(!saved) return false;
        profile.walker=*saved; profile.systemSteps=steps.baseline();
        return store.save(profile);
    };
    readSteps(); // establish/restore the device counter before crediting any steps
    if(!save()) return quitWithError("Cannot save walker profile.");
    u64 previous=osGetTime(), lastSample=previous,lastSaved=previous;
    bool ok=true;
    while (aptMainLoop()) {
        controller.scan();
        if (controller.exitRequested()) break;
        if(hidKeysDown()&KEY_SELECT){
            const auto result=pwx::platform::runAssetImport(folder,assets);
            if(result==pwx::platform::ImportExit::ExitApp)break;
            showWalkerControls();
            if(result==pwx::platform::ImportExit::Applied){
                applyAssets();
                game.wakeAfterLocalConfiguration();
            }
            previous=osGetTime();readSteps();lastSample=previous;
            continue;
        }
#if PWX_WITH_WIFI_TEST
        if (hidKeysDown() & KEY_X) {
            if (!pwx::platform::runWifiPilot()) break;
            showWalkerControls();
            const auto resumed=osGetTime();
            // Resume the normal walker. The native pedometer still counts
            // steps while the diagnostic is open.
            previous=resumed;
            readSteps();
            lastSample=resumed;
            continue;
        }
#endif
#if PWX_WITH_HGSS_DEMO
        if (hidKeysDown() & KEY_Y) {
            const auto boxArt=[&](const pwx::Encounter& mon,pwx::platform::BoxPreviewPixels& pixels){
                pwx::platform::NativeWalkArt art;
                art.load(assets.current().sprites,{},0,mon,{});
                const auto selected=art.selected();
                const auto small=selected.companion.small[0];
                if(small.valid()){std::copy_n(small.pixels,pixels.size(),pixels.begin());return true;}
                const auto large=selected.companion.large[0];
                if(!large.valid())return false;
                for(int y=0;y<pwx::kSmallHeight;++y)for(int x=0;x<pwx::kSmallWidth;++x)
                    pixels[y*pwx::kSmallWidth+x]=large.pixels[(2*y)*pwx::kPokemonWidth+2*x];
                return true;
            };
            {
                PickerMusic music(assets.musicPath(),audio.available()&&game.settings().volume!=0);
                if (!pwx::platform::runSaveManager(boxArt,[&](bool playing){music.update(playing);})) break;
            }
            showWalkerControls();
            previous=osGetTime();
            readSteps();
            lastSample=previous;
            continue;
        }
#endif
        const auto wattsBefore=game.walkState().watts;
        bool input=false;
        while (const auto button = controller.poll()) { game.press(*button); input=true; }
        const auto now = osGetTime();
        const auto delta = now >= previous ? std::min<u64>(now - previous, 1000) : 0;
        previous = now;
        if(now<lastSample || now-lastSample>=1000) { readSteps(); lastSample=now; }
        game.tick(static_cast<std::uint32_t>(delta),controller.confirmHeld());
        // Save on input/settled balance changes and periodically. Any gap in
        // device sampling is credited next time from the persisted baseline.
        if(input || (wattsBefore!=game.walkState().watts && game.screen()==pwx::Screen::Battle) ||
           now<lastSaved || now-lastSaved>=30000) {
            if(!save()) { ok=false; break; }
            lastSaved=now;
        }
        game.draw(screen);
        if(startup->unregistered()&&game.awake()&&game.screen()==pwx::Screen::Home){
            screen.text((pwx::kScreenWidth-pwx::Framebuffer::textWidth("NOT LINKED"))/2,12,"NOT LINKED");
            screen.text((pwx::kScreenWidth-pwx::Framebuffer::textWidth("NO POKEMON"))/2,31,"NO POKEMON");
        }
        present(screen,game.settings().contrast,game.awake());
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
