#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <vector>

namespace {
void expect(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAIL: " << what << '\n';
        std::exit(1);
    }
}
class ScriptRandom final : public pwx::RandomSource {
public:
    ScriptRandom(std::initializer_list<std::uint32_t> draws) : draws_(draws) {}
    std::uint32_t next() noexcept override {
        expect(index_ < draws_.size(),"unexpected random draw");
        return draws_[index_++];
    }
    std::size_t calls() const noexcept { return index_; }
private:
    std::vector<std::uint32_t> draws_;
    std::size_t index_ = 0;
};
constexpr std::uint32_t patch(int p) { return static_cast<std::uint32_t>(p) << 5; }
constexpr std::uint32_t roll(int p) { return static_cast<std::uint32_t>(p) << 3; }
}

int main() {
    using namespace pwx;
    auto route = hgss::refreshingField();
    expect(route.validItems() && route.itemCount == 10 && route.itemName(17) == "POTION", "real route data");
    WalkerRandom lcg(1);
    expect(lcg.next()==1015568748u && lcg.next()==1586005467u, "original 32-bit LCG");
    ScriptRandom lowSteps{roll(99)};
    expect(chooseRouteItem(route,0,lowSteps)==17 && lowSteps.calls()==1,"skip ineligible rules without consuming draws");
    ScriptRandom berry{roll(49)};
    expect(chooseRouteItem(route,300,berry)==155 && berry.calls()==1,"threshold exclusive success");
    ScriptRandom failBerry{roll(50),roll(99)};
    expect(chooseRouteItem(route,300,failBerry)==17 && failBerry.calls()==2,"fresh draw per eligible item");
    ScriptRandom topItem{roll(19)};
    expect(chooseRouteItem(route,2500,topItem)==28,"highest priority eligible item");
    static constexpr ItemRule customRules[]{{42,"FIRST",100,0},{43,"FALLBACK",500,0}};
    ScriptRandom noEligible{};
    expect(chooseRouteItem({"CUSTOM",customRules,2},0,noEligible)==43,"unconditional last-item fallback");
    ScriptRandom byteRoll{roll(255),roll(0)};
    expect(chooseRouteItem(route,300,byteRoll)==17,"original byte remainder mapping");
    DowsingGame dow;
    ItemInventory items;
    WalkState walk; walk.watts=9;
    ScriptRandom rng{patch(3),roll(0)};
    expect(dow.begin(walk,route,rng)==DowsingStart::Started && walk.watts==6 &&
        dow.attemptsLeft()==2 && dow.revealedPatch()==-1,"3W charge exactly once and no answer spoiler");
    expect(dow.begin(walk,route,rng)==DowsingStart::AlreadyPlaying && walk.watts==6,"reentry does not charge");
    dow.press(Button::Right,items); dow.press(Button::Right,items);
    dow.press(Button::Confirm,items);
    dow.press(Button::Right,items);
    expect(dow.selectedPatch()==2 && dow.phase()==DowsingPhase::Reveal,"ignore input during reveal");
    dow.tick(999,walk.steps,rng);
    expect(dow.phase()==DowsingPhase::Reveal && dow.revealRemainingMs()==1,"one second reveal");
    dow.tick(1,walk.steps,rng);
    expect(dow.phase()==DowsingPhase::Empty && dow.emptyPatch()==2 && dow.attemptsLeft()==1 &&
           dow.revealedPatch()==-1 && rng.calls()==1,"one missed patch; hidden position retained");
    dow.press(Button::Confirm,items);
    expect(dow.phase()==DowsingPhase::Hint && dow.hint()==DowsingHint::Near,"adjacent near");
    dow.press(Button::Left,items);
    expect(dow.phase()==DowsingPhase::Select,"any button acknowledges hint");
    dow.press(Button::Confirm,items);
    expect(dow.phase()==DowsingPhase::Select && dow.attemptsLeft()==1,"can't search the known empty patch again");
    dow.press(Button::Right,items); dow.press(Button::Confirm,items);
    dow.tick(1000,walk.steps,rng);
    expect(dow.phase()==DowsingPhase::Found && dow.revealedPatch()==3 && dow.foundItem()==17 &&
           items.count()==0 && rng.calls()==2,"find revealed before acknowledgement");
    dow.press(Button::Confirm,items);
    expect(dow.phase()==DowsingPhase::Complete && items.at(0)==17 && items.count()==1,"reward acknowledged and stored");
    dow.press(Button::Confirm,items);
    expect(items.count()==1,"no duplicated acknowledgement");

    ScriptRandom miss{patch(5)};
    expect(dow.begin(walk,route,miss)==DowsingStart::Started && walk.watts==3,"subsequent play");
    dow.press(Button::Confirm,items); dow.tick(1000,0,miss);
    dow.press(Button::Right,items);
    expect(dow.phase()==DowsingPhase::Hint && dow.hint()==DowsingHint::Far,"ends are not adjacent for hints");
    dow.press(Button::Confirm,items); dow.press(Button::Right,items);
    dow.press(Button::Confirm,items); dow.tick(1000,0,miss);
    expect(dow.phase()==DowsingPhase::Empty && dow.attemptsLeft()==0 && dow.revealedPatch()==5,
        "second miss reveals target");
    dow.press(Button::Left,items);
    expect(dow.phase()==DowsingPhase::Complete && items.count()==1 && miss.calls()==1,"miss never draws loot");
    expect(items.add(22) && items.add(155) && !items.add(28),"three item cap");
    const auto full=items.slots();
    ScriptRandom fullFirst{patch(0),roll(0)};
    expect(dow.begin(walk,route,fullFirst)==DowsingStart::Started && walk.watts==0,"full bag can still play");
    dow.press(Button::Confirm,items); dow.tick(1000,0,fullFirst); dow.press(Button::Confirm,items);
    expect(dow.phase()==DowsingPhase::Replace && dow.replacementSlot()==1 && items.slots()==full,"fourth item opens replacement at middle");
    dow.press(Button::Left,items); dow.press(Button::Left,items);
    expect(dow.phase()==DowsingPhase::Complete && items.slots()==full,"cancel preserves old inventory");
    ScriptRandom never{};
    expect(dow.begin(walk,route,never)==DowsingStart::NotEnoughWatts && never.calls()==0,"insufficient watts no RNG");
    walk.watts=3;
    expect(dow.begin(walk,{},never)==DowsingStart::NoRoute && walk.watts==3,"invalid route not charged");
    ScriptRandom replace{patch(0),roll(0)};
    expect(dow.begin(walk,route,replace)==DowsingStart::Started,"replay to replace");
    dow.press(Button::Confirm,items); dow.tick(1000,0,replace); dow.press(Button::Confirm,items);
    dow.press(Button::Right,items); dow.press(Button::Right,items);
    expect(dow.replacementSlot()==2,"right at last stays there");
    dow.press(Button::Confirm,items);
    expect(items.at(2)==17 && items.at(0)==17 && items.at(1)==22,"replacement only chosen slot");

    // Through the entry point used by both UI frontends.
    WalkState initial; initial.watts=6;
    ScriptRandom input{patch(5),roll(0)};
    WalkerGame game(demoSprites(),initial,route,&input);
    game.press(Button::Right); game.press(Button::Right); game.press(Button::Confirm);
    expect(game.screen()==Screen::Dowsing && game.walkState().watts==3,"real menu starts Dowsing");
    Framebuffer fb; game.draw(fb); const auto drawing=fb.pixels();
    game.press(Button::Left); game.draw(fb);
    expect(game.dowsing().selectedPatch()==5 && fb.pixels()!=drawing,"left wraps and cursor actually draws");
    game.press(Button::Confirm); game.tick(1000); game.draw(fb);
    expect(game.dowsing().phase()==DowsingPhase::Found && fb.pixels()!=drawing,"found screen rendered");
    game.press(Button::Confirm);
    expect(game.screen()==Screen::Home && game.inventory().at(0)==17,"reward persists in active walk");
    game.press(Button::Left); game.press(Button::Left); game.press(Button::Confirm);
    expect(game.screen()==Screen::Inventory,"open inventory");
    game.press(Button::Right); game.draw(fb);
    expect(game.inventoryPage()==1,"view stored reward");
    game.press(Button::Confirm);
    expect(game.screen()==Screen::Home,"inventory confirm exits home");
    WalkerGame poor(demoSprites(),{},route,&never);
    poor.press(Button::Right); poor.press(Button::Right); poor.press(Button::Confirm);
    expect(poor.screen()==Screen::Menu && poor.menuMessage()==MenuMessage::NotEnoughWatts,"insufficient watts menu error");
    poor.press(Button::Right);
    expect(poor.menuMessage()==MenuMessage::None && poor.selection()==1,"first button dismisses error only");
    std::cout << "All Dowsing and content tests passed\n";
}
