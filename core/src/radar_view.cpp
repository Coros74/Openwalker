#include "pwx/radar_view.hpp"
#include "pwx/ui_theme.hpp"
#include <cstdio>
namespace pwx {
namespace {
void center(Framebuffer& out,int y,std::string_view text) noexcept {
    out.text((kScreenWidth-Framebuffer::textWidth(text))/2,y,text);
}
void message(Framebuffer& out,std::string_view a,std::string_view b={}) noexcept {
    out.fill(0,48,96,16,Shade::Background);
    out.fill(0,48,96,1,Shade::Ink); out.fill(0,63,96,1,Shade::Ink);
    out.fill(0,48,1,16,Shade::Ink); out.fill(95,48,1,16,Shade::Ink);
    center(out,b.empty()?53:50,a); if(!b.empty()) center(out,57,b);
}
void hp(Framebuffer& out,int x,int y,int n) noexcept {
    for(int i=0;i<4;++i) drawUiIcon(out,i<n?UiIcon::BattleHpFull:UiIcon::BattleHpEmpty,x+i*8,y);
}
void scaleHalf(Framebuffer& out,SpriteView sprite,int x,int y) noexcept {
    if(!sprite.valid()) return;
    for(int row=0;row<sprite.height/2;++row)
        for(int col=0;col<sprite.width/2;++col)
            out.put(x+col,y+row,sprite.pixels[static_cast<std::size_t>(row*2*sprite.width+col*2)]);
}
std::string_view outcomeLabel(BattleOutcome value) noexcept {
    switch(value) {
    case BattleOutcome::Hit:return "HIT!"; case BattleOutcome::Critical:return "CRITICAL HIT!";
    case BattleOutcome::Dodged:return "DODGED!";
    case BattleOutcome::Counter:return "COUNTERATTACK!";
    case BattleOutcome::Stare:return "STAREDOWN";
    case BattleOutcome::Fled:return "IT GOT AWAY!";
    case BattleOutcome::Fainted:return "IT FAINTED!";
    case BattleOutcome::Defeated:return "YOUR POKEMON LOST!";
    case BattleOutcome::Caught:return "CAUGHT!";
    default:return "";
    }
}
}
void drawEncounterIcon(Framebuffer& out,int x,int y,const Encounter& e) noexcept {
    if (!e.species) return;
    drawUiIcon(out,UiIcon::EncounterFallback,x,y);
}
void drawRadar(Framebuffer& out,const RadarGame& game) noexcept {
    out.clear();
    constexpr int xs[4]={8,16,56,64};
    for(int i=0;i<4;++i) {
        const int x=xs[i], y=(i%2)*24;
        drawUiIcon(out,UiIcon::RadarGrass,x,y);
        if(i==game.cursor() && game.phase()!=RadarPhase::Escaped) drawUiIcon(out,UiIcon::NavRight,x-7,y+15);
        if(i==game.visiblePatch()) {
            const auto indicator=game.round()<2?UiIcon::RadarOne:game.round()==2?UiIcon::RadarTwo:UiIcon::RadarThree;
            drawUiIcon(out,indicator,x+12,y);
        }
    }
    switch(game.phase()) {
    case RadarPhase::Reveal: message(out,"SOMETHING MOVED!"); break;
    case RadarPhase::Escaped: message(out,"IT GOT AWAY!"); break;
    default: message(out,"SEARCHING..."); break;
    }
}
void drawBattle(Framebuffer& out,const BattleGame& game,SpriteView player,
                const CaptureInventory& inventory,SpriteView playerSmall,
                const std::array<SpriteView,3>& wild,const SessionEncounters& entries) noexcept {
    out.clear();
    if(game.phase()==BattlePhase::Replace) {
        center(out,1,"REPLACE POKEMON?");
        center(out,10,game.opponent().name);
        for(int i=0;i<3;++i) {
            const auto group=encounterIndex(entries,inventory.slots()[i]);
            if(group>=0 && wild[group].valid()) out.blit(wild[group],i*32,20);
            else drawEncounterIcon(out,i*32,20,inventory.slots()[i]);
            if(i==game.replacementSlot()) drawUiIcon(out,UiIcon::BattleReplace,i*32+8,43);
        }
        message(out,inventory.slots()[game.replacementSlot()].name,"CONFIRM OR LEFT");
        return;
    }
    hp(out,56,0,game.playerHp());
    hp(out,8,24,game.opponentHp());
    if(playerSmall.valid()) out.blit(playerSmall,56,5);
    else scaleHalf(out,player,56,5);
    if(game.phase()!=BattlePhase::Shake && game.phase()!=BattlePhase::Caught &&
       game.phase()!=BattlePhase::Escaped) {
        const int group=encounterIndex(entries,game.opponent());
        if(group>=0 && wild[group].valid()) out.blit(wild[group],8,28);
        else drawEncounterIcon(out,8,28,game.opponent());
    }
    switch(game.phase()) {
    case BattlePhase::Encounter: message(out,game.opponent().name,"APPEARED!"); break;
    case BattlePhase::Choose: message(out,outcomeLabel(game.outcome()),"ATK  CATCH  EVADE"); break;
    case BattlePhase::Action: message(out,outcomeLabel(game.outcome())); break;
    case BattlePhase::Shake: case BattlePhase::Caught:
        drawUiIcon(out,UiIcon::BattleBall,19,33);
        if(game.phase()==BattlePhase::Caught) message(out,game.opponent().name,"CAUGHT!");
        else {
            char s[16]{}; std::snprintf(s,sizeof(s),"SHAKES: %d",game.shakes());
            message(out,"CATCHING...",s);
        }
        break;
    case BattlePhase::Lost: {
        char s[24]{}; std::snprintf(s,sizeof(s),"LOST %lu W",static_cast<unsigned long>(game.wattsLost()));
        message(out,"YOUR POKEMON LOST!",s); break;
    }
    case BattlePhase::Escaped: message(out,outcomeLabel(game.outcome())); break;
    default: break;
    }
}
}
