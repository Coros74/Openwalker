#include "pwx/walker.hpp"
#include "pwx/radar_view.hpp"
#include "pwx/hgss/routes.hpp"
#include <cstdlib>
#include <iostream>
#include <vector>
namespace {
void check(bool yes,const char* reason) { if(!yes) { std::cerr<<"FAIL: "<<reason<<'\n'; std::exit(1); } }
class Sequence final : public pwx::RandomSource {
public:
    Sequence(std::initializer_list<std::uint32_t> v):values(v){}
    std::uint32_t next() noexcept override {
        check(index<values.size(),"unexpected RNG draw");
        return values[index++];
    }
    std::vector<std::uint32_t> values;
    std::size_t index=0;
};
}
int main() {
    using namespace pwx;
    const auto entries=hgss::refreshingFieldEncounters(0);
    auto favored=hgss::refreshingFieldEncounters(0,255,6);
    check(validEncounters(entries),"valid three-session encounter records");
    for(int i=0;i<3;++i) {
        check(entries[i].species==hgss::refreshingFieldPairs()[2*i].species ||
              entries[i].species==hgss::refreshingFieldPairs()[2*i+1].species,"one per pair");
        check(favored[i].species==entries[i].species &&
              favored[i].minimumSteps==entries[i].minimumSteps*75/100,"type modifier without reroll");
    }
    Sequence gates{0,0,0,99};
    check(chooseEncounter(entries,0,gates)==2,"step gate C");
    check(chooseEncounter(entries,500,gates)==1,"step gate B");
    check(chooseEncounter(entries,3000,gates)==0,"step gate A");
    check(chooseEncounter(entries,3000,gates)==2 && gates.index==4,"shared roll and fallback");

    RadarGame radar;
    WalkState walk;
    Sequence r{0,0,64,0,96};
    check(radar.begin(walk,entries,false,r)==RadarStart::NotEnoughWatts,"watt error first even without companion");
    check(radar.begin(walk,{},true,r)==RadarStart::NotEnoughWatts && r.index==0,"no fee or draw on admission failure");
    walk.watts=10;
    check(radar.begin(walk,entries,false,r)==RadarStart::NoPokemon && walk.watts==10,"no walking Pokemon, no fee");
    check(radar.begin(walk,{},true,r)==RadarStart::NoRoute && walk.watts==10,"missing route, no fee");
    walk.steps=500; walk.watts=15;
    check(radar.begin(walk,entries,true,r)==RadarStart::Started && walk.watts==5 &&
          radar.group()==1 && radar.rounds()==2,"one fee and B requires two correct patches");
    check(radar.visiblePatch()==-1 && radar.cursor()==0,"hidden initial patch");
    radar.press(Button::Confirm);
    check(radar.phase()==RadarPhase::Searching,"wrong initial guess may retry");
    radar.tick(156,r); check(radar.visiblePatch()==-1,"five poll delay");
    radar.tick(1,r); check(radar.visiblePatch()==2,"visible after five polls");
    radar.press(Button::Left); radar.press(Button::Left);
    check(radar.cursor()==2,"cursor wraps");
    radar.press(Button::Confirm); check(radar.phase()==RadarPhase::Reveal,"correct guess");
    radar.tick(499,r); check(radar.phase()==RadarPhase::Reveal,"16 polls for reveal");
    radar.tick(1,r); check(radar.phase()==RadarPhase::Searching && radar.round()==1 &&
                           radar.visiblePatch()==-1,"next round hidden");
    radar.tick(500,r); check(radar.visiblePatch()==3,"next random patch");
    radar.press(Button::Confirm);
    check(radar.phase()==RadarPhase::Escaped,"wrong later guess ends radar");
    radar.press(Button::Left); check(radar.phase()==RadarPhase::Complete,"ack ends search");
    Sequence timeout{0,0,0};
    walk.watts=10; walk.steps=0;
    radar.begin(walk,entries,true,timeout);
    radar.tick(2156,timeout); check(radar.phase()==RadarPhase::Searching,"first response window lasts 64 polls");
    radar.tick(1,timeout); check(radar.phase()==RadarPhase::Escaped,"timeout at exact boundary");
    Sequence win{0,0,32};
    walk.watts=10;
    radar.begin(walk,entries,true,win);
    radar.press(Button::Right); radar.press(Button::Confirm);
    radar.tick(500,win);
    check(radar.phase()==RadarPhase::Battle && radar.encounter().species==entries[2].species,"hidden confirm and battle transition");

    for(unsigned rounds=1;rounds<=4;++rounds) {
        RadarGame search;
        WalkState funded;
        funded.watts=10;
        funded.steps=rounds<=2?0:3000;
        Sequence rng{0,rounds%2?0u:8u,0,0,32,0,64,0,96};
        check(search.begin(funded,entries,true,rng)==RadarStart::Started &&
              search.rounds()==static_cast<int>(rounds),"hardware permits each of one to four rounds");
        search.tick(157,rng);
        for(unsigned round=0;round<rounds;++round) {
            check(search.visiblePatch()==static_cast<int>(round),"active patch visible in round");
            if(round)search.press(Button::Right);
            search.press(Button::Confirm);
            search.tick(500,rng);
            if(round+1<rounds) {
                check(search.phase()==RadarPhase::Searching && search.visiblePatch()==-1,
                    "intermediate reveal pauses and opens another search");
                search.tick(500,rng);
            }
        }
        check(search.phase()==RadarPhase::Battle && funded.watts==0 &&
              rng.index==3+2*(rounds-1),"final reveal only starts battle; one fee and exact RNG draws");
    }

    BattleGame battle; CaptureInventory captured;
    const auto opponent=entries[2];
    auto open=[&](Sequence& random){battle.begin(opponent);battle.press(Button::Confirm,walk,captured,random);};
    {
        BattleGame animation;
        WalkState funds;
        CaptureInventory bag;
        Sequence rng{800,0,0,0,0};
        animation.begin(opponent);
        animation.press(Button::Confirm,funds,bag,rng);
        animation.press(Button::Left,funds,bag,rng);
        Framebuffer first,moving;
        const auto sprites=demoSprites();
        drawBattle(first,animation,sprites.pokemon[0],bag,sprites.small[0]);
        animation.tick(250,funds,rng);
        drawBattle(moving,animation,sprites.pokemon[0],bag,sprites.small[0]);
        check(first.pixels()!=moving.pixels() && rng.index==1 && animation.playerHp()==4 &&
              animation.opponentHp()==4,"attack animation changes render without extra rolls or HP changes");
        animation.tick(750,funds,rng);
        animation.press(Button::Confirm,funds,bag,rng);
        drawBattle(first,animation,sprites.pokemon[0],bag,sprites.small[0]);
        animation.tick(250,funds,rng);
        drawBattle(moving,animation,sprites.pokemon[0],bag,sprites.small[0]);
        check(first.pixels()!=moving.pixels() && rng.index==2 && animation.shakes()==0,
              "throw animation arcs before the first capture roll");
        animation.tick(2000,funds,rng);
        check(animation.phase()==BattlePhase::Caught && rng.index==5,"same three capture checks");
    }
    Sequence fight{80u*8,0,20u*8,60u*8};
    open(fight);
    battle.press(Button::Left,walk,captured,fight); battle.tick(1000,walk,fight);
    check(battle.playerHp()==3 && battle.opponentHp()==3 && battle.outcome()==BattleOutcome::Hit,"ordinary hit and enemy response");
    battle.press(Button::Left,walk,captured,fight); battle.tick(1000,walk,fight);
    check(battle.playerHp()==2 && battle.opponentHp()==1 && battle.outcome()==BattleOutcome::Critical,"critical and reply");
    battle.press(Button::Right,walk,captured,fight); battle.tick(1000,walk,fight);
    check(battle.outcome()==BattleOutcome::Stare && battle.playerHp()==2 && battle.opponentHp()==1,"stare after critical");
    battle.press(Button::Right,walk,captured,fight); battle.tick(1000,walk,fight);
    check(battle.outcome()==BattleOutcome::Stare,"stare row changes probability");

    Sequence counter{99u*8,99u*8,99u*8,99u*8};
    open(counter);
    for(int i=0;i<4;++i){battle.press(Button::Right,walk,captured,counter);battle.tick(1000,walk,counter);}
    check(battle.phase()==BattlePhase::Escaped && battle.outcome()==BattleOutcome::Fainted &&
          battle.playerHp()==4 && battle.opponentHp()==0,"counter avoids damage, cannot catch fainted opponent");

    Sequence loss{30u*8,30u*8,30u*8,30u*8};
    open(loss); walk.watts=6;
    for(int i=0;i<4;++i){battle.press(Button::Left,walk,captured,loss);battle.tick(1000,walk,loss);}
    check(battle.phase()==BattlePhase::Lost && battle.playerHp()==0 && walk.watts==0 && battle.wattsLost()==6,"defeat loss bounded by watts");

    Sequence flee{0};
    open(flee); battle.press(Button::Right,walk,captured,flee); battle.tick(1000,walk,flee);
    check(battle.phase()==BattlePhase::Escaped && battle.outcome()==BattleOutcome::Fled,"evading can cause escape");

    Sequence failed{0,55u*8,56u*8};
    open(failed); battle.press(Button::Confirm,walk,captured,failed);
    battle.tick(1500,walk,failed);
    check(battle.phase()==BattlePhase::Escaped && battle.shakes()==1 && captured.count()==0,"capture threshold exclusive, fail flees");

    for(int i=0;i<4;++i) {
        Sequence success{99u*8,55u*8,55u*8,55u*8};
        open(success); battle.press(Button::Confirm,walk,captured,success);
        battle.tick(2250,walk,success);
        check(battle.phase()==BattlePhase::Caught && battle.shakes()==3,"all three shakes pass");
        battle.press(Button::Confirm,walk,captured,success);
        if(i<3) check(battle.phase()==BattlePhase::Complete && captured.count()==static_cast<unsigned>(i+1),"store capture exactly once");
        else {
            check(battle.phase()==BattlePhase::Replace && battle.replacementSlot()==1,"fourth capture replacement");
            battle.press(Button::Left,walk,captured,success); battle.press(Button::Left,walk,captured,success);
            check(battle.phase()==BattlePhase::Complete && captured.count()==3,"decline fourth capture");
        }
    }
    Sequence replace{0,0,0,0};
    battle.begin(entries[0]); battle.press(Button::Confirm,walk,captured,replace);
    battle.press(Button::Confirm,walk,captured,replace); battle.tick(2250,walk,replace);
    battle.press(Button::Confirm,walk,captured,replace);
    battle.press(Button::Right,walk,captured,replace); battle.press(Button::Right,walk,captured,replace);
    battle.press(Button::Confirm,walk,captured,replace);
    check(captured.slots()[2].species==entries[0].species && captured.slots()[0].species==opponent.species,"replace only selected slot");

    Sequence integrated{0,0,0,0,0,0,0};
    WalkState initial; initial.watts=10;
    auto demoEntries=entries;
    demoEntries[2]=hgss::refreshingFieldPairs()[4]; // Pidgey, always group C
    check(demoEntries[2].species==16,"Pidgey test encounter");
    SessionView demo{demoSprites(),hgss::refreshingField(),demoEntries};
    demo.companion={1,"BULBASAUR",5};
    WalkerGame game(demo,initial,&integrated);
    auto art=demo.sprites;
    std::array<std::array<std::array<Shade,32*24>,2>,3> imported{};
    for(unsigned group=0;group<3;++group)for(unsigned frame=0;frame<2;++frame){
        auto& pixels=imported[group][frame];
        // Deliberately artificial distinct colors; no extracted graphics.
        pixels.fill(static_cast<Shade>(group==2?(frame==0?1:2):group+2));
        art.wildSmall[group][frame]={32,24,pixels.data(),pixels.size()};
    }
    check(game.setDemoEncounterArt(art),"install only actual selected encounter artwork");
    game.press(Button::Right); game.press(Button::Confirm);
    check(game.screen()==Screen::Radar && game.walkState().watts==0,"radar opened through menu");
    Framebuffer fb; game.draw(fb);
    game.press(Button::Confirm); game.tick(500);
    check(game.screen()==Screen::Battle && game.battleIntroActive(),"battle entrance automatically opens");
    const auto rngBefore=integrated.index;
    game.draw(fb);
    check(fb.at(0,0)==Shade::Ink && fb.at(95,7)==Shade::Ink && fb.at(95,56)==Shade::Ink &&
        fb.at(0,8)==Shade::Background,"first 8-pixel curtain bars");
    game.press(Button::Confirm);game.press(Button::Left);
    check(game.battle().phase()==BattlePhase::Encounter && integrated.index==rngBefore,"entrance ignores gameplay input");
    game.tick(250);game.draw(fb);
    check(fb.at(0,15)==Shade::Ink && fb.at(0,16)==Shade::Background,"curtain advances in 8-pixel steps");
    game.tick(500);game.draw(fb);
    for(auto shade:fb.pixels())check(shade==Shade::Ink,"fully closed LCD");
    game.tick(250);game.draw(fb);
    check(fb.at(0,23)==Shade::Ink && fb.at(0,24)==Shade::Background,"opening curtain reveals battle");
    game.tick(750);game.draw(fb);
    check(fb.at(0,0)==Shade::Background && fb.at(0,63)==Shade::Background &&
        fb.at(8,27)==Shade::Background,"player appears before opponent HP");
    game.tick(750);game.draw(fb);
    check(game.battleIntroActive() && fb.at(0,32)==Shade::Background,"wild entrance precedes name panel");
    game.tick(749);game.press(Button::Confirm);
    check(game.battleIntroActive() && game.battle().phase()==BattlePhase::Encounter,"last animation millisecond does not accept action");
    game.tick(1);game.draw(fb);
    check(!game.battleIntroActive() && fb.at(0,32)==Shade::Ink && integrated.index==rngBefore,
        "ready encounter message appears with no extra RNG draws");
    auto pidgeyShade=imported[2][game.pokemonFrame()][0];
    for(int y=0;y<24;++y)for(int x=8;x<40;++x)
        check(fb.at(x,y)==pidgeyShade,"Pidgey battle uses group C's imported frame");
    game.press(Button::Confirm); game.press(Button::Confirm); game.tick(2250); game.draw(fb);
    game.press(Button::Confirm);
    check(game.screen()==Screen::Home && game.captures().count()==1 && game.inventory().count()==0,"capture separate from items");
    game.press(Button::Left); game.press(Button::Left); game.press(Button::Confirm);
    game.press(Button::Right); game.draw(fb);
    check(game.screen()==Screen::Inventory && game.inventoryPage()==1 &&
          game.captures().slots()[0].species==16,"captured Pidgey view");
    pidgeyShade=imported[2][game.pokemonFrame()][0];
    for(int y=24;y<48;++y)for(int x=60;x<92;++x)
        check(fb.at(x,y)==pidgeyShade,"caught Pidgey uses same imported identity frame");
    // A previous save with a caught Pidgey can display new artwork after
    // loading it. The original species, RNG, balance and reward slots do
    // not change, and a bound session cannot accept local demo overrides.
    WalkerCheckpoint retained;
    retained.walk.addSteps(80);
    retained.rng=42;
    retained.captures[0]=2;
    WalkerGame restored(demo);
    check(restored.restore(retained),"restore prior Pidgey catch");
    const auto before=restored.checkpoint();
    check(restored.setDemoEncounterArt(art),"apply art to already-caught Pidgey");
    const auto after=restored.checkpoint();
    check(before && after && before->captures==after->captures && before->rng==after->rng &&
          before->items==after->items && before->walk.steps==after->walk.steps &&
          before->walk.watts==after->walk.watts,"art leaves profile and RNG unchanged");
    restored.press(Button::Left);restored.press(Button::Left);restored.press(Button::Confirm);
    restored.press(Button::Right);restored.draw(fb);
    check(restored.screen()==Screen::Inventory && fb.at(60,24)==imported[2][restored.pokemonFrame()][0],
          "prior catch immediately displays imported Pidgey frame");
    auto locked=demo;locked.transferLocked=true;
    WalkerGame bound(locked);
    check(!bound.setDemoEncounterArt(art),"active linked walk preserves pinned art");
    std::cout<<"All Radar, battle and encounter tests passed\n";
}
