#include <SDL.h>
#ifdef PWX_HAVE_DESKTOP_HOST
#include "host_ui.hpp"
#endif
#include "pwx/walker.hpp"
#ifndef PWX_WITH_HGSS_DEMO
#define PWX_WITH_HGSS_DEMO 1
#endif
#if PWX_WITH_HGSS_DEMO
#include "pwx/hgss/routes.hpp"
#endif
#include "../common/system_clock.hpp"
#include "../common/local_profile.hpp"
#include "pwx/sound_theme.hpp"
#include "pwx/step_source.hpp"
#include <array>
#include <cstdio>
#include <charconv>
#include <string_view>
#include <cstring>
#include <chrono>
#include <optional>
#include <filesystem>
#include <fstream>
#include <sstream>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#include <fcntl.h>
#endif

namespace {
class SimulatedSteps final : public pwx::StepSource {
public:
    void inject(std::uint32_t count) noexcept { pending_+=count; }
    std::optional<std::uint32_t> pollSteps() noexcept override {
        const auto n=pending_; pending_=0; return n;
    }
private:
    std::uint32_t pending_=0;
};
class SDLAudio final : public pwx::AudioOutput {
public:
    SDLAudio() {
        if(SDL_InitSubSystem(SDL_INIT_AUDIO)!=0) return;
        SDL_AudioSpec wanted{},obtained{};
        wanted.freq=pwx::kSoundRate; wanted.format=AUDIO_S16SYS;
        wanted.channels=1; wanted.samples=512;
        device_=SDL_OpenAudioDevice(nullptr,0,&wanted,&obtained,0);
        if(device_) SDL_PauseAudioDevice(device_,0);
    }
    ~SDLAudio() override { if(device_) SDL_CloseAudioDevice(device_); }
    void setTheme(const pwx::SoundTheme* theme) noexcept {theme_=theme;}
    void play(pwx::SoundCue cue,std::uint8_t volume) noexcept override {
        if(!device_) return;
        SDL_ClearQueuedAudio(device_);
        if(!volume) return;
        const auto n=pwx::renderSound(samples_.data(),samples_.size(),cue,volume,theme_);
        if(n)SDL_QueueAudio(device_,samples_.data(),static_cast<Uint32>(n*sizeof(std::int16_t)));
    }
private:
    SDL_AudioDeviceID device_=0;
    const pwx::SoundTheme* theme_=nullptr;
    std::vector<std::int16_t> samples_=std::vector<std::int16_t>(pwx::kSoundMaxSamples);
};
class SDLController final : public pwx::Controller {
public:
    explicit SDLController(SimulatedSteps& steps,bool manage=false):steps_(steps),manage_(manage) {
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            if (SDL_IsGameController(i)) {
                gamepad_ = SDL_GameControllerOpen(i);
                if (gamepad_) break;
            }
        }
    }
    ~SDLController() override { if (gamepad_) SDL_GameControllerClose(gamepad_); }

    std::optional<pwx::Button> poll() override {
        SDL_Event event{};
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_QUIT:
                quit_ = true;
                break;
            case SDL_KEYDOWN:
                if (event.key.repeat) break;
                switch (event.key.keysym.sym) {
                case SDLK_F1: if(manage_){managerRequested_=true;return {};}break;
                case SDLK_ESCAPE: quit_ = true; break;
                case SDLK_LEFT: return pwx::Button::Left;
                case SDLK_RIGHT: return pwx::Button::Right;
                case SDLK_RETURN: case SDLK_a: case SDLK_SPACE:
                    confirmKeys_|=confirmMask(event.key.keysym.sym); return pwx::Button::Confirm;
                case SDLK_s: steps_.inject(20); break; // Desktop demo step source, not a walker button.
                default: break;
                }
                break;
            case SDL_KEYUP:
                confirmKeys_&=~confirmMask(event.key.keysym.sym); break;
            case SDL_WINDOWEVENT:
                if(event.window.event==SDL_WINDOWEVENT_FOCUS_LOST) { confirmKeys_=0; mouseConfirm_=false; }
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (!gamepad_) gamepad_ = SDL_GameControllerOpen(event.cdevice.which);
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (gamepad_ && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gamepad_)) == event.cdevice.which) {
                    SDL_GameControllerClose(gamepad_);
                    gamepad_ = nullptr;
                    axis_ = {}; padConfirm_=false;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (event.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_START: if(manage_){managerRequested_=true;return {};}break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return pwx::Button::Left;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return pwx::Button::Right;
                case SDL_CONTROLLER_BUTTON_A: padConfirm_=true; return pwx::Button::Confirm;
                default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONUP:
                if(event.cbutton.button==SDL_CONTROLLER_BUTTON_A) padConfirm_=false;
                break;
            case SDL_CONTROLLERAXISMOTION:
                if (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) {
                    if (auto button = axis_.update(event.caxis.value, 16000, 8000)) return button;
                }
                break;
            case SDL_MOUSEBUTTONDOWN: {
                if (event.button.button == SDL_BUTTON_LEFT && renderer_) {
                    float x{}, y{};
                    SDL_RenderWindowToLogical(renderer_, event.button.x, event.button.y, &x, &y);
                    if(manage_&&y>=90&&y<102&&x>=18&&x<86){managerRequested_=true;return {};}
                    if (y >= 73 && y < 87) {
                        if (x >= 15 && x < 35) return pwx::Button::Left;
                        if (x >= 42 && x < 62) { mouseConfirm_=true; return pwx::Button::Confirm; }
                        if (x >= 69 && x < 89) return pwx::Button::Right;
                    }
                }
                break;
            }
            case SDL_MOUSEBUTTONUP:
                if(event.button.button==SDL_BUTTON_LEFT) mouseConfirm_=false;
                break;
            default: break;
            }
        }
        return std::nullopt;
    }
    void setRenderer(SDL_Renderer* renderer) { renderer_ = renderer; }
    bool quit() const { return quit_; }
    bool managerRequested(){
        const auto requested=managerRequested_;managerRequested_=false;
        if(requested){confirmKeys_=0;mouseConfirm_=false;padConfirm_=false;}
        return requested;
    }
    bool confirmHeld() const noexcept override { return confirmKeys_ || mouseConfirm_ || padConfirm_; }

private:
    SDL_GameController* gamepad_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    pwx::HorizontalAxis axis_;
    bool quit_ = false;
    SimulatedSteps& steps_;
    bool manage_=false,managerRequested_=false;
    unsigned confirmKeys_=0;
    bool mouseConfirm_=false,padConfirm_=false;
    static unsigned confirmMask(SDL_Keycode key) noexcept {
        return key==SDLK_RETURN?1u:key==SDLK_a?2u:key==SDLK_SPACE?4u:0u;
    }
};

void drawButton(SDL_Renderer* r, int x, int kind) {
    const SDL_Rect shadow{x, 75, 20, 14};
    const SDL_Rect face{x, 73, 20, 13};
    SDL_SetRenderDrawColor(r, 55, 60, 57, 255); SDL_RenderFillRect(r, &shadow);
    SDL_SetRenderDrawColor(r, 224, 226, 216, 255); SDL_RenderFillRect(r, &face);
    SDL_SetRenderDrawColor(r, 53, 65, 53, 255);
    if (kind == 0) {
        SDL_RenderDrawLine(r, x + 12, 76, x + 8, 79);
        SDL_RenderDrawLine(r, x + 8, 79, x + 12, 82);
    } else if (kind == 2) {
        SDL_RenderDrawLine(r, x + 8, 76, x + 12, 79);
        SDL_RenderDrawLine(r, x + 12, 79, x + 8, 82);
    } else {
        const SDL_Rect mark{x + 8, 77, 5, 5};
        SDL_RenderDrawRect(r, &mark);
    }
}

bool render(SDL_Renderer* r, SDL_Texture* texture, const pwx::Framebuffer& fb, std::uint8_t contrast=4, bool awake=true,bool manage=false) {
    std::array<std::uint32_t, pwx::kScreenWidth*pwx::kScreenHeight> pixels{};
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const auto color = pwx::lcdColor(fb.pixels()[i],contrast,awake);
        pixels[i] = 0xff000000u | (static_cast<std::uint32_t>(color.r) << 16) |
            (static_cast<std::uint32_t>(color.g) << 8) | color.b;
    }
    if (SDL_UpdateTexture(texture, nullptr, pixels.data(), pwx::kScreenWidth * sizeof(std::uint32_t)) != 0) return false;
    SDL_SetRenderDrawColor(r, 142, 149, 141, 255);
    SDL_RenderClear(r);
    const SDL_Rect border{2,2,100,68};
    SDL_SetRenderDrawColor(r, 36, 44, 38, 255);
    SDL_RenderFillRect(r, &border);
    const SDL_Rect screen{4,4,pwx::kScreenWidth,pwx::kScreenHeight};
    if (SDL_RenderCopy(r, texture, nullptr, &screen) != 0) return false;
    for (int i = 0; i < 3; ++i) drawButton(r, 15 + 27*i, i);
    if(manage){
        SDL_SetRenderDrawColor(r,51,64,102,255);
        const SDL_Rect action{18,90,68,12};SDL_RenderFillRect(r,&action);
        pwx::Framebuffer label;label.text(0,0,"GAME SAVES");
        SDL_SetRenderDrawColor(r,255,255,238,255);
        for(int y=0;y<5;++y)for(int x=0;x<39;++x)
            if(label.at(x,y)==pwx::Shade::Ink)SDL_RenderDrawPoint(r,x+33,y+94);
    }
    return true;
}

bool saveSnapshot(SDL_Renderer* renderer, const char* path) {
    int w{}, h{};
    if (SDL_GetRendererOutputSize(renderer, &w, &h) != 0) return false;
    auto* image = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!image) return false;
    const bool ok = SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, image->pixels, image->pitch) == 0 &&
                    SDL_SaveBMP(image, path) == 0;
    SDL_FreeSurface(image);
    return ok;
}

bool pushKey(SDL_Keycode key, bool down=true) {
    SDL_Event event{};
    event.type = down?SDL_KEYDOWN:SDL_KEYUP;
    event.key.keysym.sym = key;
    return SDL_PushEvent(&event) == 1;
}

// Local desktop profile lock: only one runner or exporter can access the
// checkpoint. An interrupted run leaves a directory the owner must remove
// only after verifying the old process has stopped.
class DesktopProfileLock {
public:
    explicit DesktopProfileLock(const char* base) {
        if(!base) {ready_=true;return;}
        path_=std::string(base)+".desktop-lock";
        std::error_code ec;
        ready_=std::filesystem::create_directory(path_,ec) && !ec;
    }
    ~DesktopProfileLock() {
        if(ready_ && !path_.empty()) { std::error_code ec;std::filesystem::remove(path_,ec); }
    }
    bool ready() const {return ready_;}
private:
    std::string path_;
    bool ready_=false;
};
std::string sealedResult(const char* base) {return std::string(base)+".return.json";}
bool closedWalk(const char* base) {
    return pwx::platform::profileFilePresent(sealedResult(base)) ||
           pwx::platform::profileFilePresent(std::string(base)+".ack.json");
}
bool readExact(const std::string& path,std::string_view expected) {
    std::ifstream in(path,std::ios::binary);
    if(!in) return false;
    std::string bytes(expected.size(),'\0');
    in.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    return in.gcount()==static_cast<std::streamsize>(expected.size()) &&
        in.peek()==std::char_traits<char>::eof() && bytes==expected;
}
bool sealResult(const std::string& path,const std::string& data) {
    // An existing identical seal is a retry, never a replacement. The
    // temp file is under a newly acquired exclusive profile lock.
    if(pwx::platform::profileFilePresent(path)) return readExact(path,data);
    const auto temp=path+".tmp";
    if(pwx::platform::profileFilePresent(temp)) return false;
    auto* file=std::fopen(temp.c_str(),"wb");
    if(!file) return false;
    bool ok=std::fwrite(data.data(),1,data.size(),file)==data.size() && std::fflush(file)==0;
#if defined(_WIN32)
    if(ok) ok=_commit(_fileno(file))==0;
#else
    if(ok) ok=fsync(fileno(file))==0;
#endif
    if(std::fclose(file)!=0) ok=false;
    std::error_code ec;
    if(ok) {std::filesystem::create_hard_link(temp,path,ec);ok=!ec;}
    std::filesystem::remove(temp,ec);
#if !defined(_WIN32)
    if(ok) {
        auto parent=std::filesystem::path(path).parent_path();
        const int fd=open(parent.empty()?".":parent.c_str(),O_RDONLY);
        if(fd<0) ok=false;
        else {ok=fsync(fd)==0;close(fd);}
    }
#endif
    return ok && readExact(path,data);
}
int sessionOperation(const char* base,const char* incoming,bool exporting) {
    DesktopProfileLock lock(base);
    if(!lock.ready()) {std::fprintf(stderr,"Profile is busy or locked.\n");return 1;}
    pwx::platform::LocalProfile profile;
    pwx::platform::ProfileStore store(base);
    const auto loaded=store.load(profile);
    if(loaded==pwx::platform::LoadProfile::Invalid ||
       (exporting && (loaded!=pwx::platform::LoadProfile::Loaded || !profile.sessionFingerprint))) {
        std::fprintf(stderr,"Missing or damaged active checkpoint.\n");return 1;
    }
    if((!exporting && closedWalk(base)) || (exporting &&
        pwx::platform::profileFilePresent(std::string(base)+".ack.json") &&
        !pwx::platform::profileFilePresent(sealedResult(base)))) {
        std::fprintf(stderr,"Walk already sealed for return.\n");return 1;
    }
    std::string error;
    // Validate incoming before retaining a document for a new profile.
    auto session=pwx::platform::prepareSession(profile,loaded==pwx::platform::LoadProfile::Loaded,
        base,incoming,false,"",error);
    if(!session || !session->transfer()) {
        std::fprintf(stderr,"Expected activated transfer session: %s\n",error.c_str());return 1;
    }
    if(exporting) {
        auto result=pwx::makeWalkReturnResult(*session,profile.walker,profile.sessionFingerprint,error);
        if(!result || !sealResult(sealedResult(base),*result+"\n")) {
            std::fprintf(stderr,"Unable to seal settled result: %s\n",error.c_str());return 1;
        }
        std::printf("Return result sealed. Keep the profile until the host confirms receipt.\n");
        return 0;
    }
    if(loaded==pwx::platform::LoadProfile::Loaded) return 0;
    auto game=std::make_unique<pwx::WalkerGame>(session->view());
    game->seedRandom(static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto checkpoint=game->checkpoint();
    if(!checkpoint) return 1;
    profile.walker=*checkpoint;
    return store.save(profile)?0:1;
}

int run(SDL_Window* window,SDL_Renderer* renderer, SDL_Texture* texture, bool smoke, const char* snapshot, bool dowsingSnapshot, std::uint8_t courseId, std::uint32_t steps, const char* profilePath, bool demoOverride, const char* incomingSession, const char* themePath, const char* soundPath,const std::string& managerRoot,bool idleSmoke=false) {
    SimulatedSteps stepSource;
    SDLController controller(stepSource,!managerRoot.empty());
#ifndef PWX_HAVE_DESKTOP_HOST
    (void)window;
#endif
    SDLAudio audio;
    controller.setRenderer(renderer);
    pwx::platform::LocalProfile profile;
    profile.courseId=courseId;
    profile.seed=pwx::platform::localSeconds();
    // Demo counters are applied only after session validation.
    profile.walker.rng=static_cast<std::uint32_t>(SDL_GetPerformanceCounter());
    std::optional<pwx::platform::ProfileStore> store;
    bool loadedProfile=false;
    if(profilePath) {
        store.emplace(profilePath);
        const auto loaded=store->load(profile);
        loadedProfile=loaded==pwx::platform::LoadProfile::Loaded;
        if(loaded==pwx::platform::LoadProfile::Invalid ||
           (loaded==pwx::platform::LoadProfile::Loaded && demoOverride)) {
            const char* error=loaded==pwx::platform::LoadProfile::Invalid?
                "Walker profile is unreadable or damaged. Original files were left untouched.":
                "An existing walker profile cannot be restarted with --course or --steps. Use a new profile path.";
            std::fprintf(stderr,"%s\n",error);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"OpenWalker profile",error,nullptr);
            return 1;
        }
    }
    // Newly installed desktop hosts start unlinked. Explicit simulator
    // flags (and existing real/demo checkpoints) keep their old behavior.
    const bool idle=!managerRoot.empty()&&!demoOverride&&!incomingSession&&!profile.sessionFingerprint&&
        (!loadedProfile||!profile.walker.walkingPokemon)&&
        !(profilePath&&pwx::platform::profileFilePresent(std::string(profilePath)+".session.json"));
    std::string demo;
#if PWX_WITH_HGSS_DEMO
    if(!idle&&!profile.sessionFingerprint) {
        const auto* activeCourse=pwx::hgss::course(profile.courseId);
        if(!activeCourse) return 1;
        demo=pwx::makeDemoSessionJson("hgss",std::to_string(activeCourse->id),activeCourse->route(),
            pwx::hgss::selectEncounters(*activeCourse,profile.seed,profile.type1,profile.type2),
            pwx::placeholderBackground(activeCourse->backgroundId));
    }
#endif
    std::string error;
    std::unique_ptr<pwx::WalkSession> session;
    pwx::SessionView view{};
    if(idle){
        view.trainerName="NOT LINKED";view.route.name="NO ROUTE";view.speciesNamespace="unregistered";
        view.walkingPokemon=false;view.friendship=0;profile.walker.walkingPokemon=false;
    }else{
        session=pwx::platform::prepareSession(profile,loadedProfile,profilePath,incomingSession,false,demo,error);
        if(!session) {
            std::fprintf(stderr,"Session error: %s\n",error.c_str());
            if(!smoke && !snapshot) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"OpenWalker session",error.c_str(),nullptr);
            return 1;
        }
        if(session->transfer() && !profilePath) {
            std::fprintf(stderr,"Activated transfers require a dedicated --profile.\n");return 1;
        }
        if(!loadedProfile&&!session->transfer())profile.walker.walk.addSteps(steps);
        view=session->view();
    }
    pwx::WalkerGame game(view);
    if(!game.restore(profile.walker)) return 1;
    game.setAudioOutput(&audio);
    pwx::Framebuffer framebuffer;
    std::unique_ptr<pwx::UiTheme> theme;
    const auto path=themePath?std::string(themePath):profilePath?std::string(profilePath)+".theme.json":std::string{};
    if(!path.empty()){
        theme=pwx::platform::loadUiTheme(path,error);
        if(!error.empty())std::fprintf(stderr,"UI theme ignored; using default: %s\n",error.c_str());
        framebuffer.setUiTheme(theme.get());
    }
    std::unique_ptr<pwx::SoundTheme> soundTheme;
    const auto soundFile=soundPath?std::string(soundPath):profilePath?std::string(profilePath)+".sound.json":std::string{};
    if(!soundFile.empty()){
        soundTheme=pwx::platform::loadSoundTheme(soundFile,error);
        if(!error.empty())std::fprintf(stderr,"Sound theme ignored; using default: %s\n",error.c_str());
        audio.setTheme(soundTheme.get());
    }
    if (dowsingSnapshot) { game.press(pwx::Button::Right); game.press(pwx::Button::Right); game.press(pwx::Button::Confirm); }
    pwx::platform::SystemClock clock;
    if(auto time=clock.now()) game.observeTime(*time);
    const auto save=[&] {
        if(!store) return true;
        const auto checkpoint=game.checkpoint();
        if(!checkpoint) return false;
        profile.walker=*checkpoint;
        return store->save(profile);
    };
    if(!save()) { std::fprintf(stderr,"Unable to save walker profile.\n"); return 1; }
    auto lastSaved=SDL_GetTicks();

    // SDL also supports battery-equipped handheld PCs. Unknown or
    // desktop/no-battery machines do not show a warning.
    const auto sampleBattery=[&] {
        int percent=-1;
        const auto power=SDL_GetPowerInfo(nullptr,&percent);
        const auto status=power==SDL_POWERSTATE_ON_BATTERY && percent>=0
            ? (percent<=10?pwx::BatteryStatus::Low:pwx::BatteryStatus::Normal)
            : (power==SDL_POWERSTATE_CHARGING || power==SDL_POWERSTATE_CHARGED
                ?pwx::BatteryStatus::Normal:pwx::BatteryStatus::Unknown);
        game.setBatteryStatus(status);
    };
    if(!smoke && !snapshot) sampleBattery();
    auto previous = SDL_GetTicks();
    auto lastBattery=previous;
    bool tested = false;
    while (!controller.quit()) {
        if (smoke && !tested) {
            if (!pushKey(SDLK_RETURN) || !pushKey(SDLK_RIGHT) || !pushKey(SDLK_RETURN) || !pushKey(SDLK_s))
                return 1;
        }
        bool input=false;
        const auto wattsBefore=game.walkState().watts;
        while (const auto button = controller.poll()) { game.press(*button); input=true; }
#ifdef PWX_HAVE_DESKTOP_HOST
        if(controller.managerRequested()){
            if(!save())return 1;
            if(!pwx::desktop::showSaveManager(window,renderer,managerRoot))return 0;
            previous=SDL_GetTicks();
            continue;
        }
#endif
        if (auto time = clock.now()) game.observeTime(*time);
        const auto simulated=stepSource.pollSteps().value_or(0);
        const auto newSteps=idle?0u:simulated;
        game.addSteps(newSteps);
        const auto now = SDL_GetTicks();
        if(!smoke && !snapshot && now-lastBattery>=30000) {sampleBattery();lastBattery=now;}
        game.tick(now - previous,controller.confirmHeld());
        if(store && (input || newSteps || wattsBefore!=game.walkState().watts || now-lastSaved>=30000)) {
            if(!save()) { std::fprintf(stderr,"Unable to save walker profile.\n"); return 1; }
            lastSaved=now;
        }
        previous = now;
        game.draw(framebuffer);
        if (!render(renderer, texture, framebuffer,game.settings().contrast,game.awake(),!managerRoot.empty())) return 1;
        if (snapshot && !saveSnapshot(renderer, snapshot)) {
            std::fprintf(stderr, "Snapshot failed: %s\n", SDL_GetError());
            return 1;
        }
        SDL_RenderPresent(renderer);
        if (snapshot) return 0;
        if(idleSmoke)return idle&&!game.walkingPokemon()&&!game.walkState().totalSteps?0:1;
        if (smoke) {
            tested = true;
            bool ok = game.screen() == pwx::Screen::TrainerCard &&
                            game.walkState().steps == 387 && game.walkState().watts == 19;
            // Exercise Dowsing through actual queued SDL input, its timer,
            // rendered scene, and final inventory acknowledgement.
            game.seedRandom(1);
            ok = ok && pushKey(SDLK_RETURN) && pushKey(SDLK_RIGHT) && pushKey(SDLK_RIGHT) && pushKey(SDLK_RETURN);
            while (const auto button = controller.poll()) game.press(*button);
            ok = ok && game.screen() == pwx::Screen::Dowsing && game.walkState().watts == 16;
            ok = ok && pushKey(SDLK_LEFT) && pushKey(SDLK_RETURN);
            while (const auto button = controller.poll()) game.press(*button);
            game.tick(pwx::kDowsingRevealMs);
            game.draw(framebuffer);
            ok = ok && game.dowsing().phase() == pwx::DowsingPhase::Found && render(renderer,texture,framebuffer);
            if (ok) SDL_RenderPresent(renderer);
            ok = ok && pushKey(SDLK_RETURN);
            while (const auto button = controller.poll()) game.press(*button);
            ok = ok && game.screen()==pwx::Screen::Home && game.inventory().count()==1;
            // A deterministic C-group encounter, one grass round, then three
            // successful catch checks. Use the same queued input as the UI.
            game.seedRandom(9);
            ok = ok && pushKey(SDLK_RIGHT) && pushKey(SDLK_RETURN);
            while (const auto button=controller.poll()) game.press(*button);
            game.tick(157);
            ok = ok && game.screen()==pwx::Screen::Radar && game.radar().visiblePatch()==1 && game.walkState().watts==6;
            game.draw(framebuffer);
            ok = ok && render(renderer,texture,framebuffer);
            ok = ok && pushKey(SDLK_RIGHT) && pushKey(SDLK_RETURN);
            while (const auto button=controller.poll()) game.press(*button);
            game.tick(500);
            ok = ok && game.screen()==pwx::Screen::Battle;
            game.draw(framebuffer);
            ok = ok && render(renderer,texture,framebuffer) && game.battleIntroActive();
            game.tick(pwx::kBattleIntroMs);
            game.draw(framebuffer);
            ok = ok && render(renderer,texture,framebuffer) && !game.battleIntroActive();
            ok = ok && pushKey(SDLK_RETURN) && pushKey(SDLK_RETURN);
            while (const auto button=controller.poll()) game.press(*button);
            game.tick(2250);
            game.draw(framebuffer);
            ok = ok && game.battle().phase()==pwx::BattlePhase::Caught && render(renderer,texture,framebuffer);
            ok = ok && pushKey(SDLK_RETURN);
            while (const auto button=controller.poll()) game.press(*button);
            ok = ok && game.screen()==pwx::Screen::Home && game.captures().count()==1 && game.inventory().count()==1;
            // Sleep/wake requires a release and a real held center level,
            // separate from the queued edge events used for navigation.
            ok=ok && pushKey(SDLK_RETURN,false);
            while(const auto b=controller.poll()) game.press(*b);
            game.tick(pwx::kInputDisplayMs,controller.confirmHeld());
            ok=ok && !game.awake() && pushKey(SDLK_RETURN);
            while(const auto b=controller.poll()) game.press(*b);
            game.tick(pwx::kWakeHoldMs-1,controller.confirmHeld());
            ok=ok && !game.awake();
            game.tick(1,controller.confirmHeld());
            ok=ok && game.awake() && game.screen()==pwx::Screen::Home;
            std::printf("Desktop input/render, Dowsing, Radar and hold-to-wake smoke: %s\n", ok ? "passed" : "failed");
            return ok ? 0 : 1;
        }
        SDL_Delay(16);
    }
    return save()?0:1;
}
} // namespace

int main(int argc, char** argv) {
    bool smoke=false, dowsingSnapshot=false, demoOverride=false;
    bool initialize=false, exporting=false, explicitSteps=false;
    const char* explicitProfile=nullptr;
    const char* incomingSession=nullptr;
    const char* themePath=nullptr;
    const char* soundPath=nullptr;
    bool explicitCourse=false;
    const char* snapshot=nullptr;
    std::uint8_t selected=0;
    std::uint32_t steps=367;
    const auto usage=[] {
        std::fprintf(stderr,"Usage: OpenWalker [--profile BASE] [--course 0-26 | --session FILE] [--steps 0-99999] [--theme FILE] [--sound-theme FILE] [--snapshot FILE | --snapshot-dowsing FILE]\n"
                            "       OpenWalker --initialize-session --profile BASE --session FILE\n"
                            "       OpenWalker --export-result --profile BASE\n"
                            "       OpenWalker --dump-theme | --list-courses\n"
#ifdef PWX_HAVE_DESKTOP_HOST
                            "       OpenWalker --save-manager\n"
#endif
                            );
        return 2;
    };
    if(argc==2 && std::string_view(argv[1])=="--dump-theme"){std::puts(pwx::defaultUiThemeJson().c_str());return 0;}
    if(argc==2 && std::string_view(argv[1])=="--list-courses") {
#if PWX_WITH_HGSS_DEMO
        for(const auto& course:pwx::hgss::courses()) {
            std::printf("%2u  %.*s\n",static_cast<unsigned>(course.id),
                static_cast<int>(course.name.size()),course.name.data());
        }
        return 0;
#else
        std::fprintf(stderr,"Demo catalog disabled. Supply --session FILE.\n"); return 2;
#endif
    }
    bool managerOnly=false,idleSmoke=false;
    const char* managerSmoke=nullptr;
#ifdef PWX_HAVE_DESKTOP_HOST
    if(argc==2&&std::string_view(argv[1])=="--save-manager")managerOnly=true;
    if(argc==3&&std::string_view(argv[1])=="--save-manager-smoke"){managerOnly=true;managerSmoke=argv[2];}
    if(argc==3&&std::string_view(argv[1])=="--desktop-idle-smoke"){idleSmoke=true;explicitProfile=argv[2];}
#endif
    for(int i=(managerOnly||idleSmoke)?argc:1;i<argc;++i) {
        const std::string_view arg=argv[i];
        if(arg=="--smoke-test") { smoke=true; continue; }
        if(arg=="--initialize-session") {if(initialize) return usage();initialize=true;continue;}
        if(arg=="--export-result") {if(exporting) return usage();exporting=true;continue;}
        if(arg=="--snapshot" || arg=="--snapshot-dowsing") {
            if(snapshot || i+1>=argc) return usage();
            snapshot=argv[++i]; dowsingSnapshot=arg=="--snapshot-dowsing"; continue;
        }
        if(arg=="--sound-theme") {if(soundPath || i+1>=argc)return usage();soundPath=argv[++i];if(!*soundPath)return usage();continue;}
        if(arg=="--theme") {if(themePath || i+1>=argc)return usage();themePath=argv[++i];if(!*themePath)return usage();continue;}
        if(arg=="--session") {
            if(incomingSession || i+1>=argc) return usage();
            incomingSession=argv[++i]; if(!*incomingSession) return usage(); demoOverride=true; continue;
        }
        if(arg=="--profile") {
            if(explicitProfile || i+1>=argc) return usage();
            explicitProfile=argv[++i]; if(!*explicitProfile) return usage(); continue;
        }
        if(arg=="--course" || arg=="--steps") {
            demoOverride=true;
            if(i+1>=argc) return usage();
            const std::string_view value=argv[++i];
            std::uint32_t number=0;
            const auto parsed=std::from_chars(value.data(),value.data()+value.size(),number);
            if(parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size()) return usage();
            if(arg=="--course") {
#if PWX_WITH_HGSS_DEMO
                explicitCourse=true;
                if(!pwx::hgss::course(number)) return usage();
                selected=static_cast<std::uint8_t>(number);
#else
                return usage();
#endif
            }
            else { if(number>99999) return usage(); steps=number; explicitSteps=true; }
            continue;
        }
        return usage();
    }
    if(initialize || exporting) {
        if(initialize==exporting || !explicitProfile || smoke || snapshot || explicitCourse || explicitSteps || themePath || soundPath ||
           (initialize && !incomingSession) || (exporting && incomingSession)) return usage();
        return sessionOperation(explicitProfile,incomingSession,exporting);
    }
    if((smoke && (snapshot || demoOverride || explicitProfile)) || (snapshot && explicitProfile) || (explicitCourse && incomingSession)) return usage();
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL init failed: %s\n", SDL_GetError()); return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    auto* window = SDL_CreateWindow(managerOnly?"OpenWalker | Game Saves":
        "OpenWalker | Left / Enter / Right | S: simulate steps",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 624, 552,
        SDL_WINDOW_RESIZABLE | (smoke || snapshot || managerSmoke || idleSmoke ? SDL_WINDOW_HIDDEN : 0));
    auto* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (window && !renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    auto* texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING, pwx::kScreenWidth, pwx::kScreenHeight) : nullptr;
    char* pref=nullptr;
    std::string defaultPath;
    const char* profilePath=explicitProfile;
    std::string managerRoot;
    if(!smoke&&!snapshot){
        if(!idleSmoke&&!managerSmoke)pref=SDL_GetPrefPath("OpenWalker","OpenWalker");
#ifdef PWX_HAVE_DESKTOP_HOST
        if(pref)managerRoot=pref;
        else if(idleSmoke)managerRoot=std::filesystem::path(explicitProfile).parent_path().string();
#endif
    }
    if(!managerOnly && !smoke && !snapshot && !demoOverride && !profilePath) {
        auto* legacy=SDL_GetPrefPath("PokewalkerX","PokewalkerX");
        defaultPath=pwx::platform::selectProfileBase(
            pref?std::string(pref)+"walker":std::string{},
            legacy?std::string(legacy)+"walker":std::string{});
        SDL_free(legacy);
        if(!defaultPath.empty()) profilePath=defaultPath.c_str();
    }
    int result = 1;
#ifdef PWX_HAVE_DESKTOP_HOST
    if(managerOnly){
        if(renderer){
            const bool finished=pwx::desktop::showSaveManager(window,renderer,managerRoot,managerSmoke);
            result=(finished||!managerSmoke)?0:1;
        }
    }else
#endif
    if(!smoke && !snapshot && !demoOverride && !profilePath) {
        std::fprintf(stderr,"Unable to locate local profile directory.\n");
    } else if (renderer && texture && SDL_RenderSetLogicalSize(renderer, 104, managerRoot.empty()?92:104) == 0) {
        DesktopProfileLock lock(profilePath);
        if(!lock.ready()) std::fprintf(stderr,"Profile is busy or locked.\n");
        else if(profilePath && closedWalk(profilePath))
            std::fprintf(stderr,"Walk already sealed for return; retain this profile until confirmed.\n");
        else {
            SDL_RenderSetIntegerScale(renderer, SDL_TRUE);
            result = run(window, renderer, texture, smoke, snapshot, dowsingSnapshot, selected, steps,profilePath,demoOverride,incomingSession,themePath,soundPath,managerRoot,idleSmoke);
        }
    } else {
        std::fprintf(stderr, "SDL graphics failed: %s\n", SDL_GetError());
    }
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_free(pref);
    SDL_Quit();
    return result;
}
