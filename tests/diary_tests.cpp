#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include "local_profile.hpp"
#include <cstdlib>
#include <iostream>
#include <vector>
namespace {
using namespace pwx;
void check(bool ok,const char* message) {if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
class Sequence final:public RandomSource {
public:
    explicit Sequence(std::initializer_list<std::uint32_t> v):values(v){}
    std::uint32_t next() noexcept override {check(i<values.size(),"unexpected RNG draw");return values[i++];}
    std::vector<std::uint32_t> values;
    std::size_t i=0;
};
unsigned count(const WalkDiary& d,DiaryAction a) {
    unsigned n=0;for(const auto& e:d.entries) if(e.action==a) ++n;return n;
}
void openDowsing(WalkerGame& g) {
    g.press(Button::Right);g.press(Button::Right);g.press(Button::Confirm);
    check(g.screen()==Screen::Dowsing,"dowsing menu");
    g.press(Button::Confirm);g.tick(kDowsingRevealMs);g.press(Button::Confirm);
}
void openBattle(WalkerGame& g) {
    g.press(Button::Right);g.press(Button::Confirm);
    check(g.screen()==Screen::Radar,"radar menu");
    g.press(Button::Confirm);g.tick(500);check(g.screen()==Screen::Battle,"battle transition");
    g.tick(kBattleIntroMs);g.press(Button::Confirm);
}
void openTrainer(WalkerGame& g) {
    g.press(Button::Confirm);g.press(Button::Right);g.press(Button::Confirm);
    check(g.screen()==Screen::TrainerCard,"trainer menu");
}
}
int main() {
    using namespace pwx;
    using namespace pwx::platform;
    WalkDiary ring;
    DiaryEntry start;start.action=DiaryAction::WalkStarted;start.time=0;
    check(ring.append(start),"init start");
    DiaryEntry periodic;periodic.action=DiaryAction::PeriodicSteps;periodic.time=3600;
    for(unsigned i=1;i<kDiaryRingSlots;++i) check(ring.append(periodic),"fill empty periodic slots");
    check(ring.cursor==0 && !ring.append(periodic) && ring.cursor==0,"periodic blocked at occupied cursor");
    DiaryEntry gift;gift.action=DiaryAction::FollowerWatts10;
    check(ring.append(gift) && ring.entries[0].action==DiaryAction::WalkStarted &&
        ring.entries[1].action==DiaryAction::FollowerWatts10 && ring.cursor==2 &&
        ring.entries[23].action==DiaryAction::Empty,"nonperiodic skips start, slot 23 reserved");
    ring.clearEntries();
    check(ring.cursor==2 && ring.append(gift) && ring.entries[2].action==DiaryAction::FollowerWatts10,"clear preserves cursor");
    check(ring.valid({}),"ring structural validation");

    const auto& course=*hgss::course(0);
    auto entries=hgss::selectEncounters(course,0);
    SessionView session{demoSprites(),course.route(),entries,"TEST",entries[0],true,90};
    WalkerGame hours(session);
    hours.observeTime({0,23,58,45});hours.addSteps(356);
    hours.observeTime({1,2,0,0});
    check(hours.diary().entries[0].action==DiaryAction::WalkStarted &&
        hours.diary().entries[0].time==86325,"start timestamp");
    const auto& first=hours.diary().entries[1];
    check(first.action==DiaryAction::PeriodicSteps && first.time==86400 &&
        first.hourSteps==356 && first.daySteps==356 &&
        first.species==entries[0].species && first.friendship==90,"log pre-midnight snapshot");
    check(hours.diary().entries[2].hourSteps==0 && hours.diary().entries[2].daySteps==0 &&
        hours.diary().entries[3].time==93600 && hours.walkState().elapsedHours==3 &&
        hours.walkState().steps==0 && hours.walkState().history[0]==356,"offline known gaps and rollover");
    hours.observeTime({1,0,0});hours.observeTime({1,2,0});
    check(hours.diary().cursor==4 && hours.walkState().elapsedHours==3,"backward clock no duplicate");
    hours.observeTime({INT32_MAX,23,59});
    check(hours.walkState().elapsedHours==kElapsedHoursCap && hours.diary().cursor==0 &&
        count(hours.diary(),DiaryAction::PeriodicSteps)==22,"large gap bounded by ring and cap");
    auto saved=*hours.checkpoint();
    LocalProfile profile;profile.walker=saved;profile.sessionFingerprint=1;
    auto decoded=decodeProfile(encodeProfile(profile));
    WalkerGame reload(session);
    check(decoded && reload.restore(decoded->walker) && reload.diary().entries[1].time==86400 &&
        reload.walkState().elapsedHours==kElapsedHoursCap,"persist diary and hours");
    auto invalid=decoded->walker;invalid.diary.entries[1].species=65535;
    check(!reload.restore(invalid),"reject wrong companion metadata");
    invalid=decoded->walker;invalid.diary.cursor=23;profile.walker=invalid;
    check(!decodeProfile(encodeProfile(profile)),"reject malformed ring");
    // Non-midnight rollover and negative day ordinal, boundary belongs to old day.
    WalkState custom;custom.rolloverHour=4;
    WalkerGame shifted(session,custom);
    shifted.observeTime({-1,3,59});shifted.addSteps(40);shifted.observeTime({-1,5,0});
    check(shifted.diary().entries[1].daySteps==40 && shifted.diary().entries[2].daySteps==0,"custom rollover");

    // Dowsing duplicate replacement is an event even if inventory bytes unchanged.
    Sequence d{0,0,0,0,0,0,0,0,0,0};
    WalkState initial;initial.watts=100;
    WalkerGame digging(session,initial,&d);
    for(int i=0;i<3;++i) openDowsing(digging);
    check(count(digging.diary(),DiaryAction::DowsingItem)==3,"three stored items");
    openDowsing(digging);check(digging.dowsing().phase()==DowsingPhase::Replace,"fourth replace");
    digging.press(Button::Left);digging.press(Button::Left);
    check(count(digging.diary(),DiaryAction::DowsingItem)==3,"decline not logged");
    const auto before=digging.inventory().slots();
    openDowsing(digging);digging.press(Button::Confirm);
    check(digging.inventory().slots()==before && count(digging.diary(),DiaryAction::DowsingItem)==4,"duplicate replacement logged");

    session.walkingPokemon=false;session.companion={};
    Sequence e{0,0};WalkerGame empty(session,initial,&e);
    empty.observeTime({0,0,0});empty.observeTime({0,1,0});openDowsing(empty);
    check(empty.inventory().count()==1 && empty.diary().cursor==0 &&
        empty.walkState().elapsedHours==1,"empty walker tracks hours but no diary");
    session.walkingPokemon=true;session.companion=entries[0];

    Sequence fight{0,0,0, 0,0,0,0, 0,0,0, 0, 0,0,0, 240,240,240,240};
    WalkerGame battling(session,initial,&fight);
    openBattle(battling);battling.press(Button::Confirm);battling.tick(2250);battling.press(Button::Confirm);
    check(count(battling.diary(),DiaryAction::Captured)==1 &&
        battling.diary().entries[1].encounter==2,"capture actual selected group");
    openBattle(battling);battling.press(Button::Right);battling.tick(1000);
    check(count(battling.diary(),DiaryAction::BattleFled)==0,"flee not logged before acknowledgment");
    battling.press(Button::Confirm);
    check(count(battling.diary(),DiaryAction::BattleFled)==1,"flee acknowledged");
    openBattle(battling);
    for(int i=0;i<4;++i){battling.press(Button::Left);battling.tick(1000);}
    check(battling.battle().phase()==BattlePhase::Lost && count(battling.diary(),DiaryAction::BattleDefeated)==1,"loss settles once");
    battling.tick(1000);battling.press(Button::Confirm);
    check(count(battling.diary(),DiaryAction::BattleDefeated)==1,"loss not duplicated");

    // Tracker stops elapsed hours at actual lifetime cap. Acknowledging the
    // milestone unlocks a flag, never a fake item or repeated reward.
    WalkState nearly;nearly.totalSteps=kLifetimeStepCap-1;nearly.elapsedHours=42;
    WalkerGame cap(session,nearly);cap.observeTime({0,0,0});cap.observeTime({0,1,0});
    check(cap.walkState().elapsedHours==43,"hours count below cap");
    cap.addSteps(1);cap.observeTime({0,2,0});
    check(cap.walkState().elapsedHours==43,"hours stop at cap");
    openTrainer(cap);cap.press(Button::Confirm);
    check(cap.trainerPage()==TrainerPage::StepCap && !cap.stepCapRewardUnlocked(),"metrics before reward");
    Framebuffer fb;cap.draw(fb);
    cap.press(Button::Left);check(cap.trainerPage()==TrainerPage::StepCap,"only center acknowledges");
    cap.press(Button::Confirm);check(cap.trainerPage()==TrainerPage::Reward && cap.stepCapRewardUnlocked() && !cap.inventory().count(),"one-time flag, no item");
    cap.draw(fb);profile.walker=*cap.checkpoint();
    decoded=decodeProfile(encodeProfile(profile));WalkerGame after(session);
    check(decoded && after.restore(decoded->walker) && after.stepCapRewardUnlocked(),"cap flag survives restart");
    openTrainer(after);after.press(Button::Confirm);after.press(Button::Confirm);
    check(after.screen()==Screen::Home && after.stepCapRewardUnlocked(),"later visits omit reward screen");
    std::cout<<"Diary actions, ring, offline time, step-cap and restart tests passed\n";
}
