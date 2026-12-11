#include <3ds.h>
#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include "../common/system_clock.hpp"
#include "../common/local_profile.hpp"
#include <sys/stat.h>
#include <cerrno>
#include <algorithm>
#include <array>
#include <cstdio>

namespace {
class ThreeDSController final : public pwx::Controller {
public:
    void scan() {
        hidScanInput();
        const u32 keys = hidKeysDown();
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

private:
    pwx::HorizontalAxis axis_;
    std::array<pwx::Button, 2> events_{};
    std::size_t count_ = 0, index_ = 0;
    bool exit_ = false;
};

void present(const pwx::Framebuffer& screen) {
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
                color = pwx::lcdColor(screen.at((x - x0) / scale, (y - y0) / scale));
            }
            const auto offset = static_cast<std::size_t>(x * height + (height - 1 - y)) * 3;
            pixels[offset] = color.b;
            pixels[offset+1] = color.g;
            pixels[offset+2] = color.r;
        }
    }
}
} // namespace

int main() {
    gfxInitDefault();
    gfxSet3D(false);
    consoleInit(GFX_BOTTOM, nullptr);
    std::printf("PokewalkerX - prototype\n\nD-pad/Circle Pad: Left/Right\nA: Confirm\nSTART: Exit\n\nLocal walker profile only.\nNo Pokemon game saves modified.\n");
    const auto quitWithError=[](const char* message) {
        std::printf("\n%s\nPress START to exit.\n",message);
        while(aptMainLoop()) {
            hidScanInput(); if(hidKeysDown()&KEY_START) break; gspWaitForVBlank();
        }
        gfxExit(); return 1;
    };
    if(mkdir("sdmc:/3ds/PokewalkerX",0777)!=0 && errno!=EEXIST)
        return quitWithError("Cannot create local walker folder.");
    pwx::platform::ProfileStore store("sdmc:/3ds/PokewalkerX/walker");
    pwx::platform::LocalProfile profile;
    profile.seed=pwx::platform::localSeconds();
    profile.walker.rng=static_cast<std::uint32_t>(svcGetSystemTick());
    const auto loaded=store.load(profile);
    if(loaded==pwx::platform::LoadProfile::Invalid)
        return quitWithError("Walker profile damaged; files preserved.");
    const auto& course=*pwx::hgss::course(profile.courseId);
    pwx::WalkerGame game(pwx::demoSprites(),{},course.route(),nullptr,
        pwx::hgss::selectEncounters(course,profile.seed,profile.type1,profile.type2));
    if(!game.restore(profile.walker)) return quitWithError("Invalid walker profile.");
    pwx::StepCounter steps(profile.systemSteps);
    const bool ptmAvailable=R_SUCCEEDED(ptmuInit());
    if(!ptmAvailable) std::printf("\nPedometer unavailable.\n");
    ThreeDSController controller;
    pwx::Framebuffer screen;
    pwx::platform::SystemClock clock;
    bool reportedUnavailable=false;
    const auto readSteps=[&] {
        if(auto time=clock.now()) game.observeTime(*time);
        if(ptmAvailable) {
            u32 total=0;
            if(R_SUCCEEDED(PTMU_GetTotalStepCount(&total))) {
                game.addSteps(steps.sample(total)); reportedUnavailable=false;
            } else if(!reportedUnavailable) {
                std::printf("\nStep counter read failed; will retry.\n");
                reportedUnavailable=true;
            }
        }
    };
    const auto save=[&] {
        const auto saved=game.checkpoint();
        if(!saved) return false;
        profile.walker=*saved; profile.systemSteps=steps.baseline();
        return store.save(profile);
    };
    readSteps(); // establish/restore the device counter before crediting any steps
    if(!save()) { if(ptmAvailable) ptmuExit(); return quitWithError("Cannot save walker profile."); }
    u64 previous=osGetTime(), lastSample=previous,lastSaved=previous;
    bool ok=true;
    while (aptMainLoop()) {
        controller.scan();
        if (controller.exitRequested()) break;
        const auto wattsBefore=game.walkState().watts;
        bool input=false;
        while (const auto button = controller.poll()) { game.press(*button); input=true; }
        const auto now = osGetTime();
        const auto delta = now >= previous ? std::min<u64>(now - previous, 1000) : 0;
        previous = now;
        if(now<lastSample || now-lastSample>=1000) { readSteps(); lastSample=now; }
        game.tick(static_cast<std::uint32_t>(delta));
        // Save on input/settled balance changes and periodically. Any gap in
        // device sampling is credited next time from the persisted baseline.
        if(input || (wattsBefore!=game.walkState().watts && game.screen()==pwx::Screen::Battle) ||
           now<lastSaved || now-lastSaved>=30000) {
            if(!save()) { ok=false; break; }
            lastSaved=now;
        }
        game.draw(screen);
        present(screen);
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    readSteps();
    if(ok) ok=save();
    if(ptmAvailable) ptmuExit();
    if(!ok) return quitWithError("Unable to save walker profile.");
    gfxExit();
    return 0;
}
