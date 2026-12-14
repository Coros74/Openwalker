#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include "pwx/step_source.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
namespace {
void check(bool yes,const char* message) { if(!yes) {std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);} }
class SoundLog final : public pwx::AudioOutput {
public:
    void play(pwx::SoundCue c,std::uint8_t v) noexcept override { cue=c; volume=v;++calls; }
    pwx::SoundCue cue=pwx::SoundCue::Move;
    int volume=-1,calls=0;
};
class FakeSteps final : public pwx::StepSource {
public:
    std::optional<std::uint32_t> pollSteps() noexcept override { return sample; }
    std::optional<std::uint32_t> sample;
};
}
int main() {
    using namespace pwx;
    WalkerGame game(demoSprites(),{},hgss::refreshingField(),nullptr,hgss::refreshingFieldEncounters(1));
    SoundLog sound; game.setAudioOutput(&sound);
    check(game.settings().volume==2 && game.settings().contrast==4,"original defaults");
    game.press(Button::Left); game.press(Button::Confirm);
    check(game.screen()==Screen::Settings && game.settingsPage()==SettingsPage::Select &&
          game.settingsSelection()==0,"settings opens volume selection");
    game.press(Button::Left);
    check(game.screen()==Screen::Menu && game.selection()==5,"left from selection returns at settings");
    game.press(Button::Confirm); game.press(Button::Confirm);
    check(game.settingsPage()==SettingsPage::Volume,"center edits volume");
    game.press(Button::Right);
    check(game.settings().volume==0 && sound.volume==0 && sound.cue==SoundCue::Move,"wrap high to mute");
    game.press(Button::Left);
    check(game.settings().volume==2 && sound.volume==2,"wrap mute to high and preview");
    game.press(Button::Left);
    check(game.settings().volume==1 && sound.volume==1,"low preview");
    game.press(Button::Confirm); check(game.screen()==Screen::Home,"confirm saves and returns home");
    game.press(Button::Left); game.press(Button::Confirm); game.press(Button::Right); game.press(Button::Confirm);
    check(game.settingsPage()==SettingsPage::Contrast,"contrast edit");
    for(int i=0;i<15;++i) game.press(Button::Left);
    check(game.settings().contrast==0,"contrast clamps low");
    for(int i=0;i<15;++i) game.press(Button::Right);
    check(game.settings().contrast==9,"contrast clamps high");
    game.press(Button::Confirm);
    check(game.checkpoint()->settings.volume==1 && game.checkpoint()->settings.contrast==9,"settings checkpoint");
    const auto normal=lcdColor(Shade::Ink,4), original=lcdColor(Shade::Ink);
    check(normal.r==original.r && normal.g==original.g && normal.b==original.b,"level four preserves palette");
    check(lcdColor(Shade::Ink,0).r>normal.r && lcdColor(Shade::Ink,9).r<normal.r &&
          lcdColor(Shade::Ink,9,false).r==lcdColor(Shade::Background).r,"contrast maps lighter/darker and blank");
    Framebuffer fb;
    game.tick(kInputDisplayMs-1); check(game.awake(),"90 second edge timeout");
    game.tick(1); check(!game.awake(),"idle blanks");
    game.draw(fb);
    check(std::all_of(fb.pixels().begin(),fb.pixels().end(),[](auto s){return s==Shade::Background;}),"blank framebuffer");
    FakeSteps source; source.sample=40;
    game.observeTime({10,23,59}); game.addSteps(*source.pollSteps());
    game.observeTime({11,0,0});
    check(game.walkState().watts==2 && game.walkState().history[0]==40,"sleep keeps pedometer and time");
    const auto calls=sound.calls;
    game.press(Button::Left); game.press(Button::Right); game.press(Button::Confirm);
    check(!game.awake() && game.screen()==Screen::Home && sound.calls==calls,"sleep ignores press edges");
    game.tick(300,true); game.tick(1,false); game.tick(200,true);
    check(!game.awake(),"released hold does not accumulate");
    game.tick(299,true); check(!game.awake(),"499ms stays asleep");
    game.tick(1,true); check(game.awake() && game.screen()==Screen::Home,"500ms center wakes without menu");
    game.tick(kWakeDisplayMs,true); check(!game.awake(),"60 second post-wake timeout");
    game.tick(1000,true); check(!game.awake(),"held across sleep must release");
    game.tick(1,false); game.tick(kWakeHoldMs,true); check(game.awake(),"new hold wakes");

    // Preserve the current interactive screen while sleeping, not just Home.
    game.press(Button::Left); game.tick(kInputDisplayMs);
    check(!game.awake() && game.screen()==Screen::Menu,"sleep preserves menu");
    game.tick(kWakeHoldMs,true);
    check(game.awake() && game.screen()==Screen::Menu && game.selection()==5,"wake retains exact view");
    auto checkpoint=*game.checkpoint();
    checkpoint.settings.contrast=12;
    check(!game.restore(checkpoint) && game.settings().contrast==9,"invalid settings rejected transactionally");
    auto demo=std::make_unique<WalkerGame>(demoSprites());
    check(demo->canSetDemoNoSleep() && !demo->noSleep(),"new demo defaults to authentic sleep");
    demo->tick(kWakeDisplayMs);
    check(!demo->awake(),"untouched demo still sleeps");
    check(demo->setDemoNoSleep(true) && demo->awake(),"demo option wakes without a hold");
    demo->tick(kInputDisplayMs*3);
    check(demo->awake() && demo->noSleep(),"demo option prevents virtual inactivity sleep");
    demo->press(Button::Left);
    check(demo->screen()==Screen::Menu,"no-sleep keeps normal inputs working");
    demo->wakeAfterLocalConfiguration();
    check(demo->noSleep() && demo->awake() && demo->screen()==Screen::Menu,"local refresh preserves no sleep and menu");
    check(demo->setDemoNoSleep(false),"re-enable original demo sleep");
    demo->tick(kWakeDisplayMs);
    check(!demo->awake(),"original sleep restored");
    const auto choice=demo->selection();
    const auto steps=demo->walkState().steps, watts=demo->walkState().watts;
    demo->wakeAfterLocalConfiguration();
    check(demo->awake() && !demo->noSleep() && demo->screen()==Screen::Menu &&
        demo->selection()==choice && demo->walkState().steps==steps && demo->walkState().watts==watts,
        "local refresh wakes in place without selecting a menu or changing rewards");
    demo->tick(kInputDisplayMs-1);
    check(demo->awake(),"local configuration resets full interactive timer");
    demo->tick(1);
    check(!demo->awake(),"local refresh does not disable authentic sleep");
    std::cout<<"Settings, hold-to-wake, audio and step source tests passed\n";
}
