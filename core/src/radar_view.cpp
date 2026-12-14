#include "pwx/radar_view.hpp"
#include "pwx/ui_theme.hpp"
#include <cstdio>
#include <algorithm>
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
    for(int i=0;i<n;++i) drawUiIcon(out,UiIcon::BattleHpNative,x+i*8,y);
}
void scaleHalf(Framebuffer& out,SpriteView sprite,int x,int y) noexcept {
    if(!sprite.valid()) return;
    for(int row=0;row<sprite.height/2;++row)
        for(int col=0;col<sprite.width/2;++col)
            out.put(x+col,y+row,sprite.pixels[static_cast<std::size_t>(row*2*sprite.width+col*2)]);
}
void opponentArt(Framebuffer& out,SpriteView sprite,int x,int y,bool fixedFacing) noexcept {
    if(!sprite.valid())return;
    for(int row=0;row<sprite.height;++row)for(int col=0;col<sprite.width;++col)
        out.put(x+col,y+row,sprite.pixels[static_cast<std::size_t>(row*sprite.width+(fixedFacing?col:sprite.width-1-col))]);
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
void drawRadar(Framebuffer& out,const RadarGame& game,int frame) noexcept {
    out.clear();
    constexpr int xs[4]={8,16,56,64};
    for(int i=0;i<4;++i) {
        const int x=xs[i], y=(i%2)*24;
        drawUiIcon(out,UiIcon::RadarGrass,x,y);
        if(i==game.cursor() && game.phase()!=RadarPhase::Escaped)
            drawUiIcon(out,frame==0?UiIcon::CursorRightFilled:UiIcon::CursorRightInset,x-8,y+8);
        if(i==game.visiblePatch()) {
            const auto indicator=game.phase()==RadarPhase::Reveal?UiIcon::RadarReveal:
                game.round()<2?UiIcon::RadarOneFull:game.round()==2?UiIcon::RadarTwoFull:UiIcon::RadarThreeFull;
            drawUiIcon(out,indicator,x+16,y);
        }
    }
    switch(game.phase()) {
    case RadarPhase::Reveal:case RadarPhase::Battle: drawLcdMessagePanel(out,48,UiIcon::MessageRadarResponse);break;
    case RadarPhase::Escaped: drawLcdMessagePanel(out,48,UiIcon::MessageRadarEscape);break;
    default: drawLcdMessagePanel(out,48,UiIcon::MessageRadarSearch);break;
    }
}
void drawBattleIntro(Framebuffer& out,const RadarGame& radar,const BattleGame& battle,
    std::uint32_t elapsedMs,int frame,SpriteView player,SpriteView playerSmall,
    const std::array<SpriteView,3>& wild,const SessionEncounters& entries) noexcept {
    int bands=0;
    if(elapsedMs<kBattleCurtainCloseMs) {
        // Previous grass scene closes in four full-width 8-pixel bands.
        drawRadar(out,radar,frame);
        bands=8*(1+static_cast<int>(elapsedMs/kBattleIntroFrameMs));
    } else {
        out.clear();
        hp(out,56,0,battle.playerHp());
        if(playerSmall.valid())out.blit(playerSmall,56,8);
        else scaleHalf(out,player,56,8);
        const auto openedFrame=(elapsedMs-kBattleCurtainCloseMs)/kBattleIntroFrameMs;
        if(openedFrame<3) bands=8*(3-static_cast<int>(openedFrame));
        if(elapsedMs>=kBattleOpponentEnterMs) {
            // Three quarter-second poses: partly off-screen, near edge, and
            // final battle position. HP/name wait for the entrance to end.
            constexpr std::array<int,3> positions{-16,-4,8};
            const auto step=std::min<std::size_t>((elapsedMs-kBattleOpponentEnterMs)/kBattleIntroFrameMs,2);
            const int x=positions[step];
            const int group=encounterIndex(entries,battle.opponent());
            if(group>=0 && wild[group].valid())opponentArt(out,wild[group],x,0,battle.opponent().fixedFacing);
            else drawEncounterIcon(out,x,0,battle.opponent());
        }
    }
    if(bands>0) {
        out.fill(0,0,96,bands,Shade::Ink);
        out.fill(0,64-bands,96,bands,Shade::Ink);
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
    const auto phase=game.phase();
    const auto elapsed=game.animationMs();
    int playerX=56,playerY=8,opponentX=8,opponentY=0;
    bool impact=false, critical=false;
    if(phase==BattlePhase::Action && game.outcome()!=BattleOutcome::Stare &&
            game.outcome()!=BattleOutcome::Fled) {
        // Hardware horizontal coordinates. Fit the two documented poses into
        // the existing one-second action window without changing input/HP timing.
        constexpr int playerTurn[][2]={{56,8},{56,8},{54,8},{52,8},{53,0},
                                      {54,0},{55,4},{56,8},{56,8}};
        constexpr int opponentTurn[][2]={{56,8},{56,8},{56,10},{56,12},{64,12},
                                        {64,11},{64,10},{60,9},{56,8}};
        const unsigned beat=(elapsed%500)*9/500;
        const bool counter=game.outcome()==BattleOutcome::Counter;
        const bool playerMoves=(elapsed<500)!=counter;
        const auto& pos=playerMoves?playerTurn[beat]:opponentTurn[beat];
        playerX=pos[0];opponentX=pos[1];
        impact=beat==4 && (playerMoves ? game.outcome()!=BattleOutcome::Dodged : !counter);
        critical=playerMoves && game.outcome()==BattleOutcome::Critical;
    }
    if(phase==BattlePhase::Escaped && elapsed<375){
        constexpr int departure[]{8,-4,-16};
        opponentX=departure[elapsed/125];
    }
    if(phase!=BattlePhase::Lost) {
        hp(out,56,0,game.playerHp());
        if(playerSmall.valid()) out.blit(playerSmall,playerX,playerY);
        else scaleHalf(out,player,playerX,playerY);
    }
    const bool throwing=phase==BattlePhase::Shake && game.shakes()==0 && elapsed<375;
    const bool opponentVisible=(phase!=BattlePhase::Shake || throwing) &&
        phase!=BattlePhase::Caught && (phase!=BattlePhase::Escaped || elapsed<375);
    if(opponentVisible) {
        hp(out,8,24,game.opponentHp());
        const int group=encounterIndex(entries,game.opponent());
        if(group>=0 && wild[group].valid())
            opponentArt(out,wild[group],opponentX,opponentY,game.opponent().fixedFacing);
        else drawEncounterIcon(out,opponentX,opponentY,game.opponent());
    }
    if(impact)drawUiIcon(out,critical?UiIcon::BattleCriticalEffect:UiIcon::BattleHitEffect,40,0);
    switch(game.phase()) {
    case BattlePhase::Encounter:
        drawLcdPanel(out,32,game.opponent().name,true,false);
        drawLcdMessagePanel(out,48,UiIcon::MessageBattleEncounter,false,true);
        break;
    case BattlePhase::Choose:drawUiIcon(out,UiIcon::BattleActions,0,32);break;
    case BattlePhase::Action:
        switch(game.outcome()) {
        case BattleOutcome::Hit:case BattleOutcome::Counter:
            drawLcdMessagePanel(out,48,UiIcon::MessageBattleAttack);break;
        case BattleOutcome::Critical:
            drawLcdMessagePanel(out,32,UiIcon::MessageBattleCritical,true,false);
            drawLcdMessagePanel(out,48,UiIcon::MessageBattleHit,false,true);break;
        case BattleOutcome::Dodged:drawLcdMessagePanel(out,48,UiIcon::MessageBattleDodge);break;
        case BattleOutcome::Stare:drawLcdMessagePanel(out,48,UiIcon::MessageBattleStare);break;
        case BattleOutcome::Fled:drawLcdMessagePanel(out,48,UiIcon::MessageBattleEscape);break;
        default:drawLcdPanel(out,48,outcomeLabel(game.outcome()));break;
        }
        break;
    case BattlePhase::Shake:case BattlePhase::Caught:
        if(throwing){
            constexpr int heights[]{20,13,8,5,8,12};
            const auto pose=std::min<std::uint32_t>(5u,elapsed/62);
            drawUiIcon(out,UiIcon::CreatureFilled,44-int(pose)*4,heights[pose]);
        }else if(phase==BattlePhase::Shake && game.shakes()==0 && elapsed<500){
            drawUiIcon(out,UiIcon::BattleCloud,8,0);
        }else{
            constexpr int wobble[]{0,-2,0,2,0};
            const auto pose=std::min<std::uint32_t>(4u,elapsed/150);
            drawUiIcon(out,UiIcon::CreatureFilled,20+(phase==BattlePhase::Shake?wobble[pose]:0),12);
            if(phase==BattlePhase::Caught && elapsed<500){
                const int pose=static_cast<int>(elapsed/125);
                drawUiIcon(out,UiIcon::BattleStar,12-pose,10-pose*2);
                drawUiIcon(out,UiIcon::BattleStar,28+pose,12-pose*2);
            }
        }
        if(game.phase()==BattlePhase::Caught) {
            drawLcdPanel(out,32,game.opponent().name,true,false);
            drawLcdMessagePanel(out,48,UiIcon::MessageBattleCaught,false,true);
        } else drawLcdMessagePanel(out,48,UiIcon::MessageBattleThrow);
        break;
    case BattlePhase::Lost: {
        char s[24]{};std::snprintf(s,sizeof(s),"Lost %lu W",static_cast<unsigned long>(game.wattsLost()));
        drawLcdPanel(out,32,s,true,false);
        drawLcdMessagePanel(out,48,UiIcon::MessageBattleDefeat,false,true);break;
    }
    case BattlePhase::Escaped:
        if(game.outcome()==BattleOutcome::Fainted) drawLcdPanel(out,48,"It fainted!");
        else drawLcdMessagePanel(out,48,UiIcon::MessageBattleEscape);
        break;
    default: break;
    }
}
}
