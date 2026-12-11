#include "pwx/walker.hpp"
#include "local_profile.hpp"
#include <cstdlib>
#include <iostream>
using namespace pwx;
namespace {
void check(bool ok,const char* message) {
    if(!ok) {std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
PeerId id(unsigned n) {PeerId r{};r[0]=static_cast<std::uint8_t>(n);r[1]=static_cast<std::uint8_t>(n>>8);return r;}
void connect(WalkerGame& g) {
    check(g.screen()==Screen::Home,"home before connect");
    g.press(Button::Confirm);g.press(Button::Confirm);
    check(g.screen()==Screen::Pending,"connect waits for adapter");
}
void finish(WalkerGame& g) {
    Framebuffer fb;
    for(int i=0;i<5;++i) {g.draw(fb);g.tick(2000);}
    check(g.screen()==Screen::Home,"five automatic presentation phases");
}
}
int main() {
    std::array<ItemRule,10> aItems{},bItems{};
    for(unsigned i=0;i<10;++i){aItems[i]={static_cast<ItemId>(100+i),"ALPHA",0,100};bItems[i]={static_cast<ItemId>(200+i),"BETA",0,100};}
    auto aRoute=RouteData{"A",aItems.data(),aItems.size()}, bRoute=RouteData{"B",bItems.data(),bItems.size()};
    for(unsigned i=0;i<5;++i) {
        const unsigned steps[]={20000,10000,5000,2500,2499};
        auto gift=choosePeerGift(aRoute,steps[i],0,0,0,false);
        check(gift.notes==5-i && gift.item==100+2*i,"threshold and higher daily selects even");
        gift=choosePeerGift(aRoute,0,0,steps[i],0,false);
        check(gift.notes==5-i && gift.item==101+2*i,"lower selects odd");
    }
    check(choosePeerGift(aRoute,1250,0,1250,0,false).item==107,"ties select odd");
    check(choosePeerGift(aRoute,6000,6000,1000,1000,false).score==11464,"legacy unsigned 16-bit multiplier wrap");
    check(choosePeerGift(aRoute,0,0,0,0,true).watts==1 &&
          choosePeerGift(aRoute,20000,0,0,0,true).watts==99,"full bag watt bounds");
    check(choosePeerGift({ "tiny",aItems.data(),2 },0,0,0,0,false).item==101,"custom short route clamps tier");
    SessionView av{demoSprites(),aRoute,{},"ALICE",{50000,"OWL",5},true,70,"game-a"};
    SessionView bv{demoSprites(),bRoute,{},"BOB",{60000,"CAT",5},true,70,"game-b"};
    WalkerGame a(av),b(bv);
    check(!a.outgoingPeer() && a.setPeerIdentity(id(1)) && b.setPeerIdentity(id(2)),"local stable identities");
    check(!a.setPeerIdentity(id(3)) && !a.setPeerIdentity({}),"cannot change or zero identity");
    a.observeTime({100,9,0}); b.observeTime({100,9,0});
    a.addSteps(1500);b.addSteps(500);
    connect(a);connect(b);
    PeerTeam team;
    check(team.format.assign("future-game:team-v1"),"team format tag");
    team.size=3; team.bytes[0]=32;team.bytes[1]=45;team.bytes[2]=99;
    auto bb=b.outgoingPeer(team);
    check(bb && a.canAcceptPeer(*bb)==PeerStatus::NoOffer,"must prepare own outgoing snapshot before accepting");
    auto aa=a.outgoingPeer();
    check(aa && bb && bb->record.trainer.speciesNamespace.view()=="game-b" &&
          bb->record.trainer.species==60000 && bb->hasArt,"owned generation-agnostic outbound packet");
    auto malformed=*bb; malformed.version=2;
    check(a.canAcceptPeer(malformed)==PeerStatus::Invalid,"reject unsupported protocol");
    malformed=*bb; malformed.small[0][0]=static_cast<Shade>(7);
    check(a.completePeer(malformed)==PeerStatus::Invalid,"reject malformed pixels");
    malformed=*bb; malformed.record.team.size=1025;
    check(a.completePeer(malformed)==PeerStatus::Invalid,"reject oversized team");
    malformed=*bb; malformed.record.trainer.trainer.bytes[0]=0;
    check(a.completePeer(malformed)==PeerStatus::Invalid,"reject noncanonical label");
    check(a.completePeer(*aa)==PeerStatus::Self && a.peers().giftCount()==0,"self and invalid do not settle");
    a.addSteps(200); // after sending: does not alter the agreed gift snapshot
    check(a.outgoingPeer()->record.trainer.daySteps==1500,"outgoing snapshot stable within exchange");
    check(a.canAcceptPeer(*bb)==PeerStatus::Ready && b.canAcceptPeer(*aa)==PeerStatus::Ready,"two independent preflights");
    check(a.completePeer(*bb)==PeerStatus::Ready && b.completePeer(*aa)==PeerStatus::Ready,"two independent successful completions");
    check(a.peers().gifts[0]==100 && b.peers().gifts[0]==201 && a.inventory().count()==0 &&
          a.peers().history[0].team.bytes[2]==99 && a.peers().history[0].trainer.trainer.view()=="BOB","own-route gifts, opaque team and separate inventory");
    check(a.completePeer(*bb)==PeerStatus::NotConnecting,"in-flight replay rejected");
    finish(a); finish(b);
    // Friend gifts navigable from ordinary inventory.
    a.press(Button::Confirm);a.press(Button::Right);a.press(Button::Right);a.press(Button::Confirm);
    check(a.screen()==Screen::Inventory,"ordinary bag");a.press(Button::Confirm);
    check(a.screen()==Screen::FriendInventory,"friend bag");a.press(Button::Confirm);
    connect(a);
    check(a.outgoingPeer().has_value() && a.completePeer(*bb)==PeerStatus::AlreadyMet,"daily replay rejected");
    // Fill ten gifts, rotate roster beyond ten, replay still rejected.
    for(unsigned i=3;i<=12;++i) {
        auto other=*bb; other.record.trainer.id=id(i);
        const auto watts=a.walkState().watts;
        check(a.completePeer(other)==PeerStatus::Ready,"unique friend");
        if(i<=11) check(a.walkState().watts==watts,"item, not watts");
        else check(a.walkState().watts==watts+99 && a.lastPeerGift().item==0,"full bag watts");
        finish(a);connect(a);check(a.outgoingPeer().has_value(),"next outgoing offer");
    }
    check(a.peers().giftCount()==10 && a.peers().history.back().trainer.id==id(3) &&
          a.completePeer(*bb)==PeerStatus::AlreadyMet,"history eviction doesn't reset daily replay");
    bool diaryBob=false;
    for(const auto& e:a.diary().entries) if(peerDiaryAction(e.action) && e.peer.id==id(2)) diaryBob=true;
    check(diaryBob,"diary retains evicted friend metadata");
    platform::LocalProfile local;
    local.walker=*a.checkpoint();local.sessionFingerprint=1;
    const auto bytes=platform::encodeProfile(local);
    auto decoded=platform::decodeProfile(bytes);
    check(decoded && platform::encodeProfile(*decoded)==bytes,"v6 roundtrip");
    WalkerGame restarted(av);
    check(restarted.restore(decoded->walker) && restarted.peers().giftCount()==10 &&
          restarted.peers().history[0].team.format.view()=="future-game:team-v1","restore saved roster and bag");
    connect(restarted);
    check(restarted.completePeer(*bb)==PeerStatus::AlreadyMet,"restart replay rejected");
    restarted.observeTime({99,10,0});
    check(restarted.completePeer(*bb)==PeerStatus::AlreadyMet,"backwards day does not clear");
    restarted.observeTime({101,0,0});
    check(restarted.screen()==Screen::Menu,"rollover cancels stale exchange");
    restarted.press(Button::Confirm);
    check(restarted.outgoingPeer().has_value(),"new day exchange snapshot");
    check(restarted.peers().metCount==0 && restarted.peers().giftCount()==10 &&
          restarted.completePeer(*bb)==PeerStatus::Ready,"forward rollover clears only daily list");
    finish(restarted);
    check(restarted.peers().history.front().trainer.id==id(2),"repeat on new day updates history");
    auto full=*restarted.checkpoint();
    full.peer.metCount=kDailyPeers;
    for(unsigned i=0;i<kDailyPeers;++i) full.peer.met[i]=id(i+2);
    check(restarted.restore(full),"restore full daily list");
    connect(restarted);check(restarted.outgoingPeer().has_value(),"offer while full");
    auto newPeer=*bb;newPeer.record.trainer.id=id(1000);
    check(restarted.completePeer(newPeer)==PeerStatus::DailyFull &&
          restarted.completePeer(*bb)==PeerStatus::AlreadyMet,"bounded daily dedup rejects new and old peers");
    auto bad=*restarted.checkpoint(); bad.peer.met[1]=bad.peer.met[0];bad.peer.metCount=2;
    check(!restarted.restore(bad),"reject invalid persisted duplicate set");
    bad=*restarted.checkpoint();bad.peer.gifts[0]=9999;check(!restarted.restore(bad),"reject foreign gift item");
    WalkerGame empty(SessionView{demoSprites(),aRoute,{},"EMPTY",{},false,70,"game-a"});
    empty.setPeerIdentity(id(4));empty.observeTime({100,0,0});
    empty.press(Button::Confirm);empty.press(Button::Confirm);
    check(!empty.outgoingPeer() && empty.menuMessage()==MenuMessage::NoPokemon,"empty walker cannot connect");
    std::cout<<"Peer tests passed\n";
}
