#include "pwx/walker.hpp"
#include <algorithm>
#include <cstdio>
#include <limits>

namespace pwx {
namespace {

constexpr std::array<std::string_view, 4> kMenu{"WALK", "POKEMON", "ROUTE", "STATUS"};
void centered(Framebuffer& fb, int y, std::string_view text, int scale = 1) noexcept {
    fb.text((kScreenWidth - Framebuffer::textWidth(text, scale)) / 2, y, text, scale);
}
void number(Framebuffer& fb, int right, int y, std::uint32_t value, int scale = 2) noexcept {
    char buffer[11]{};
    std::snprintf(buffer, sizeof(buffer), "%lu", static_cast<unsigned long>(value));
    if (Framebuffer::textWidth(buffer, scale) > right - 20) scale = 1;
    fb.text(right - Framebuffer::textWidth(buffer, scale), y, buffer, scale);
}
std::uint32_t saturated(std::uint32_t old, std::uint64_t amount) noexcept {
    const auto sum = static_cast<std::uint64_t>(old) + amount;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(sum, std::numeric_limits<std::uint32_t>::max()));
}
void outline(Framebuffer& fb, int x, int y, int w, int h) noexcept {
    fb.fill(x, y, w, 1, Shade::Ink); fb.fill(x, y+h-1, w, 1, Shade::Ink);
    fb.fill(x, y, 1, h, Shade::Ink); fb.fill(x+w-1, y, 1, h, Shade::Ink);
}
void homeIcons(Framebuffer& fb) noexcept {
    // A tiny original music-note icon and two placeholder status marks.
    outline(fb, 6, 5, 15, 12);
    fb.fill(15, 8, 1, 6, Shade::Ink);
    fb.fill(12, 12, 4, 2, Shade::Ink);
    fb.fill(15, 8, 3, 1, Shade::Ink);
    outline(fb, 3, 55, 7, 7);
    fb.fill(3, 58, 7, 1, Shade::Ink);
    fb.fill(6, 57, 1, 3, Shade::Ink);
    outline(fb, 15, 55, 6, 7);
    fb.fill(17, 53, 2, 2, Shade::Ink);
}
} // namespace

bool WalkerSprites::valid() const noexcept {
    for (const auto& sprite : pokemon) {
        if (!sprite.valid() || sprite.width != kPokemonWidth || sprite.height != kPokemonHeight)
            return false;
    }
    return route.valid() && route.width == kRouteWidth && route.height == kRouteHeight;
}

void WalkState::addSteps(std::uint32_t count) noexcept {
    steps = saturated(steps, count);
    const auto total = static_cast<std::uint64_t>(stepRemainder % kStepsPerWatt) + count;
    watts = saturated(watts, total / kStepsPerWatt);
    stepRemainder = static_cast<std::uint32_t>(total % kStepsPerWatt);
}

void WalkerGame::tick(std::uint32_t elapsedMs) noexcept {
    phaseMs_ = (phaseMs_ + elapsedMs % 1000u) % 1000u;
}

void WalkerGame::press(Button button) noexcept {
    if (screen_ == Screen::Home) {
        if (button == Button::Confirm) {
            screen_ = Screen::Menu;
            selected_ = 0;
        }
        return;
    }
    if (screen_ == Screen::Menu) {
        const int n = static_cast<int>(kMenu.size());
        if (button == Button::Left) selected_ = (selected_ + n - 1) % n;
        if (button == Button::Right) selected_ = (selected_ + 1) % n;
        if (button == Button::Confirm) {
            constexpr std::array<Screen, 4> targets{Screen::Home, Screen::Pokemon, Screen::Route, Screen::Status};
            screen_ = targets[static_cast<std::size_t>(selected_)];
        }
        return;
    }
    if (button == Button::Confirm) screen_ = Screen::Menu;
}

void WalkerGame::draw(Framebuffer& out) const noexcept {
    out.clear();
    switch (screen_) {
    case Screen::Home:
        out.blit(sprites_.route, 0, 0);
        out.blit(sprites_.pokemon[static_cast<std::size_t>(pokemonFrame())], kRouteWidth, 0);
        out.fill(2, 48, kScreenWidth - 4, 1, Shade::Ink);
        homeIcons(out);
        number(out, 93, 52, walk_.steps);
        break;
    case Screen::Menu:
        centered(out, 5, "MENU", 2);
        outline(out, 10, 20, 76, 24);
        centered(out, 28, kMenu[static_cast<std::size_t>(selected_)], 2);
        out.text(2, 29, "<");
        out.text(91, 29, ">");
        centered(out, 54, "CONFIRM", 1);
        break;
    case Screen::Pokemon:
        centered(out, 1, "POKEMON");
        out.blit(sprites_.pokemon[static_cast<std::size_t>(pokemonFrame())], 16, 7);
        centered(out, 58, "BACK");
        break;
    case Screen::Route:
        centered(out, 3, "ROUTE");
        out.blit(sprites_.route, 32, 8);
        centered(out, 58, "BACK");
        break;
    case Screen::Status:
        centered(out, 3, "STATUS", 2);
        out.text(3, 22, "STEPS");
        number(out, 93, 20, walk_.steps);
        out.text(3, 38, "WATTS");
        number(out, 93, 36, walk_.watts);
        centered(out, 58, "BACK");
        break;
    }
}
} // namespace pwx
