#include "pwx/walker.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
}

int main() {
    using namespace pwx;
    auto sprites = demoSprites();
    expect(sprites.valid(), "two exact 64x48 Pokemon frames and a 32x48 route");
    expect(sprites.pokemon[0].pixels != sprites.pokemon[1].pixels, "distinct animation buffers");
    WalkerGame game(sprites);
    Framebuffer fb;
    game.draw(fb);
    auto first = fb.pixels();
    game.tick(499);
    game.draw(fb);
    expect(fb.pixels() == first, "frame holds until 500ms");
    game.tick(1);
    game.draw(fb);
    expect(fb.pixels() != first, "second Pokemon frame changes pixels");
    for (int y = 0; y < kScreenHeight; ++y) {
        for (int x = 0; x < kScreenWidth; ++x) {
            if (x < kRouteWidth || y >= kPokemonHeight)
                expect(fb.at(x,y) == first[static_cast<std::size_t>(y*kScreenWidth+x)], "route and HUD stay fixed");
        }
    }
    game.tick(500);
    game.draw(fb);
    expect(fb.pixels() == first, "animation loops without drift");
    game.press(Button::Left);
    expect(game.screen() == Screen::Home, "home only opens via confirm");
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Menu && game.selection() == 0, "open menu");
    game.press(Button::Left);
    expect(game.selection() == 3, "left wraps menu");
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Status, "confirm enters status");
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Menu, "confirm returns to menu");
    game.press(Button::Right);
    game.press(Button::Right);
    expect(game.selection() == 1, "navigate to Pokemon");
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Pokemon, "Pokemon detail");
    game.press(Button::Confirm);
    game.press(Button::Right);
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Route, "route detail");
    game.press(Button::Confirm);
    game.press(Button::Left);
    game.press(Button::Left);
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Home, "return to walk");
    game.addSteps(19);
    expect(game.walkState().watts == 0 && game.walkState().stepRemainder == 19, "partial watt retained");
    game.addSteps(1);
    expect(game.walkState().steps == 20 && game.walkState().watts == 1, "20 steps earn 1 watt");
    game.addSteps(43);
    expect(game.walkState().steps == 63 && game.walkState().watts == 3 && game.walkState().stepRemainder == 3, "batch steps");
    WalkState maxed{std::numeric_limits<std::uint32_t>::max()-1, std::numeric_limits<std::uint32_t>::max()-1, 19};
    maxed.addSteps(100);
    expect(maxed.steps == std::numeric_limits<std::uint32_t>::max() &&
           maxed.watts == std::numeric_limits<std::uint32_t>::max(), "counter overflow protected");

    auto clip = std::array<Shade,4>{Shade::Ink, Shade::Transparent, Shade::Mid, Shade::Light};
    fb.clear(); fb.blit({2,2,clip.data(),clip.size()}, -1, 0);
    expect(fb.at(0,0) == Shade::Background && fb.at(0,1) == Shade::Light, "clipping and transparency");
    fb.clear(); fb.blit({3,3,clip.data(),clip.size()},0,0);
    expect(fb.at(0,0) == Shade::Background, "short sprite buffer rejected");
    fb.blit({2,2,clip.data(),clip.size()},95,63);
    expect(fb.at(95,63) == Shade::Ink && fb.at(96,63) == Shade::Transparent, "bottom-right clipping");
    HorizontalAxis axis;
    expect(axis.update(-17000,16000,8000) == Button::Left, "analog left");
    expect(!axis.update(-20000,16000,8000), "held stick does not repeat");
    expect(!axis.update(0,16000,8000), "neutral rearms");
    expect(axis.update(17000,16000,8000) == Button::Right, "analog right");
    std::cout << "All portable walker tests passed\n";
}
