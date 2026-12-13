#include "pwx/walker.hpp"
#include <array>

namespace pwx {
namespace {
#include "default_sprite_pixels.inc"

template<std::size_t N>
constexpr auto decode(const char (&text)[N]) noexcept {
    std::array<Shade,N-1> out{};
    for (std::size_t i=0; i<N-1; ++i)
        out[i]=text[i]=='.'?Shade::Transparent:static_cast<Shade>(text[i]-'0');
    return out;
}
constexpr auto large0=decode(kLarge0),large1=decode(kLarge1);
constexpr auto small0=decode(kSmall0),small1=decode(kSmall1);
constexpr auto bg1=decode(kBackground1),bg2=decode(kBackground2),bg3=decode(kBackground3),
    bg4=decode(kBackground4),bg5=decode(kBackground5),bg6=decode(kBackground6),
    bg7=decode(kBackground7),bg8=decode(kBackground8);
static_assert(large0.size()==64*48 && large1.size()==64*48);
static_assert(small0.size()==32*24 && small1.size()==32*24);
static_assert(bg1.size()==32*24 && bg8.size()==32*24);
}
SpriteView placeholderBackground(unsigned variant) noexcept {
    constexpr std::array<const Shade*,8> images{
        bg1.data(),bg2.data(),bg3.data(),bg4.data(),bg5.data(),bg6.data(),bg7.data(),bg8.data()};
    const auto index=variant>=1 && variant<=images.size()?variant-1:0;
    return {32,24,images[index],32*24};
}
WalkerSprites demoSprites() noexcept {
    WalkerSprites sprites{};
    sprites.pokemon={SpriteView{64,48,large0.data(),large0.size()},
                     SpriteView{64,48,large1.data(),large1.size()}};
    sprites.small={SpriteView{32,24,small0.data(),small0.size()},
                   SpriteView{32,24,small1.data(),small1.size()}};
    for (auto& pair:sprites.wildSmall) pair=sprites.small;
    sprites.joiningLarge=sprites.pokemon;
    sprites.route=placeholderBackground(1);
    return sprites;
}
} // namespace pwx
