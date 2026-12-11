#include "pwx/walker.hpp"
#include <array>

namespace pwx {
namespace {

// Draw an original little test creature with a leafy tail. The assets are
// actual 64x48 frames, generated from easily editable 32x24 indexed pixel art.
constexpr std::array<const char*, 24> kCreature{
    "................................",
    "................##..............",
    "...............#++#....##.......",
    "..........##..#++++#..#++#......",
    ".........#++###++++###++++#.....",
    ".........#++++++++++++++++#.....",
    "........#++++++++++++++++++#....",
    ".......#++++++++++++++++++++#...",
    ".......#++++##++++++##++++++#...",
    ".......#++++##++++++##++++++#...",
    "...##..#++++++++++++++++++++#...",
    "..#++#.#+++++++####+++++++++#...",
    ".#++++##++++++++++++++++++++#...",
    ".#++++++#++++++++++++++++++#....",
    "..#+++++#+++++########+++++#....",
    "...####.#++++#++++++++#++++#....",
    "........#++++#++++++++#++++#....",
    ".........#++++#++++++#++++#.....",
    "..........#++++######++++#......",
    "...........##############.......",
    "............###....###..........",
    "...........####....####.........",
    "................................",
    "................................",
};
using PokemonPixels = std::array<Shade, kPokemonWidth * kPokemonHeight>;
constexpr Shade decode(char c) {
    return c == '#' ? Shade::Ink : c == '+' ? Shade::Mid : Shade::Transparent;
}
constexpr PokemonPixels pokemonFrame(bool alternate) {
    PokemonPixels result{};
    for (auto& px : result) px = Shade::Transparent;
    for (int row = 0; row < 24; ++row) {
        for (int col = 0; col < 32; ++col) {
            auto shade = decode(kCreature[static_cast<std::size_t>(row)][col]);
            // Switch planted feet and bob the body by one source pixel.
            if (alternate && row >= 20 && row <= 21) {
                const bool foot = row == 20 ? (col >= 12 && col <= 15) || (col >= 21 && col <= 23)
                                            : (col >= 13 && col <= 16) || (col >= 20 && col <= 22);
                shade = foot ? Shade::Ink : Shade::Transparent;
            }
            const int y = row * 2 - (alternate && row < 20 ? 1 : 0);
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    if (y + dy >= 0 && y + dy < kPokemonHeight)
                        result[static_cast<std::size_t>((y + dy) * kPokemonWidth + col*2 + dx)] = shade;
                }
            }
        }
    }
    return result;
}
using RoutePixels = std::array<Shade, kRouteWidth * kRouteHeight>;
constexpr RoutePixels routePixels() {
    RoutePixels result{};
    for (auto& px : result) px = Shade::Transparent;
    for (int y = 0; y < kRouteHeight; ++y) {
        for (int x = 0; x < kRouteWidth; ++x) {
            Shade shade = Shade::Transparent;
            if (y >= 43) shade = y == 43 ? Shade::Mid : Shade::Light;
            if (y == 42 && (x % 4 == 1 || x % 4 == 2)) shade = Shade::Mid;
            for (const int center : {5,17,26}) {
                const int top = center == 17 ? 30 : 33;
                const int dx = x > center ? x - center : center - x;
                const int crownBottom = top + 7;
                if (y >= top && y < crownBottom && dx <= (y == top || y == crownBottom-1 ? 1 : 2))
                    shade = Shade::Ink;
                if (x == center && y >= crownBottom && y < 43) shade = Shade::Ink;
            }
            result[static_cast<std::size_t>(y * kRouteWidth + x)] = shade;
        }
    }
    return result;
}
constexpr auto kFrame0 = pokemonFrame(false);
constexpr auto kFrame1 = pokemonFrame(true);
constexpr auto kRoute = routePixels();
} // namespace

WalkerSprites demoSprites() noexcept {
    return {{{{kPokemonWidth,kPokemonHeight,kFrame0.data(),kFrame0.size()},
              {kPokemonWidth,kPokemonHeight,kFrame1.data(),kFrame1.size()}}},
             {kRouteWidth,kRouteHeight,kRoute.data(),kRoute.size()}};
}

} // namespace pwx
