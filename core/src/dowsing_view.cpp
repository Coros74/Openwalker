#include "pwx/dowsing_view.hpp"
#include "pwx/ui_theme.hpp"
#include <algorithm>

namespace pwx {
namespace {
void centered(Framebuffer& out, int y, std::string_view label, int scale = 1) noexcept {
    out.text((kScreenWidth - Framebuffer::textWidth(label, scale))/2, y, label, scale);
}
void patch(Framebuffer& out,int x,int y,bool empty) noexcept {
    drawUiIcon(out,empty?UiIcon::DowsingLight:UiIcon::DowsingDark,x,y);
}
void cursor(Framebuffer& out,int x,int y) noexcept {
    drawUiIcon(out,UiIcon::DowsingCursor,x-2,y);
}
} // namespace

void drawItemIcon(Framebuffer& out,int x,int y,ItemId item) noexcept {
    drawUiIcon(out,item?UiIcon::Item:UiIcon::ItemEmpty,x,y);
}

void drawDowsing(Framebuffer& out, const DowsingGame& game, RouteData route,
                 SpriteView background, const ItemInventory& inventory,int frame) noexcept {
    out.clear();
    if (game.phase() == DowsingPhase::Replace) {
        centered(out,3,"REPLACE ITEM?");
        centered(out,13,route.itemName(game.foundItem()));
        drawUiIcon(out,UiIcon::NavLeft,2,23);
        for (int i=0;i<static_cast<int>(kCarrySlots);++i) {
            int x = 16+i*28;
            drawItemIcon(out,x,30,inventory.at(static_cast<std::size_t>(i)));
            if (i==game.replacementSlot()) cursor(out,x+5,44);
        }
        out.fill(0,48,96,16,Shade::Background);
        out.fill(0,48,96,1,Shade::Ink);out.fill(0,63,96,1,Shade::Ink);
        out.fill(0,48,1,16,Shade::Ink);out.fill(95,48,1,16,Shade::Ink);
        centered(out,50,route.itemName(inventory.at(static_cast<std::size_t>(game.replacementSlot()))));
        centered(out,57,"CONFIRM OR LEFT");
        return;
    }
    out.blit(background,0,0);
    drawUiIcon(out,UiIcon::DowsingAttempts,32,0);
    drawUiIcon(out,static_cast<UiIcon>(static_cast<int>(UiIcon::LcdDigit0)+std::clamp(game.attemptsLeft(),0,9)),64,0);
    drawUiIcon(out,UiIcon::DowsingSuffix,72,0);
    for (int i=0;i<kDowsingPatches;++i) {
        const int x=i*16;
        if(game.phase()==DowsingPhase::Found && i==game.revealedPatch()) continue;
        const int bounce=game.phase()==DowsingPhase::Reveal && i==game.selectedPatch()
            ? ((game.revealRemainingMs()/250)%2?2:-2):0;
        patch(out,x,24+bounce,i==game.emptyPatch());
    }
    if(game.revealedPatch()>=0)
        drawUiIcon(out,UiIcon::BagFilled,game.revealedPatch()*16+4,
            game.phase()==DowsingPhase::Found?24:22);
    switch (game.phase()) {
    case DowsingPhase::Select:
        drawUiIcon(out,frame==0?UiIcon::CursorUpFilled:UiIcon::CursorUpInset,game.selectedPatch()*16+4,40);
        drawLcdMessagePanel(out,48,UiIcon::MessageDowsingSearch);
        break;
    case DowsingPhase::Reveal:
        drawLcdMessagePanel(out,48,UiIcon::MessageDowsingSearch);
        break;
    case DowsingPhase::Found:
        drawLcdItemPanel(out,32,route.itemName(game.foundItem()),true,false);
        drawLcdMessagePanel(out,48,UiIcon::MessageDowsingFound,false,true);
        break;
    case DowsingPhase::Empty:
        drawLcdMessagePanel(out,48,UiIcon::MessageDowsingEmpty);
        break;
    case DowsingPhase::Hint:
        drawLcdMessagePanel(out,48,game.hint()==DowsingHint::Near?UiIcon::MessageDowsingNear:UiIcon::MessageDowsingFar);
        break;
    default: break;
    }
}
} // namespace pwx
