#include <3ds.h>
#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include "../common/system_clock.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>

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
    std::printf("PokewalkerX - prototype\n\nD-pad/Circle Pad: Left/Right\nA: Confirm\nSTART: Exit\n\nDemo artwork and step count.\nNo save files are modified.\n");
    ThreeDSController controller;
    pwx::WalkState initial{};
    initial.addSteps(367);
    pwx::WalkerGame game(pwx::demoSprites(), initial, pwx::hgss::refreshingField(), nullptr,
                         pwx::hgss::refreshingFieldEncounters(static_cast<std::uint32_t>(std::time(nullptr))%86400u));
    game.seedRandom(static_cast<std::uint32_t>(svcGetSystemTick()));
    pwx::Framebuffer screen;
    pwx::platform::SystemClock clock;
    u64 previous = osGetTime();
    while (aptMainLoop()) {
        controller.scan();
        if (controller.exitRequested()) break;
        while (const auto button = controller.poll()) game.press(*button);
        const auto now = osGetTime();
        const auto delta = now >= previous ? std::min<u64>(now - previous, 1000) : 0;
        previous = now;
        if (auto time = clock.now()) game.observeTime(*time);
        game.tick(static_cast<std::uint32_t>(delta));
        game.draw(screen);
        present(screen);
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    gfxExit();
    return 0;
}
