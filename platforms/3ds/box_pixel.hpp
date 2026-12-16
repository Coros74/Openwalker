#pragma once
#include <array>
#include <cstdint>

namespace pwx::platform {
// DS box icons have 5-bit RGB palette channels. Store compact host art with
// one opacity bit, without quantizing it to the walker's four LCD shades.
constexpr int kBoxIconSize=32;
using BoxPixel=std::uint16_t;
using BoxPreviewPixels=std::array<BoxPixel,kBoxIconSize*kBoxIconSize>;
inline constexpr BoxPixel boxPixel(unsigned r,unsigned g,unsigned b,unsigned a=255) noexcept {
    return a<128?0:static_cast<BoxPixel>(0x8000|((r>>3)<<10)|((g>>3)<<5)|(b>>3));
}
inline constexpr unsigned boxChannel(unsigned v) noexcept {return (v<<3)|(v>>2);}
}
