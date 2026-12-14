#include "pwx/walker.hpp"
#include "pwx/ui_theme.hpp"
#include "pwx/hgss/routes.hpp"
#include "local_profile.hpp"
#include <cstdlib>
#include <iostream>
namespace {
void check(bool ok,const char* message) {if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
class Sequence final:public pwx::RandomSource {
public:
    std::uint32_t value=0;
    unsigned draws=0;
    std::uint32_t next() noexcept override {++draws;return value;}
};
using namespace pwx;
void wake(WalkerGame& game) {
    game.tick(kInputDisplayMs,false); game.tick(kWakeHoldMs,true);
    check(game.awake(),"wake");
}
void finish(WalkerGame& game,int count) {
    for(int i=0;i<count;++i) game.press(Button::Confirm);
    check(game.screen()==Screen::Home,"social terminal returns home");
}
}
int main() {
    using namespace pwx;
    const auto& course=*hgss::course(0);
    auto entries=hgss::selectEncounters(course,0);
    SessionView session{demoSprites(),course.route(),entries,"TEST",entries[0],true,90};
    auto eligible=[&](WalkerGame& game,unsigned steps){
        game.observeTime({0,0,0,1});game.observeTime({0,1,0,1});game.addSteps(steps);wake(game);
    };
    constexpr const char* feelingNames[]={"item","watts-50","watts-20","watts-10","bored","reserved","join"};
    std::string feelingJson="{\"schema\":1,\"icons\":{";
    for(std::size_t i=0;i<7;++i) {
        if(i) feelingJson+=',';
        std::string pixels(24*16,'0');
        pixels[i]='3';pixels.back()='2';
        feelingJson+="\"feeling."+std::string(feelingNames[i])+"\":\""+pixels+"\"";
    }
    std::string themeError;
    auto feelings=parseUiTheme(feelingJson+"}}",themeError);
    check(static_cast<bool>(feelings),"seven native-size feeling themes parse");
    auto verifyFeeling=[&](WalkerGame& game,int index){
        Framebuffer screen; screen.setUiTheme(feelings.get()); game.draw(screen);
        for(int x=0;x<24;++x)
            check(screen.at(4+x,4)==(x==index?Shade::Ink:Shade::Background),"home draws the correct event-specific bubble at (4,4)");
        check(screen.at(27,19)==(index>=0?Shade::Mid:Shade::Background),"home bubble has exact original 24x16 dimensions");
    };
    WalkerGame idle(session);
    verifyFeeling(idle,-1);
    Framebuffer idleDefault;idle.draw(idleDefault);
    check(idleDefault.at(6,5)==Shade::Background,"no permanent placeholder clock on idle home");
    Sequence rng;
    WalkerGame item(session,{},&rng); eligible(item,500);
    check(item.socialOffer()==SocialEvent::Item && rng.draws==1,"priority item at friendship 90 and 500 steps");
    verifyFeeling(item,0);
    item.press(Button::Left);
    check(item.screen()==Screen::Social && item.socialItem()==course.items[8].id &&
          item.inventory().count()==1 && item.companionState().socialSeconds==0,"any button accepts exact item tier");
    check(rng.draws==1,"item no variant RNG");
    check(item.diary().entries[2].action==DiaryAction::FollowerItem && item.diary().entries[2].item==item.socialItem(),"social gift diary");
    item.press(Button::Right); check(item.socialPage()==0,"only center advances");
    finish(item,3);wake(item);
    check(item.socialOffer()==SocialEvent::None && rng.draws==2,"cooldown and gate draw before eligibility");

    WalkerGame miss(session,{},&rng);rng.value=40;eligible(miss,500);
    check(miss.socialOffer()==SocialEvent::None,"40 misses exclusive gate");
    rng.value=0;
    WalkerGame expiry(session,{},&rng);eligible(expiry,500);
    expiry.tick(kSocialOfferMs-1);check(expiry.socialOffer()==SocialEvent::Item,"offer still live");
    expiry.tick(1);check(expiry.socialOffer()==SocialEvent::None && expiry.inventory().count()==0,"expired offer no reward");
    verifyFeeling(expiry,-1);
    expiry.press(Button::Left);check(expiry.screen()==Screen::Menu,"expired input navigates");

    session.friendship=80;WalkerGame high(session,{},&rng);eligible(high,250);
    check(high.socialOffer()==SocialEvent::Watts50,"friendship 80 at 250 steps");
    verifyFeeling(high,1);
    const auto oldWatts=high.walkState().watts;
    high.press(Button::Right);check(high.walkState().watts==oldWatts+50,"50 watt reward settled");
    check(high.diary().entries[2].action==DiaryAction::FollowerWatts50,"watts diary");finish(high,3);
    session.friendship=79;WalkerGame middle(session,{},&rng);eligible(middle,250);
    check(middle.socialOffer()==SocialEvent::Watts20,"20 watt fallback");
    verifyFeeling(middle,2);
    middle.press(Button::Confirm);check(middle.walkState().watts==32,"20 watt reward");finish(middle,3);
    WalkerGame low(session,{},&rng);eligible(low,100);
    check(low.socialOffer()==SocialEvent::Watts10,"100 steps for 10 watts");
    verifyFeeling(low,3);
    low.press(Button::Confirm);check(low.walkState().watts==15,"10 watt reward");finish(low,3);
    WalkerGame bored(session,{},&rng);eligible(bored,50);
    check(bored.socialOffer()==SocialEvent::Bored,"60 minutes and 50 steps boredom");
    verifyFeeling(bored,4);
    bored.press(Button::Confirm);finish(bored,1);
    WalkerGame between(session,{},&rng);eligible(between,51);
    check(between.socialOffer()==SocialEvent::None,"51..99 steps no event");

    WalkerGame pending(session,{},&rng);pending.observeTime({0,0,0});pending.observeTime({0,1,0});
    pending.addSteps(250);pending.press(Button::Left);wake(pending);
    check(pending.screen()==Screen::Menu && pending.socialOffer()==SocialEvent::None,"wake off home defers check");
    pending.press(Button::Right);pending.tick(1);
    check(pending.screen()==Screen::Home && pending.socialOffer()==SocialEvent::Watts20,"deferred offer on home");

    // No Sleep changes only the LCD, not access to follower offers.
    // No background or render-loop RNG rolls: a virtual wake requires
    // resuming after inactivity or the next deliberate button press.
    Sequence keepAwakeRng;
    WalkerGame noSleep(session,{},&keepAwakeRng);
    check(noSleep.setDemoNoSleep(true),"enable no sleep");
    noSleep.observeTime({0,0,0});noSleep.observeTime({0,1,0});noSleep.addSteps(250);
    noSleep.tick(kWakeDisplayMs*3);
    check(noSleep.awake() && noSleep.socialOffer()==SocialEvent::None &&
          keepAwakeRng.draws==0,"unattended no sleep does not reroll offers");
    noSleep.press(Button::Confirm);
    check(noSleep.screen()==Screen::Home && noSleep.socialOffer()==SocialEvent::Watts20 &&
          keepAwakeRng.draws==1,"first post-idle input offers rather than instantly accepting");
    verifyFeeling(noSleep,2);
    auto balance=noSleep.walkState().watts;
    noSleep.press(Button::Confirm);
    check(noSleep.walkState().watts==balance+20,"second input accepts exactly one reward");

    WalkerGame resumed(session,{},&keepAwakeRng);
    resumed.setDemoNoSleep(true);
    resumed.observeTime({0,0,0});resumed.observeTime({0,1,0});resumed.addSteps(250);
    const auto drawsBefore=keepAwakeRng.draws;
    resumed.resumeNoSleep(kWakeDisplayMs-1);
    check(resumed.socialOffer()==SocialEvent::None && keepAwakeRng.draws==drawsBefore,
          "short foreground absence does not reroll");
    resumed.resumeNoSleep(1);
    check(resumed.socialOffer()==SocialEvent::Watts20 && keepAwakeRng.draws==drawsBefore+1,
          "no sleep foreground return checks an offer after logical sleep");
    resumed.resumeNoSleep(0);
    check(resumed.socialOffer()==SocialEvent::Watts20 && keepAwakeRng.draws==drawsBefore+1,
          "repeated immediate resume does not reroll");
    verifyFeeling(resumed,2);

    // Full inventory falls back to watts. Clock carries seconds and rejects
    // duplicate/backward time, including a profile restart.
    session.friendship=100;WalkerGame full(session);
    auto checkpoint=*full.checkpoint();
    checkpoint.items={course.items[0].id,course.items[1].id,course.items[2].id};
    check(full.restore(checkpoint),"restore full inventory");
    full.observeTime({0,0,0,1}); full.observeTime({0,1,0,0});
    check(full.companionState().socialSeconds==3599,"exact seconds");
    full.observeTime({0,0,59,59});full.observeTime({0,1,0,0});
    check(full.companionState().socialSeconds==3599,"backward clock no duplicate");
    full.observeTime({0,1,0,1});full.addSteps(500);full.seedRandom(2);
    // Seed 2 yields 73, choose an RNG state that passes.
    for(unsigned seed=0;;++seed) {WalkerRandom r(seed);if(r.next()%100<40){full.seedRandom(seed);break;}}
    wake(full); check(full.socialOffer()==SocialEvent::Watts50,"full items fallback");
    full.press(Button::Confirm);auto settled=*full.checkpoint();
    pwx::platform::LocalProfile profile;profile.walker=settled;profile.sessionFingerprint=1;
    auto restored=pwx::platform::decodeProfile(pwx::platform::encodeProfile(profile));
    check(restored && restored->walker.companion.lastSecond==settled.companion.lastSecond &&
        restored->walker.walk.latestTime->second==1 && restored->walker.companion.socialSeconds==0,"seconds persisted");
    WalkerGame reload(session);check(reload.restore(restored->walker) && reload.walkState().watts==75 &&
        reload.screen()==Screen::Home,"accepted reward survives restart");
    reload.observeTime({0,2,0,1});check(reload.companionState().socialSeconds==3600 &&
        reload.companionState().companionSeconds==7200,"offline elapsed counted once");
    auto malformed=*reload.checkpoint();malformed.companion.socialSeconds=3601;
    check(!reload.restore(malformed),"malformed timer rejected");

    // Empty walker keeps group C and route content, joins exactly at 300.
    session.walkingPokemon=false;session.companion={};
    WalkerGame empty(session,{},&rng);empty.addSteps(299);wake(empty);
    check(empty.socialOffer()==SocialEvent::None,"299 steps no join");
    empty.addSteps(1);wake(empty);
    check(empty.socialOffer()==SocialEvent::Join,"300 steps join without cooldown");
    verifyFeeling(empty,6);
    empty.press(Button::Left);
    check(empty.walkingPokemon() && empty.companionState().generated && empty.friendship()==70 &&
        sameEncounter(empty.companion(),entries[2]) && empty.walkState().hourlySteps==0 &&
        empty.walkState().steps==300,"generated group C, no lost daily steps");
    check(empty.diary().entries[0].action==DiaryAction::GeneratedCompanion && empty.diary().entries[0].generated && empty.diary().entries[0].hourSteps==0,"join diary uses generated identity");finish(empty,2);
    WalkerGame savedJoin(session);savedJoin.addSteps(300);
    for(unsigned seed=0;;++seed) {WalkerRandom r(seed);if(r.next()%100<40){savedJoin.seedRandom(seed);break;}}
    wake(savedJoin);savedJoin.press(Button::Confirm);
    profile.walker=*savedJoin.checkpoint();restored=pwx::platform::decodeProfile(pwx::platform::encodeProfile(profile));
    WalkerGame joined(session);
    check(restored && joined.restore(restored->walker) && joined.companionState().generated &&
        sameEncounter(joined.companion(),entries[2]),"generated companion persists");
    joined.press(Button::Right);joined.press(Button::Confirm);
    check(joined.screen()==Screen::Radar,"joined can use radar");

    // Motion is the same across different tick batching, starts at x32 and
    // changes to 32x24 art, then returns to large idle when no steps arrive.
    session.walkingPokemon=true;session.companion=entries[0];
    WalkerGame moving(session),split(session);
    moving.addSteps(1);split.addSteps(1);moving.tick(5250);
    for(int i=0;i<525;++i) split.tick(10);
    check(moving.homePokemonSmall() && moving.homePokemonX()==92 &&
          split.homePokemonX()==moving.homePokemonX() && split.homePokemonSmall(),"small sprite entry deterministic");
    Framebuffer out;moving.draw(out);moving.draw(out);
    check(moving.homePokemonX()==92,"draw does not advance motion");
    moving.tick(30000);
    check(!moving.homePokemonSmall() && moving.homePokemonX()==32,"returns to idle after motion stops");
    std::array<Shade,32*24> asymmetric{};
    asymmetric.fill(Shade::Transparent);asymmetric[2*32]=Shade::Ink;
    session.sprites.small={SpriteView{32,24,asymmetric.data(),asymmetric.size()},SpriteView{32,24,asymmetric.data(),asymmetric.size()}};
    WalkerGame mirror(session);mirror.addSteps(1);mirror.tick(20250);mirror.draw(out);
    check(mirror.homePokemonX()==32 && mirror.homePokemonSmall() && out.at(63,26)==Shade::Ink &&
          out.at(32,26)==Shade::Background,"right-moving small art mirrors");
    session.companion.fixedFacing=true;
    WalkerGame fixed(session);fixed.addSteps(1);fixed.tick(20250);fixed.draw(out);
    check(out.at(32,26)==Shade::Ink && out.at(63,26)==Shade::Background,"fixed-facing art never mirrors");
    std::cout<<"Follower offers, generated companion, offline timers and home motion passed\n";
}
