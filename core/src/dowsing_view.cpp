#include "pwx/dowsing_view.hpp"
#include <cstdio>

namespace pwx {
namespace {
void centered(Framebuffer& out, int y, std::string_view label, int scale = 1) noexcept {
    out.text((kScreenWidth - Framebuffer::textWidth(label, scale))/2, y, label, scale);
}
void border(Framebuffer& out, int x, int y, int w, int h) noexcept {
    out.fill(x, y, w, 1, Shade::Ink);
    out.fill(x, y+h-1, w, 1, Shade::Ink);
    out.fill(x, y, 1, h, Shade::Ink);
    out.fill(x+w-1, y, 1, h, Shade::Ink);
}
void patch(Framebuffer& out, int x, int y, bool empty) noexcept {
    const auto shade = empty ? Shade::Light : Shade::Ink;
    out.fill(x+1,y+12,14,2,shade);
    for (int i=0; i<5; ++i) {
        const int h = 6 + (i % 3)*2;
        out.fill(x+2+i*3,y+12-h,1,h,shade);
        out.put(x+1+i*3,y+12-h+1,shade);
        out.put(x+3+i*3,y+12-h+2,shade);
    }
}
void cursor(Framebuffer& out, int x, int y) noexcept {
    for (int row=0; row<3; ++row)
        out.fill(x-row,y+row,2*row+1,1,Shade::Ink);
    out.fill(x,y+3,1,3,Shade::Ink);
}
void message(Framebuffer& out, std::string_view first, std::string_view second = {}) noexcept {
    out.fill(0,48,96,16,Shade::Background);
    border(out,0,48,96,16);
    if (second.empty()) centered(out,53,first);
    else {
        centered(out,50,first);
        centered(out,57,second);
    }
}
} // namespace

// Temporary icon art, not extracted from any Pokémon game.
void drawItemIcon(Framebuffer& out, int x, int y, ItemId item) noexcept {
    if (item == 0) {
        border(out,x,y,12,12);
        return;
    }
    out.fill(x+4,y,4,3,Shade::Ink);
    border(out,x+2,y+3,8,9);
    out.fill(x+3,y+6,6,3,Shade::Mid);
    out.fill(x+5,y+5,2,5,Shade::Ink);
}

void drawDowsing(Framebuffer& out, const DowsingGame& game, RouteData route,
                 SpriteView background, const ItemInventory& inventory) noexcept {
    out.clear();
    if (game.phase() == DowsingPhase::Replace) {
        centered(out,3,"REPLACE ITEM?");
        centered(out,13,route.itemName(game.foundItem()));
        out.text(2,23,"<");
        for (int i=0;i<static_cast<int>(kCarrySlots);++i) {
            int x = 16+i*28;
            drawItemIcon(out,x,30,inventory.at(static_cast<std::size_t>(i)));
            if (i==game.replacementSlot()) cursor(out,x+5,44);
        }
        message(out,route.itemName(inventory.at(static_cast<std::size_t>(game.replacementSlot()))),"CONFIRM OR LEFT");
        return;
    }
    out.blit(background,0,0);
    char attempts[16]{};
    std::snprintf(attempts,sizeof(attempts),"ATTEMPTS: %d",game.attemptsLeft());
    out.text(34,4,attempts);
    for (int i=0; i<kDowsingPatches; ++i) {
        const int x = i*16;
        const bool isRevealed = i == game.revealedPatch();
        if (isRevealed) {
            drawItemIcon(out,x+2,26,game.foundItem() ? game.foundItem() : 1);
        } else {
            const int bounce = game.phase()==DowsingPhase::Reveal && i==game.selectedPatch()
                ? static_cast<int>((game.revealRemainingMs()/250)%2)*2 : 0;
            patch(out,x,24-bounce,i==game.emptyPatch());
        }
    }
    switch (game.phase()) {
    case DowsingPhase::Select:
        cursor(out,game.selectedPatch()*16+8,40);
        message(out,"FIND AN ITEM");
        break;
    case DowsingPhase::Reveal:
        message(out,"SEARCHING...");
        break;
    case DowsingPhase::Found:
        message(out,route.itemName(game.foundItem()),"FOUND!");
        break;
    case DowsingPhase::Empty:
        message(out,"NOTHING!",game.attemptsLeft()==0?"NO CHANCES LEFT":"TRY AGAIN");
        break;
    case DowsingPhase::Hint:
        message(out,game.hint()==DowsingHint::Near?"IT IS NEAR!":"IT IS FAR!");
        break;
    default: break;
    }
}
} // namespace pwx
