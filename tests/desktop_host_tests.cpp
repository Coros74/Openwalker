#include "host_departure.hpp"
#include "host_return.hpp"
#include "lan_interfaces.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/host/save_file.hpp"
#include "pwx/transport/handoff_file_store.hpp"
#include <cstdlib>
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace pwx;
namespace fs=std::filesystem;
void check(bool ok,const char* stage,const std::string& why={}){
    if(!ok){std::cerr<<stage<<": "<<why<<'\n';std::exit(1);}
}
using namespace transport;
std::uint64_t now(){
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
template<class F> void waitFor(F f,const char* message){
    const auto until=now()+10000;
    do{
        if(f())return;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }while(now()<until);
    check(false,message);
}
struct Pair {
    ConnectionPilot send,receive;
    explicit Pair(ReceivePurpose purpose):send(purpose),receive(purpose){
        constexpr std::uint32_t ip=0x7f000001,mask=0xff000000;
        check(receive.startReceive(ip,mask,0,"Test receiver",now()),"open localhost receiver",receive.message());
        check(send.startBrowse(ip,mask,now()),"open localhost sender",send.message());
        check(receive.receiverEndpoint()&&send.connect(*receive.receiverEndpoint(),now()),"direct loopback");
        waitFor([&]{tick();return send.state()==PilotState::Confirm&&receive.state()==PilotState::Confirm;},"both codes available");
        check(send.pairingCode()&&send.pairingCode()==receive.pairingCode(),"compare exact codes");
        check(send.approve(now())&&receive.approve(now()),"mutual explicit approval");
        waitFor([&]{tick();return send.state()==PilotState::Paired&&receive.state()==PilotState::Paired;},"both peers paired");
    }
    void tick(){
        send.tick(now());receive.tick(now());
        check(send.state()!=PilotState::Error&&receive.state()!=PilotState::Error,"pair healthy",
              send.message()+" / "+receive.message());
    }
};
int main(int argc,char** args){
    if(argc!=3)return 2;
    for(const auto& a:desktop::localLanInterfaces())
        check(a.broadcast==(a.address|~a.mask)&&(a.address>>24)!=127,"discovery bound to a real LAN adapter");
    std::string error;
    const auto source=fs::path(args[1]),root=fs::path(args[2]);
    auto before=host::readHgssSaveFile(source.string(),error);
    check(bool(before),"fixture",error);
    auto p=desktop::HgssSelection::open(source,error);
    check(p&&p->preview().game=="HeartGold"&&p->filename()=="playthrough.sav7","open numbered save",error);
    check(!p->reviewDeparture(error)&&!fs::exists(root),"no implicitly selected departure");
    check(!p->choosePokemon({1,2},error),"egg rejected",error);
    check(!p->chooseRoute(26,error)&&!p->reviewDeparture(error),"locked course rejected");
    const auto* m=p->choosePokemon({18,30},error);
    check(m&&m->species==25&&m->level==25,"choose boxed Pokemon",error);
    const auto* route=p->chooseRoute(0,error);
    check(route&&route->id==0&&!route->name.empty(),"choose unlocked course",error);
    const auto review=p->reviewDeparture(error);
    check(review&&review->display.species==25&&!fs::exists(root),"read-only review",error);
    auto paths=desktop::DesktopHostPaths::create(root,error);
    check(bool(paths),"create per-user data roots",error);
    host::NativeDepartureOptions options{};
    options.selected={99,99};options.course=999;options.encounterSeed=18;options.noSleep=true;
    auto departure=p->prepareApprovedDeparture(*paths,options,error);
    check(bool(departure),"immutable staged departure",error);
    auto parsed=parseWalkSession(departure->sessionDocument,error);
    check(parsed&&parsed->view().noSleep&&parsed->view().companion.species==25,"correct approved selection in session",error);
    check(host::readHgssSaveFile(source.string(),error)==before,"source unchanged by backup and staging");
    check(!fs::is_empty(fs::path(paths->backups))&&!fs::is_empty(fs::path(paths->journal)),"verified backup and journal reserved");
    auto handoff=desktop::HostDeparture::start(*paths,*departure,error);
    check(handoff&&handoff->record()&&handoff->record()->phase==transport::HandoffPhase::HostOffered,
        "exact persisted handoff draft",error);
    check(!handoff->approveSaveWrite(0,error),"unpaired/unreviewed publication blocked");
    check(!desktop::HostDeparture::reopen(*paths,"../backup",error),"path syntax never accepted as an opaque ID");
    handoff.reset();
    auto reopened=desktop::HostDeparture::reopen(*paths,departure->transaction.id,error);
    check(reopened&&reopened->record()->offer.document==departure->sessionDocument,
        "restart preserves reviewed session",error);
    {
        std::fstream changed(source,std::ios::binary|std::ios::in|std::ios::out);
        changed.seekp(0x3ffff);
        changed.put(static_cast<char>((*before)[0x3ffff]^1));
        check(bool(changed),"modify disposable fixture");
    }
    check(!p->prepareApprovedDeparture(*paths,options,error)&&error.find("Source changed")!=std::string::npos,
        "stale reviewed save rejected",error);
    {
        std::ofstream restore(source,std::ios::binary|std::ios::trunc);
        restore.write(reinterpret_cast<const char*>(before->data()),static_cast<std::streamsize>(before->size()));
        check(bool(restore),"restore disposable source fixture");
    }
    Pair outbound(ReceivePurpose::Walk);
    HandoffFileStore walkerStore((root/"fixture-walker").string(),PairSide::Receiver);
    check(walkerStore.load()==HandoffStoreStatus::Empty,"walker starts empty");
    StrollHandoff walker(PairSide::Receiver,walkerStore.persistence());
    DepartureExchange receiver(*outbound.receive.pairedLink(),PairSide::Receiver,walker);
    check(reopened->attach(*outbound.send.pairedLink()),"attach paired departure");
    waitFor([&]{
        outbound.tick();
        const auto receiving=receiver.tick(now());
        if(receiving==DepartureState::ReviewOffer)
            check(receiver.offeredSession(error)&&receiver.acceptOffer(now()),"walker independently accepts offer",error);
        const auto sending=reopened->tick(now());
        check(sending!=DepartureState::Error&&receiving!=DepartureState::Error,"departure healthy");
        return sending==DepartureState::ReviewCommit;
    },"separate save-write review");
    check(host::readHgssSaveFile(source.string(),error)==before,"neither pairing nor acceptance writes the save");
    check(reopened->approveSaveWrite(now(),error),"approved exact native save write",error);
    waitFor([&]{
        outbound.tick();
        const auto s=reopened->tick(now());
        const auto r=receiver.tick(now());
        return s==DepartureState::Complete&&r==DepartureState::Complete;
    },"walker activated after verification");
    reopened->detach();
    check(walker.activeSession(error)!=nullptr,"real session activated",error);
    auto departed=host::readHgssSaveFile(source.string(),error);
    check(departed&&departed!=before,"save changed only when approved",error);
    auto moved=source.parent_path()/"moved.sav";
    fs::rename(source,moved);
    std::optional<ReturnMessage> frozen,verifiedReceipt;
    std::optional<std::vector<std::uint8_t>> published;
    {
        Pair returning(ReceivePurpose::Return);
        auto local=desktop::HgssSelection::open(moved,error);
        check(bool(local),"choose moved save for return",error);
        desktop::HostReturn incoming(*paths,*returning.receive.pairedLink(),std::move(local),{2026,12,17});
        ReturnChannel peer(*returning.send.pairedLink(),PairSide::Sender);
        auto offer=makeReturnOffer(*walker.record(),ReturnResults{320,6,{},{},{}});
        check(offer&&peer.queue(*offer,now()),"send authenticated results");
        frozen=offer;
        waitFor([&]{returning.tick();incoming.tick(now());return incoming.state()==desktop::HostReturnState::Review;},"return review against moved save");
        check(incoming.review()&&incoming.review()->summary.wattsAdded==6&&host::readHgssSaveFile(moved.string(),error)==departed,
            "review shows exact native changes and writes nothing");
        check(incoming.approveSaveWrite(now()),"explicitly publish verified return",incoming.error());
        std::optional<ReturnMessage> savedReceipt;
        waitFor([&]{
            returning.tick();incoming.tick(now());
            if(auto receipt=peer.tick(now()))savedReceipt=std::move(receipt);
            return savedReceipt&&incoming.state()==desktop::HostReturnState::Complete;
        },"verified return receipt");
        check(verifyReturnReceipt(*walker.record(),*offer,*savedReceipt),"walker authenticates the exact return");
        verifiedReceipt=savedReceipt;
        published=host::readHgssSaveFile(moved.string(),error);
        check(published&&published==std::optional<std::vector<std::uint8_t>>(incoming.review()->summary.image),"return image matches approval");
    }
    {
        Pair retry(ReceivePurpose::Return);
        desktop::HostReturn incoming(*paths,*retry.receive.pairedLink(),std::nullopt,{2026,12,17});
        ReturnChannel peer(*retry.send.pairedLink(),PairSide::Sender);
        check(frozen&&peer.queue(*frozen,now()),"reconnect without a chosen save");
        bool got=false;
        waitFor([&]{
            retry.tick();incoming.tick(now());
            if(auto receipt=peer.tick(now())){
                check(encodeReturn(*receipt)==encodeReturn(*verifiedReceipt),"identical committed receipt");got=true;
            }
            return got&&incoming.state()==desktop::HostReturnState::Complete;
        },"verified receipt can replay without a new save-write review");
        check(host::readHgssSaveFile(moved.string(),error)==published,"receipt replay does not duplicate rewards",error);
    }
    std::cout<<"Desktop host save selection, verified backup, stale-source rejection, and real TLS departure/return passed.\n";
}
