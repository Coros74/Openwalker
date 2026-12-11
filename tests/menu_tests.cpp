#include "pwx/walker.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
using namespace pwx;
namespace {
void check(bool yes,const char* msg) {if(!yes){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
void inventory(WalkerGame& game) {
    check(game.screen()==Screen::Home,"start at home");
    game.press(Button::Left);game.press(Button::Left);game.press(Button::Confirm);
}
bool equalCorner(const Framebuffer& a,const Framebuffer& b,int left) {
    for(int y=0;y<8;++y)for(int x=left;x<left+8;++x)if(a.at(x,y)!=b.at(x,y))return false;
    return true;
}
}
int main() {
    constexpr ItemRule items[]={{10,"POTION",0,100},{11,"ETHER",0,100}};
    const RouteData route{"PARK",items,2};
    SessionEncounters encounters{};
    encounters[0]={1,"CAT",5};encounters[1]={2,"OWL",5};encounters[2]={3,"FOX",5};
    for(auto& e:encounters){e.chance=100;}
    const SessionView empty{demoSprites(),route,encounters,"ASH",{},false,70,"test"};
    const SessionView held{demoSprites(),route,encounters,"ASH",{4,"BIRD",5},true,70,"test"};
    WalkerGame blank(empty);
    inventory(blank);
    check(blank.screen()==Screen::Menu && blank.menuMessage()==MenuMessage::EmptyInventory,"empty bag error");
    blank.press(Button::Right);
    check(blank.screen()==Screen::Menu && blank.selection()==4 && blank.menuMessage()==MenuMessage::None,"any button dismisses error without movement");
    auto emptyItems=*blank.checkpoint();emptyItems.items={10,11,0};
    check(blank.restore(emptyItems),"restore empty walker with dowsed items");
    inventory(blank);
    check(blank.screen()==Screen::Inventory && blank.inventoryPage()==0 && blank.inventorySlot()==6,"empty walker starts on first actual item");
    Framebuffer fb;blank.draw(fb);
    check(fb.at(24+3,40)==Shade::Ink && fb.at(8+3,24)==Shade::Background,"grid shows items without phantom companion");
    blank.press(Button::Right);
    check(blank.inventorySlot()==7,"select next occupied item");
    blank.press(Button::Right);
    check(blank.inventorySlot()==7,"right edge doesn't wrap");
    blank.press(Button::Left);blank.press(Button::Left);
    check(blank.screen()==Screen::Menu,"left of first returns to menu");
    WalkerGame both(held);
    auto state=*both.checkpoint();state.items={10,11,0};state.captures={1,kEmptyCapture,kEmptyCapture};
    check(both.restore(state),"restore bag of mixed content");
    inventory(both);check(both.inventorySlot()==0,"held companion first");
    both.press(Button::Right);check(both.inventorySlot()==1,"first caught Pokemon next");
    both.press(Button::Right);check(both.inventorySlot()==6,"skip empty capture and event slots");
    both.press(Button::Right);check(both.inventorySlot()==7,"second item");
    both.press(Button::Confirm);check(both.screen()==Screen::Home,"regular bag confirm returns home");
    // Friend bag navigation from an empty walk and from the regular bag.
    auto gifts=*both.checkpoint();gifts.peer.identity[0]=7;gifts.peer.gifts={10,11};
    check(both.restore(gifts),"restore regular and friend gifts");
    inventory(both);both.press(Button::Confirm);
    check(both.screen()==Screen::FriendInventory && both.friendPage()==0,"confirm enters friend bag");
    both.press(Button::Left);check(both.screen()==Screen::Inventory && both.inventorySlot()==7,"left from first gift returns last occupied regular slot");
    both.press(Button::Right);check(both.screen()==Screen::FriendInventory,"right beyond regular bag enters gifts");
    both.press(Button::Right);both.press(Button::Right);check(both.friendPage()==1,"last gift stays selected");
    both.press(Button::Confirm);check(both.screen()==Screen::Home,"gift confirm returns home");
    auto friendsOnly=*blank.checkpoint();friendsOnly.items={};friendsOnly.peer.identity[0]=9;friendsOnly.peer.gifts={10};
    check(blank.restore(friendsOnly),"restore friend-only inventory");
    inventory(blank);check(blank.screen()==Screen::FriendInventory,"friend-only bag opens directly");
    blank.press(Button::Left);check(blank.screen()==Screen::FriendInventory && blank.friendPage()==0,"left on friend-only first stays");
    // Battery display is device-provided, not part of checkpoint state.
    WalkerGame battery(held);
    Framebuffer normal,low,off;
    battery.draw(normal);battery.setBatteryStatus(BatteryStatus::Low);battery.draw(low);
    check(!equalCorner(normal,low,0) && equalCorner(normal,low,88),"home low battery is top left");
    battery.tick(1000);battery.draw(off);check(equalCorner(normal,off,0),"battery off phase after one second");
    battery.tick(1000);battery.draw(low);check(!equalCorner(normal,low,0),"battery blink returns after two seconds");
    battery.press(Button::Confirm);battery.setBatteryStatus(BatteryStatus::Normal);battery.draw(normal);
    battery.setBatteryStatus(BatteryStatus::Low);battery.draw(low);
    check(equalCorner(normal,low,0) && !equalCorner(normal,low,88),"menu low battery top right");
    battery.tick(kInputDisplayMs);battery.draw(off);
    check(std::all_of(off.pixels().begin(),off.pixels().end(),[](auto s){return s==Shade::Background;}),"sleep blanks warning too");
    battery.setBatteryStatus(BatteryStatus::Unknown);
    auto saved=*battery.checkpoint();WalkerGame reloaded(held);
    check(reloaded.restore(saved) && reloaded.batteryStatus()==BatteryStatus::Unknown,"battery not persisted");
    std::cout<<"Inventory fidelity, empty states and portable battery passed\n";
}
