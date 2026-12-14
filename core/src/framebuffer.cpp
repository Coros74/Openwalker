#include "pwx/framebuffer.hpp"
#include <algorithm>
#include <limits>

namespace pwx {

bool SpriteView::valid() const noexcept {
    if (!pixels || width <= 0 || height <= 0) return false;
    const auto w = static_cast<std::size_t>(width);
    const auto h = static_cast<std::size_t>(height);
    return w <= count / h;
}

void Framebuffer::clear(Shade shade) noexcept {
    pixels_.fill(shade == Shade::Transparent ? Shade::Background : shade);
}

void Framebuffer::put(int x, int y, Shade shade) noexcept {
    if (x >= 0 && x < kScreenWidth && y >= 0 && y < kScreenHeight &&
        shade != Shade::Transparent) {
        pixels_[static_cast<std::size_t>(y * kScreenWidth + x)] = shade;
    }
}

Shade Framebuffer::at(int x, int y) const noexcept {
    if (x < 0 || x >= kScreenWidth || y < 0 || y >= kScreenHeight)
        return Shade::Transparent;
    return pixels_[static_cast<std::size_t>(y * kScreenWidth + x)];
}

void Framebuffer::fill(int x, int y, int width, int height, Shade shade) noexcept {
    if (width <= 0 || height <= 0 || shade == Shade::Transparent) return;
    const int left = std::max(0, x);
    const int top = std::max(0, y);
    const auto right = std::min<std::int64_t>(kScreenWidth, static_cast<std::int64_t>(x) + width);
    const auto bottom = std::min<std::int64_t>(kScreenHeight, static_cast<std::int64_t>(y) + height);
    for (int row = top; row < bottom; ++row) {
        for (int col = left; col < right; ++col) put(col, row, shade);
    }
}

void Framebuffer::blit(SpriteView sprite, int x, int y) noexcept {
    if (!sprite.valid()) return;
    const auto left = std::max<std::int64_t>(0, -static_cast<std::int64_t>(x));
    const auto top = std::max<std::int64_t>(0, -static_cast<std::int64_t>(y));
    const auto right = std::min<std::int64_t>(sprite.width, static_cast<std::int64_t>(kScreenWidth) - x);
    const auto bottom = std::min<std::int64_t>(sprite.height, static_cast<std::int64_t>(kScreenHeight) - y);
    for (auto row = top; row < bottom; ++row) {
        for (auto col = left; col < right; ++col) {
            const auto offset = static_cast<std::size_t>(row) * static_cast<std::size_t>(sprite.width)
                                + static_cast<std::size_t>(col);
            put(static_cast<int>(x + col), static_cast<int>(y + row), sprite.pixels[offset]);
        }
    }
}

// Five rows of three pixels (MSB on the left). Small LCD bitmap font.
using Glyph = std::array<std::uint8_t, 5>;
static Glyph glyph(char c) noexcept {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
    case '0': return {7,5,5,5,7}; case '1': return {2,6,2,2,7};
    case '2': return {7,1,7,4,7}; case '3': return {7,1,7,1,7};
    case '4': return {5,5,7,1,1}; case '5': return {7,4,7,1,7};
    case '6': return {7,4,7,5,7}; case '7': return {7,1,2,2,2};
    case '8': return {7,5,7,5,7}; case '9': return {7,5,7,1,7};
    case 'A': return {2,5,7,5,5}; case 'B': return {6,5,6,5,6};
    case 'C': return {3,4,4,4,3}; case 'D': return {6,5,5,5,6};
    case 'E': return {7,4,6,4,7}; case 'F': return {7,4,6,4,4};
    case 'G': return {3,4,5,5,3}; case 'H': return {5,5,7,5,5};
    case 'I': return {7,2,2,2,7}; case 'J': return {1,1,1,5,2};
    case 'K': return {5,5,6,5,5}; case 'L': return {4,4,4,4,7};
    case 'M': return {5,7,7,5,5}; case 'N': return {5,7,7,7,5};
    case 'O': return {2,5,5,5,2}; case 'P': return {6,5,6,4,4};
    case 'Q': return {2,5,5,3,1}; case 'R': return {6,5,6,5,5};
    case 'S': return {3,4,2,1,6}; case 'T': return {7,2,2,2,2};
    case 'U': return {5,5,5,5,7}; case 'V': return {5,5,5,5,2};
    case 'W': return {5,5,7,7,5}; case 'X': return {5,5,2,5,5};
    case 'Y': return {5,5,2,2,2}; case 'Z': return {7,1,2,4,7};
    case '-': return {0,0,7,0,0}; case '/': return {1,1,2,4,4}; case '<': return {1,2,4,2,1};
    case '>': return {4,2,1,2,4}; case ':': return {0,2,0,2,0};
    case '!': return {2,2,2,0,2}; case '.': return {0,0,0,0,2};
    case '\'': return {2,2,0,0,0};
    case ' ': return {0,0,0,0,0}; default: return {7,1,3,0,2};
    }
}

void Framebuffer::text(int x, int y, std::string_view value, int scale, Shade shade) noexcept {
    if (scale < 1 || scale > 8) return;
    for (const char c : value) {
        const auto rows = glyph(c);
        for (int row = 0; row < 5; ++row) {
            for (int col = 0; col < 3; ++col) {
                if (rows[row] & (1u << (2 - col))) {
                    fill(x + col * scale, y + row * scale, scale, scale, shade);
                }
            }
        }
        if (x > kScreenWidth) break;
        x += 4 * scale;
    }
}

int Framebuffer::textWidth(std::string_view value, int scale) noexcept {
    if (value.empty() || scale < 1 || scale > 8) return 0;
    return static_cast<int>((4 * std::min<std::size_t>(value.size(), 1000) - 1) * scale);
}
} // namespace pwx
