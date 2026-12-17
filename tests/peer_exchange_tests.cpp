#include "pwx/transport/peer_exchange.hpp"
#include "pwx/transport/peer_file_journal.hpp"
#include "pwx/transport/walker_peer_exchange.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/transport/stroll_handoff.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
using namespace pwx;
using namespace pwx::transport;
namespace fs=std::filesystem;
namespace {
void check(bool ok,const char* why){if(!ok){std::cerr<<"FAIL: "<<why<<"\n";std::exit(1);}}
std::uint64_t now(){return std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();}
template<class F>void until(F fun,const char* why){
    auto deadline=now()+8000;
    do{if(fun())return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(now()<deadline);
    check(false,why);
}
struct Pair{
    ConnectionPilot sender{ReceivePurpose::TrainerExchange},receiver{ReceivePurpose::TrainerExchange};
    Pair(){
        check(receiver.startReceive(0x7f000001,0xff000000,0,"Trainer",now()),"listen");
        check(sender.startBrowse(0x7f000001,0xff000000,now())&&receiver.receiverEndpoint()&&sender.connect(*receiver.receiverEndpoint(),now()),"connect");
        until([&]{tick();if(sender.state()!=PilotState::Confirm||receiver.state()!=PilotState::Confirm)return false;
            check(sender.pairingCode()==receiver.pairingCode()&&sender.approve(now())&&receiver.approve(now()),"match both six digits");return true;},"pairing code");
        until([&]{tick();return sender.pairedLink()&&receiver.pairedLink();},"paired purpose");
    }
    void tick(){sender.tick(now());receiver.tick(now());}
};
PeerPacket packet(PeerId id,const char* name,unsigned species){
    PeerPacket p;auto& t=p.record.trainer;t.id=id;t.species=species;t.daySteps=1500;t.hourSteps=500;
    check(t.trainer.assign(name)&&t.nickname.assign("Pal")&&t.speciesNamespace.assign("national-dex"),"labels");
    const std::uint8_t example[]={4,5,6};
    check(p.record.extensions.append("future:secret-base",7,example,sizeof(example))&&p.valid(),"optional extension");
    return p;
}
struct Temp{
    fs::path path;
    Temp(){auto r=newHandoffWalkId();check(r.has_value(),"random fixture name");path=fs::temp_directory_path()/("ow-peer-"+*r);check(fs::create_directory(path),"fixture directory");}
    ~Temp(){std::error_code e;fs::remove_all(path,e);}
};
constexpr std::int64_t day=22000;
const std::string scope(64,'a');
struct Player{
    PeerFileJournal journal;
    PeerPacket candidate;
    unsigned writes=0;bool checkpoint=false,interrupt=false;
    std::string error;
    Player(const fs::path& root,const char* name,unsigned species):journal(root.string()){
        auto id=journal.identity(error);check(id&&journal.identity(error)==id,"durable stable private ID");
        candidate=packet(*id,name,species);
    }
    std::unique_ptr<PeerExchange> begin(SecureLink& link,PairSide side){
        return std::make_unique<PeerExchange>(link,side,candidate,
            [&](const auto& pair){return journal.approve(day,scope,pair,error);},
            [&](const auto& pair){
                auto entry=journal.load(day,pair.remote.record.trainer.id,error);
                if(!entry||!entry->approved||entry->approved->digest!=pair.digest)return false;
                if(!checkpoint){++writes;checkpoint=true;}
                if(interrupt){interrupt=false;return false;} // lost receipt after verified checkpoint
                return journal.committed(day,scope,pair,error);
            },[&](const auto& id){return journal.freeze(day,id,scope,candidate,error);});
    }
};
}
int main(){
    Temp temp;
    Player a(temp.path/"a","Alice",1),b(temp.path/"b","Bob",25);
    check(a.candidate.record.trainer.id!=b.candidate.record.trainer.id,"distinct identities");
    auto ab=makePeerExchangePair(a.candidate,b.candidate),ba=makePeerExchangePair(b.candidate,a.candidate);
    check(ab&&ba&&ab->digest==ba->digest,"digest independent of connection direction");
    check(!makePeerExchangePair(a.candidate,a.candidate),"self exchange refused");
    {
        Pair link;auto x=a.begin(*link.sender.pairedLink(),PairSide::Sender),y=b.begin(*link.receiver.pairedLink(),PairSide::Receiver);
        until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Review&&y->state()==PeerExchangeState::Review;},"review");
        check(x->pair()->digest==ab->digest&&y->pair()->digest==ab->digest&&
              x->pair()->remote.record.extensions.find("future:secret-base",7).size==3,"exact optional bytes exchanged");
        check(a.writes==0&&b.writes==0,"no rewards at review");
        check(x->approve(now()),"first trainer explicitly approves");
        for(int i=0;i<25;++i){link.tick();x->tick(now());y->tick(now());}
        check(a.writes==0&&b.writes==0&&y->state()==PeerExchangeState::Review,"one approval cannot grant either reward");
        check(y->approve(now()),"second trainer approves");
        b.interrupt=true;
        until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Error||y->state()==PeerExchangeState::Error;},"simulated receipt publication interruption");
        check(b.checkpoint&&b.writes==1,"checkpoint saved before receipt");
    }
    // Steps may change and sender/receiver roles may reverse. Recover the
    // original frozen packet pair, not newly generated rewards.
    a.candidate.record.trainer.daySteps=5500;b.candidate.record.trainer.daySteps=6000;
    {
        Pair link;auto x=b.begin(*link.sender.pairedLink(),PairSide::Sender),y=a.begin(*link.receiver.pairedLink(),PairSide::Receiver);
        until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Review&&y->state()==PeerExchangeState::Review;},"recovery review");
        check(x->pair()->digest==ab->digest&&y->pair()->digest==ab->digest,"role swap and changed steps retain frozen pair");
        check(x->approve(now())&&y->approve(now()),"reconfirm both devices");
        until([&]{link.tick();x->tick(now());y->tick(now());
            check(x->state()!=PeerExchangeState::Error&&y->state()!=PeerExchangeState::Error,"retry healthy");
            return x->state()==PeerExchangeState::Complete&&y->state()==PeerExchangeState::Complete;},"both receipts drained");
        check(a.writes==1&&b.writes==1,"exactly once despite interrupted checkpoint receipt");
    }
    {
        auto e=a.journal.load(day,b.candidate.record.trainer.id,a.error);
        check(e&&e->committed&&e->approved&&e->approved->digest==ab->digest,"durable exact encounter receipt");
        auto changed=*ab;changed.remote.record.trainer.daySteps++;
        changed=*makePeerExchangePair(changed.local,changed.remote);
        check(!a.journal.approve(day,scope,changed,a.error),"changed remote snapshot rejected");
        check(a.journal.freeze(day,b.candidate.record.trainer.id,std::string(64,'b'),a.candidate,a.error).has_value(),
            "completed prior walk may only replay exact receipt after scope change");
        check(a.journal.freeze(day+1,b.candidate.record.trainer.id,scope,a.candidate,a.error)->record.trainer.daySteps==5500,
            "new day freezes new offer");
    }
    // Review-only cancellation grants nothing and keeps the local snapshot
    // available without recording consent.
    Player c(temp.path/"c","Carol",7);
    {
        Pair link;auto x=a.begin(*link.sender.pairedLink(),PairSide::Sender),y=c.begin(*link.receiver.pairedLink(),PairSide::Receiver);
        until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Review&&y->state()==PeerExchangeState::Review;},"new peer review");
        y->cancel();check(c.writes==0&&a.writes==1,"cancel before mutual approval");
        auto entry=c.journal.load(day,a.candidate.record.trainer.id,c.error);
        check(entry&&!entry->approved&&!entry->committed,"no approval leaked by review");
    }
    {
        // Real core checkpoint integration: lose one receipt after the
        // reward checkpoint persisted, reopen both walkers and confirm
        // that the previously frozen gift is never applied twice.
        std::array<ItemRule,10> ai{},bi{};
        for(unsigned i=0;i<10;++i){ai[i]={static_cast<ItemId>(100+i),"ALPHA",0,100};bi[i]={static_cast<ItemId>(200+i),"BETA",0,100};}
        RouteData ar{"A",ai.data(),ai.size()},br{"B",bi.data(),bi.size()};
        SessionView av{demoSprites(),ar,{},"Alice",{50000,"OWL",5},true,70,"game-a"};
        SessionView bv{demoSprites(),br,{},"Bob",{60000,"CAT",5},true,70,"game-b"};
        WalkerGame ga(av),gb(bv);
        ga.observeTime({22000,9,0});gb.observeTime({22000,9,0});ga.addSteps(1500);gb.addSteps(500);
        auto enter=[](WalkerGame& game){
            check(game.screen()==Screen::Home,"home");
            game.press(Button::Confirm);game.press(Button::Confirm);game.press(Button::Confirm);
            check(game.peerRequested(),"real Connect trainer request");
        };
        enter(ga);enter(gb);
        std::optional<WalkerCheckpoint> savedA,savedB;
        bool failAfter=true;
        auto saveA=[&]{savedA=ga.checkpoint();return savedA.has_value();};
        auto saveB=[&]{savedB=gb.checkpoint();if(failAfter&&gb.peers().giftCount()){failAfter=false;return false;}return savedB.has_value();};
        PeerExtensions ext;std::uint8_t roster[]={41,42,43};
        check(ext.append("future:trainer",2,roster,sizeof(roster)),"future extension");
        const auto rootA=(temp.path/"core-a").string(),rootB=(temp.path/"core-b").string();
        {
            WalkerPeerExchange ca(ga,rootA,scope,saveA),cb(gb,rootB,scope,saveB,{},ext);
            check(ca.initialize()&&cb.initialize(),"initialize real core encounter");
            Pair link;auto x=ca.connect(*link.sender.pairedLink(),PairSide::Sender),y=cb.connect(*link.receiver.pairedLink(),PairSide::Receiver);
            check(x&&y,"attach core game to shared secure link");
            until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Review&&y->state()==PeerExchangeState::Review;},"core review");
            check(!ga.peers().giftCount()&&!gb.peers().giftCount(),"no core reward before consent");
            check(x->approve(now())&&y->approve(now()),"core dual consent");
            until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Error||y->state()==PeerExchangeState::Error;},"checkpoint receipt interruption");
            check(savedB&&savedB->peer.giftCount()==1,"interrupted core receipt retained reward checkpoint");
        }
        check(savedA&&savedB&&ga.restore(*savedA)&&gb.restore(*savedB),"simulate restart exact saved checkpoints");
        ga.addSteps(1000);gb.addSteps(1000);enter(ga);enter(gb);
        {
            WalkerPeerExchange ca(ga,rootA,scope,saveA),cb(gb,rootB,scope,saveB,{},ext);
            check(ca.initialize()&&cb.initialize(),"core reconnect");
            Pair link;auto y=cb.connect(*link.sender.pairedLink(),PairSide::Sender),x=ca.connect(*link.receiver.pairedLink(),PairSide::Receiver);
            until([&]{link.tick();x->tick(now());y->tick(now());return x->state()==PeerExchangeState::Review&&y->state()==PeerExchangeState::Review;},"core recovery review");
            check(x->approve(now())&&y->approve(now()),"core reconfirm");
            until([&]{link.tick();x->tick(now());y->tick(now());check(x->state()!=PeerExchangeState::Error&&y->state()!=PeerExchangeState::Error,"core recovery healthy");
                return x->state()==PeerExchangeState::Complete&&y->state()==PeerExchangeState::Complete;},"core recovery complete");
            check(ga.peers().giftCount()==1&&gb.peers().giftCount()==1&&ga.peers().metCount==1&&gb.peers().metCount==1,
                "one gift and one daily record per actual core");
            check(ga.peers().history[0].extensions.find("future:trainer",2).size==3,"exact opaque record persists in real checkpoint");
        }
    }
    std::cout<<"Trainer peer exchange: mutual consent, frozen snapshots, role-independent recovery, once-only receipts, optional extensions passed.\n";
}
