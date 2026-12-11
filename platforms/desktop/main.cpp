#include <SDL.h>
#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include "../common/system_clock.hpp"
#include "../common/local_profile.hpp"
#include <array>
#include <cstdio>
#include <charconv>
#include <string_view>
#include <cstring>
#include <optional>

namespace {
class SDLController final : public pwx::Controller {
public:
    SDLController() {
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
                case SDLK_ESCAPE: quit_ = true; break;
                case SDLK_LEFT: return pwx::Button::Left;
                case SDLK_RIGHT: return pwx::Button::Right;
                case SDLK_RETURN: case SDLK_a: case SDLK_SPACE: return pwx::Button::Confirm;
                case SDLK_s: pendingSteps_ += 20; break; // Desktop demo step source, not a walker button.
                default: break;
                }
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (!gamepad_) gamepad_ = SDL_GameControllerOpen(event.cdevice.which);
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (gamepad_ && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gamepad_)) == event.cdevice.which) {
                    SDL_GameControllerClose(gamepad_);
                    gamepad_ = nullptr;
                    axis_ = {};
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (event.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return pwx::Button::Left;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return pwx::Button::Right;
                case SDL_CONTROLLER_BUTTON_A: return pwx::Button::Confirm;
                default: break;
                }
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
                    if (y >= 73 && y < 87) {
                        if (x >= 15 && x < 35) return pwx::Button::Left;
                        if (x >= 42 && x < 62) return pwx::Button::Confirm;
                        if (x >= 69 && x < 89) return pwx::Button::Right;
                    }
                }
                break;
            }
            default: break;
            }
        }
        return std::nullopt;
    }
    void setRenderer(SDL_Renderer* renderer) { renderer_ = renderer; }
    bool quit() const { return quit_; }
    std::uint32_t takeSteps() {
        const auto steps = pendingSteps_;
        pendingSteps_ = 0;
        return steps;
    }

private:
    SDL_GameController* gamepad_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    pwx::HorizontalAxis axis_;
    bool quit_ = false;
    std::uint32_t pendingSteps_ = 0;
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

bool render(SDL_Renderer* r, SDL_Texture* texture, const pwx::Framebuffer& fb) {
    std::array<std::uint32_t, pwx::kScreenWidth*pwx::kScreenHeight> pixels{};
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const auto color = pwx::lcdColor(fb.pixels()[i]);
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

bool pushKey(SDL_Keycode key) {
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = key;
    return SDL_PushEvent(&event) == 1;
}

int run(SDL_Renderer* renderer, SDL_Texture* texture, bool smoke, const char* snapshot, bool dowsingSnapshot, const pwx::hgss::Course& course, std::uint32_t steps, const char* profilePath, bool demoOverride) {
    SDLController controller;
    controller.setRenderer(renderer);
    pwx::platform::LocalProfile profile;
    profile.courseId=course.id;
    profile.seed=pwx::platform::localSeconds();
    profile.walker.walk.addSteps(steps); // demo step source, not a real save
    profile.walker.rng=static_cast<std::uint32_t>(SDL_GetPerformanceCounter());
    std::optional<pwx::platform::ProfileStore> store;
    if(profilePath) {
        store.emplace(profilePath);
        const auto loaded=store->load(profile);
        if(loaded==pwx::platform::LoadProfile::Invalid ||
           (loaded==pwx::platform::LoadProfile::Loaded && demoOverride)) {
            const char* error=loaded==pwx::platform::LoadProfile::Invalid?
                "Walker profile is unreadable or damaged. Original files were left untouched.":
                "An existing walker profile cannot be restarted with --course or --steps. Use a new profile path.";
            std::fprintf(stderr,"%s\n",error);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"PokewalkerX profile",error,nullptr);
            return 1;
        }
    }
    const auto& activeCourse=*pwx::hgss::course(profile.courseId);
    pwx::WalkerGame game(pwx::demoSprites(),{},activeCourse.route(),nullptr,
        pwx::hgss::selectEncounters(activeCourse,profile.seed,profile.type1,profile.type2));
    if(!game.restore(profile.walker)) return 1;
    pwx::Framebuffer framebuffer;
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

    auto previous = SDL_GetTicks();
    bool tested = false;
    while (!controller.quit()) {
        if (smoke && !tested) {
            if (!pushKey(SDLK_RETURN) || !pushKey(SDLK_RIGHT) || !pushKey(SDLK_RETURN) || !pushKey(SDLK_s))
                return 1;
        }
        bool input=false;
        const auto wattsBefore=game.walkState().watts;
        while (const auto button = controller.poll()) { game.press(*button); input=true; }
        if (auto time = clock.now()) game.observeTime(*time);
        const auto newSteps=controller.takeSteps();
        game.addSteps(newSteps);
        const auto now = SDL_GetTicks();
        game.tick(now - previous);
        if(store && (input || newSteps || wattsBefore!=game.walkState().watts || now-lastSaved>=30000)) {
            if(!save()) { std::fprintf(stderr,"Unable to save walker profile.\n"); return 1; }
            lastSaved=now;
        }
        previous = now;
        game.draw(framebuffer);
        if (!render(renderer, texture, framebuffer)) return 1;
        if (snapshot && !saveSnapshot(renderer, snapshot)) {
            std::fprintf(stderr, "Snapshot failed: %s\n", SDL_GetError());
            return 1;
        }
        SDL_RenderPresent(renderer);
        if (snapshot) return 0;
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
            ok = ok && render(renderer,texture,framebuffer);
            ok = ok && pushKey(SDLK_RETURN) && pushKey(SDLK_RETURN);
            while (const auto button=controller.poll()) game.press(*button);
            game.tick(2250);
            game.draw(framebuffer);
            ok = ok && game.battle().phase()==pwx::BattlePhase::Caught && render(renderer,texture,framebuffer);
            ok = ok && pushKey(SDLK_RETURN);
            while (const auto button=controller.poll()) game.press(*button);
            ok = ok && game.screen()==pwx::Screen::Home && game.captures().count()==1 && game.inventory().count()==1;
            std::printf("Desktop input/render, Dowsing and Radar smoke: %s\n", ok ? "passed" : "failed");
            return ok ? 0 : 1;
        }
        SDL_Delay(16);
    }
    return save()?0:1;
}
} // namespace

int main(int argc, char** argv) {
    bool smoke=false, dowsingSnapshot=false, demoOverride=false;
    const char* explicitProfile=nullptr;
    const char* snapshot=nullptr;
    const auto* selected=pwx::hgss::course(0);
    std::uint32_t steps=367;
    const auto usage=[] {
        std::fprintf(stderr,"Usage: PokewalkerX [--profile BASE] [--course 0-26] [--steps 0-99999] [--snapshot FILE | --snapshot-dowsing FILE]\n"
                            "       PokewalkerX --list-courses\n");
        return 2;
    };
    if(argc==2 && std::string_view(argv[1])=="--list-courses") {
        for(const auto& course:pwx::hgss::courses()) {
            std::printf("%2u  %.*s\n",static_cast<unsigned>(course.id),
                static_cast<int>(course.name.size()),course.name.data());
        }
        return 0;
    }
    for(int i=1;i<argc;++i) {
        const std::string_view arg=argv[i];
        if(arg=="--smoke-test") { smoke=true; continue; }
        if(arg=="--snapshot" || arg=="--snapshot-dowsing") {
            if(snapshot || i+1>=argc) return usage();
            snapshot=argv[++i]; dowsingSnapshot=arg=="--snapshot-dowsing"; continue;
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
            if(arg=="--course") { selected=pwx::hgss::course(number); if(!selected) return usage(); }
            else { if(number>99999) return usage(); steps=number; }
            continue;
        }
        return usage();
    }
    if((smoke && (snapshot || demoOverride || explicitProfile)) || (snapshot && explicitProfile)) return usage();
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL init failed: %s\n", SDL_GetError()); return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    auto* window = SDL_CreateWindow("PokewalkerX | Left / Enter / Right | S: demo steps",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 624, 552,
        SDL_WINDOW_RESIZABLE | (smoke || snapshot ? SDL_WINDOW_HIDDEN : 0));
    auto* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (window && !renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    auto* texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING, pwx::kScreenWidth, pwx::kScreenHeight) : nullptr;
    char* pref=nullptr;
    std::string defaultPath;
    const char* profilePath=explicitProfile;
    if(!smoke && !snapshot && !demoOverride && !profilePath) {
        pref=SDL_GetPrefPath("PokewalkerX","PokewalkerX");
        if(pref) { defaultPath=std::string(pref)+"walker"; profilePath=defaultPath.c_str(); }
    }
    int result = 1;
    if(!smoke && !snapshot && !demoOverride && !profilePath) {
        std::fprintf(stderr,"Unable to locate local profile directory.\n");
    } else if (renderer && texture && SDL_RenderSetLogicalSize(renderer, 104, 92) == 0) {
        SDL_RenderSetIntegerScale(renderer, SDL_TRUE);
        result = run(renderer, texture, smoke, snapshot, dowsingSnapshot, *selected, steps,profilePath,demoOverride);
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
