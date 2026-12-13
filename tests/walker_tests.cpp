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
    expect(sprites.valid(), "two exact 64x48 Pokemon frames and a 32x24 route");
    expect(sprites.pokemon[0].pixels != sprites.pokemon[1].pixels, "distinct animation buffers");
    expect(sprites.small[0].valid() && sprites.wildSmall[2][1].valid() &&
        sprites.joiningLarge[0].valid(),"complete default artwork for companion and encounters");
    expect(sprites.pokemon[0].pixels==sprites.joiningLarge[0].pixels &&
        sprites.small[1].pixels==sprites.wildSmall[1][1].pixels,
        "shared original default creature for all species");
    for(unsigned i=1;i<=8;++i)
        expect(placeholderBackground(i).valid(),"eight built-in background variants");
    expect(placeholderBackground(1).pixels!=placeholderBackground(2).pixels,
        "background variants use distinct original artwork");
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
    expect(game.screen() == Screen::Menu && game.selection() == 5, "left opens settings");
    game.press(Button::Right);
    expect(game.screen() == Screen::Home, "past right menu edge returns home");
    game.press(Button::Right);
    expect(game.screen() == Screen::Menu && game.selection() == 0, "right opens radar");
    game.press(Button::Left);
    expect(game.screen() == Screen::Home, "past left menu edge returns home");
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Menu && game.selection() == 2, "confirm opens connect");
    game.press(Button::Right);
    game.press(Button::Confirm);
    expect(game.screen() == Screen::TrainerCard && game.historyPage() == 0, "trainer card");
    game.press(Button::Right);
    expect(game.historyPage() == 1, "yesterday history");
    for (int i=0; i<10; ++i) game.press(Button::Right);
    expect(game.historyPage() == 7, "seven day history");
    for (int i=0; i<8; ++i) game.press(Button::Left);
    expect(game.screen() == Screen::Menu, "back from first page");
    game.press(Button::Right);
    game.press(Button::Confirm);
    expect(game.screen() == Screen::Inventory, "inventory detail");
    game.press(Button::Left);
    game.press(Button::Right);
    game.press(Button::Right);
    expect(game.screen() == Screen::Home, "menu exits through end");
    game.addSteps(19);
    expect(game.walkState().watts == 0 && game.walkState().stepRemainder == 19, "partial watt retained");
    game.addSteps(1);
    expect(game.walkState().steps == 20 && game.walkState().watts == 1, "20 steps earn 1 watt");
    game.addSteps(43);
    expect(game.walkState().steps == 63 && game.walkState().totalSteps == 63 &&
        game.walkState().watts == 3 && game.walkState().stepRemainder == 3, "batch steps");
    WalkState maxed;
    maxed.steps = 99998; maxed.totalSteps = 9999998; maxed.hourlySteps = 9998;
    maxed.watts = 9998; maxed.stepRemainder = 19;
    maxed.addSteps(100);
    expect(maxed.steps == 99999 && maxed.totalSteps == 9999999 && maxed.hourlySteps == 9999 &&
           maxed.watts == 9999 && maxed.stepRemainder == 19, "original counter caps and remainder");
    expect(maxed.spendWatts(10) && maxed.watts == 9989, "spend watts");
    expect(!maxed.spendWatts(9990) && maxed.watts == 9989, "insufficient watts not charged");
    maxed.awardWatts(100);
    expect(maxed.watts == 9999, "watts award caps");
    WalkState clocked;
    clocked.observeTime({100,23,55});
    clocked.addSteps(39);
    expect(clocked.steps == 39 && clocked.totalSteps == 39 && clocked.watts == 1, "day before midnight");
    clocked.observeTime({101,0,0});
    expect(clocked.steps == 0 && clocked.hourlySteps == 0 && clocked.history[0] == 39 &&
           clocked.days == 1 && clocked.stepRemainder == 19 && clocked.watts == 1, "midnight retains watt progress");
    clocked.addSteps(1);
    expect(clocked.steps == 1 && clocked.totalSteps == 40 && clocked.watts == 2, "next day partial watt");
    clocked.observeTime({103,8,0});
    expect(clocked.history[0] == 0 && clocked.history[1] == 1 && clocked.history[2] == 39 &&
           clocked.days == 3 && clocked.steps == 0, "missed day inserts zeros");
    clocked.addSteps(55);
    clocked.observeTime({102,10,0});
    clocked.observeTime({103,9,0});
    expect(clocked.steps == 55 && clocked.days == 3, "backwards clock does not duplicate rollover");
    clocked.observeTime({120,0,0});
    expect(clocked.history == decltype(clocked.history){} && clocked.days == 20, "long absence clears history");
    WalkState custom;
    custom.rolloverHour = 4;
    custom.observeTime({100,3,0});
    custom.addSteps(25);
    custom.observeTime({100,4,0});
    expect(custom.history[0] == 25 && custom.days == 1 && custom.stepRemainder == 5, "custom day boundary");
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
