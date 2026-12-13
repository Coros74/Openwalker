#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace pwx {

constexpr int kScreenWidth = 96;
constexpr int kScreenHeight = 64;

enum class Shade : std::uint8_t {
    Background = 0, Light = 1, Mid = 2, Ink = 3, Transparent = 255
};

// Borrowed indexed pixels in row-major order. The owner must outlive the view.
// Sprite pixels can use the four LCD shades or Transparent.
struct SpriteView {
    int width = 0;
    int height = 0;
    const Shade* pixels = nullptr;
    std::size_t count = 0;
    bool valid() const noexcept;
};

class UiTheme;

class Framebuffer {
public:
    using Pixels = std::array<Shade, kScreenWidth * kScreenHeight>;

    Framebuffer() noexcept { clear(); }
    void clear(Shade shade = Shade::Background) noexcept;
    void put(int x, int y, Shade shade) noexcept;
    void fill(int x, int y, int width, int height, Shade shade) noexcept;
    void blit(SpriteView sprite, int x, int y) noexcept;
    void text(int x, int y, std::string_view value, int scale = 1,
              Shade shade = Shade::Ink) noexcept;
    static int textWidth(std::string_view value, int scale = 1) noexcept;
    const Pixels& pixels() const noexcept { return pixels_; }
    Shade at(int x, int y) const noexcept;
    void setUiTheme(const UiTheme* theme) noexcept { theme_=theme; }
    const UiTheme* uiTheme() const noexcept { return theme_; }

private:
    Pixels pixels_{};
    const UiTheme* theme_=nullptr; // borrowed device-local visual assets
};

// Platforms can map LCD shades to their native color format.
struct RGB { std::uint8_t r, g, b; };
constexpr RGB lcdColor(Shade shade) noexcept {
    switch (shade) {
    case Shade::Ink: return {39, 48, 39};
    case Shade::Mid: return {96, 111, 88};
    case Shade::Light: return {165, 176, 148};
    default: return {212, 221, 193};
    }
}

// Contrast modifies the virtual LCD, not the device's system brightness.
// Level four retains the original default palette.
constexpr RGB lcdColor(Shade shade, std::uint8_t contrast, bool awake=true) noexcept {
    const RGB background=lcdColor(Shade::Background);
    if(!awake) return background;
    const RGB color=lcdColor(shade);
    const int factor=60+10*static_cast<int>(contrast>9?9:contrast);
    const auto channel=[factor](std::uint8_t bg,std::uint8_t fg) constexpr {
        const int result=static_cast<int>(bg)-(static_cast<int>(bg)-fg)*factor/100;
        return static_cast<std::uint8_t>(result<0?0:result>255?255:result);
    };
    return {channel(background.r,color.r),channel(background.g,color.g),channel(background.b,color.b)};
}
} // namespace pwx
