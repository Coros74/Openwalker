#include "pwx/transport/departure_exchange.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/transport/stroll_handoff.hpp"
#include "pwx/transport/handoff_file_store.hpp"
#include "pwx/host/save_file.hpp"
#include "pwx/host/save_transaction.hpp"
#include "pwx/host/native_departure.hpp"
#include "pwx/host/native_return.hpp"
#include "pwx/hgss/routes.hpp"
#include <filesystem>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>
using namespace pwx;
using namespace pwx::transport;
namespace {
void check(bool ok,const char* why){if(!ok){std::cerr<<"FAIL: "<<why<<'\n';std::exit(1);}}
std::uint64_t now(){return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count());}
struct Journal {
    std::vector<std::uint8_t> bytes;
    bool failBefore=false,failAfter=false;
    unsigned writes=0;
    bool save(const HandoffRecord& r){
        if(failBefore)return false;
        auto encoded=encodeHandoffRecord(r);check(encoded.has_value(),"valid private record");
        auto decoded=decodeHandoffRecord(encoded->data(),encoded->size());check(decoded&&decoded->phase==r.phase,"journal codec readback");
        bytes=std::move(*encoded);++writes;return !failAfter;
    }
    HandoffPersist persist(){return [this](const HandoffRecord& r){return save(r);};}
    std::unique_ptr<StrollHandoff> restart(PairSide side){
        auto out=std::make_unique<StrollHandoff>(side,persist());
        if(!bytes.empty()){
            auto record=decodeHandoffRecord(bytes.data(),bytes.size());
            check(record&&out->restore(*record),"restart from serialized durable record");
        }
        return out;
    }
};
namespace fs=std::filesystem;
struct DiskJournal {
    fs::path directory;
    std::unique_ptr<HandoffFileStore> store;
    explicit DiskJournal(fs::path path):directory(std::move(path)){}
    std::unique_ptr<StrollHandoff> restart(PairSide side){
        store=std::make_unique<HandoffFileStore>(directory.string(),side);
        auto state=store->load();
        check(state==HandoffStoreStatus::Empty||state==HandoffStoreStatus::Ready,"load real file journal");
        auto out=std::make_unique<StrollHandoff>(side,store->persistence());
        if(store->current())check(out->restore(*store->current()),"restore actual durable handoff record");
        return out;
    }
};
struct TempDir {
    fs::path path;
    TempDir(){
        auto id=std::chrono::steady_clock::now().time_since_epoch().count();
        for(unsigned i=0;i<100;++i){
            auto p=fs::temp_directory_path()/("pwx-handoff-store-"+std::to_string(id)+"-"+std::to_string(i));
            if(fs::create_directory(p)){path=p;break;}
        }
        check(!path.empty(),"create private test directory");
    }
    ~TempDir(){if(!path.empty()){std::error_code e;fs::remove_all(path,e);}}
};
void writeBytes(const fs::path& path,const std::vector<std::uint8_t>& bytes){
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    check(out.good(),"write disposable crash simulation");
}
std::vector<std::uint8_t> readBytes(const fs::path& path){
    std::ifstream file(path,std::ios::binary);check(file.good(),"read crash fixture");
    return {std::istreambuf_iterator<char>(file),{}};
}
struct Pair {
    LanTcpListener listener;
    LanTcp left,right;
    SecureLink sender,receiver;
    HandoffChannel host,walker;
    Pair(ReceivePurpose purpose=ReceivePurpose::Walk):sender(left,PairSide::Sender,purpose),receiver(right,PairSide::Receiver,purpose),
        host(sender,PairSide::Sender),walker(receiver,PairSide::Receiver){
        check(listener.open(0x7f000001u,0),"loopback listen");
        auto ep=listener.localEndpoint();check(ep.has_value(),"listener address");
        auto state=left.connectTo(*ep,now(),0x7f000001u);
        check(state==ConnectStatus::Connecting||state==ConnectStatus::Connected,"connect");
        const auto deadline=now()+5000;
        while(now()<deadline){
            left.pollConnect(now());if(right.status()==ConnectStatus::Closed)listener.accept(right);
            if(left.status()==ConnectStatus::Connected&&right.status()==ConnectStatus::Connected)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(sender.start(now())&&receiver.start(now()),"TLS start");
    }
    void tick(){sender.tick(now());receiver.tick(now());}
    void pair(){
        const auto deadline=now()+7000;
        while(now()<deadline){
            tick();
            if(sender.status()==PairStatus::AwaitingUser&&receiver.status()==PairStatus::AwaitingUser)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        auto a=sender.code(),b=receiver.code();check(a&&b&&*a==*b,"same TLS exporter");
        check(sender.approve(*b,now())&&receiver.approve(*a,now()),"both confirm");
        while(now()<deadline){
            tick();
            if(sender.status()==PairStatus::Paired&&receiver.status()==PairStatus::Paired)return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(false,"pair deadline");
    }
    HandoffMessage transfer(const HandoffMessage& m,bool fromHost){
        auto& tx=fromHost?host:walker;auto& rx=fromHost?walker:host;
        check(tx.queue(m,now()),"queue authenticated role-specific message");
        const auto limit=now()+5000;
        while(now()<limit){
            tick();check(!tx.tick(now()),"unexpected reverse message");
            auto decoded=rx.tick(now());
            check(!tx.failed()&&!rx.failed(),"secure framed channel healthy");
            if(decoded){
                // Ensure sender's full frame is flushed before next message.
                while(tx.pending()&&now()<limit){tick();tx.tick(now());}
                check(!tx.pending(),"queued bytes flushed");
                return *decoded;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(false,"framed transfer deadline");return {};
    }
};
std::string sample(const char* path){
    std::ifstream file(path,std::ios::binary);std::string doc((std::istreambuf_iterator<char>(file)),{});
    auto index=doc.rfind('}');check(index!=std::string::npos,"example document");
    doc.insert(index,",\"transfer\":{\"schema\":1,\"walk_id\":\"0123456789abcdef0123456789abcdef\","
        "\"departure_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}");
    // Force multiple TLS records while staying well inside the session bound.
    doc.append(70000,' ');
    return doc;
}
Journal exchangeRoundtrip(const std::string& doc,bool abort,Journal walkerJournal={}){
    Journal hostJournal;
    auto host=hostJournal.restart(PairSide::Sender);
    auto walker=walkerJournal.restart(PairSide::Receiver);
    check(host->startHost(doc),"stage host transfer");
    unsigned commits=0;
    // First connection confirms and prepares; restart both processes before commit.
    for(int attempt=0;attempt!=2;++attempt){
        ConnectionPilot sender(ReceivePurpose::Walk),receiver(ReceivePurpose::Walk);
        constexpr auto ip=0x7f000001u,mask=0xff000000u;
        check(receiver.startReceive(ip,mask,ip,"Fixture receiver",now()),"walk receiver listen");
        check(sender.startBrowse(ip,mask,now()),"walk browse");
        const auto endpoint=receiver.receiverEndpoint();
        check(endpoint&&sender.connect(*endpoint,now()),"direct walk connection");
        auto limit=now()+10000;
        while(now()<limit){
            sender.tick(now());receiver.tick(now());
            if(sender.state()==PilotState::Confirm&&receiver.state()==PilotState::Confirm){
                check(sender.pairingCode()==receiver.pairingCode(),"compare walk pairing codes");
                check(sender.approve(now())&&receiver.approve(now()),"approve both sides of walk");
            }
            if(sender.pairedLink()&&receiver.pairedLink())break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(sender.pairedLink()&&receiver.pairedLink(),"walk secure connection");
        DepartureExchange outgoing(*sender.pairedLink(),PairSide::Sender,*host);
        DepartureExchange incoming(*receiver.pairedLink(),PairSide::Receiver,*walker);
        limit=now()+10000;
        bool reviewed=false,finished=false;
        while(now()<limit){
            sender.tick(now());receiver.tick(now());outgoing.tick(now());incoming.tick(now());
            check(outgoing.state()!=DepartureState::Error&&incoming.state()!=DepartureState::Error,"healthy exchange");
            if(incoming.state()==DepartureState::ReviewOffer){
                std::string why;
                check(attempt==0&&incoming.offeredSession(why)!=nullptr,"show new consent preview only once");
                check(!walker->record()&&!walker->activeSession(why),"preview is not persisted or active");
                check(incoming.acceptOffer(now()),"accept the reviewed offer");reviewed=true;
            }
            if(outgoing.state()==DepartureState::ReviewCommit){
                if(attempt==0){check(reviewed&&commits==0,"review does not publish");finished=true;break;}
                if(abort)check(outgoing.abortDeparture(now()),"explicit abort after restart");
                else check(outgoing.commitDeparture([&](const auto&,const auto&){
                    ++commits;return hostJournal.writes>=3&&host->record()->phase==HandoffPhase::HostCommitIntent;
                },now()),"commit after durable intent");
            }
            const auto done=abort?DepartureState::Aborted:DepartureState::Complete;
            if(outgoing.state()==done&&incoming.state()==done){finished=true;break;}
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(finished,"exchange finished");
        host=hostJournal.restart(PairSide::Sender);walker=walkerJournal.restart(PairSide::Receiver);
    }
    std::string why;
    check(commits==(abort?0u:1u),"native commit invoked only once and only on approval");
    check((walker->activeSession(why)!=nullptr)==!abort,"only commit enables gameplay");
    return walkerJournal;
}

}
int main(int argc,char** argv){
    check(argc==2||argc==3,"synthetic fixture path");
    const auto doc=sample(argv[1]);std::string error;
    exchangeRoundtrip(doc,false);
    auto cancelledJournal=exchangeRoundtrip(doc,true);
    auto nextDoc=doc;
    const auto idPosition=nextDoc.find("0123456789abcdef0123456789abcdef");
    check(idPosition!=std::string::npos,"first test walk ID present");
    nextDoc.replace(idPosition,32,"ffffffffffffffffffffffffffffffff");
    // An existing cancelled record must not auto-accept or block the new
    // offer. The normal preview/assertions require a fresh explicit review.
    exchangeRoundtrip(nextDoc,false,std::move(cancelledJournal));
    Journal h,w;auto host=h.restart(PairSide::Sender),walker=w.restart(PairSide::Receiver);
    check(!host->startHost("{}")&&!walker->startHost(doc),"invalid or receiver host creation rejected");
    check(host->startHost(doc),"validated host session staged, not published");
    check(host->record()->phase==HandoffPhase::HostOffered,"host offered durable");
    auto offer=host->offer();check(offer.has_value()&&!host->decision(),"offer but no activation proof");
    auto frame=encodeHandoff(*offer);check(frame&&frame->size()>kStreamChunkLimit,"large bounded frame");
    check(decodeHandoff(frame->data(),frame->size())->document==doc,"full binary framing");
    auto corrupt=*frame;corrupt[6]=0xff;check(!decodeHandoff(corrupt.data(),corrupt.size()),"oversized frame length");
    corrupt=*frame;corrupt[4]=2;check(!decodeHandoff(corrupt.data(),corrupt.size()),"unsupported version");
    corrupt=*frame;corrupt[5]=99;check(!decodeHandoff(corrupt.data(),corrupt.size()),"unknown kind");
    corrupt=*frame;corrupt.back()='x';check(!decodeHandoff(corrupt.data(),corrupt.size()),"document digest mismatch");
    check(!decodeHandoff(frame->data(),frame->size()-1),"truncated frame rejected");
    corrupt=*frame;corrupt.push_back(0);check(!decodeHandoff(corrupt.data(),corrupt.size()),"trailing bytes rejected");
    auto wrong=*offer;wrong.walkId[0]='a';check(!encodeHandoff(wrong),"walk ID bound to real session");
    wrong=*offer;wrong.document.append(kMaxSessionBytes,' ');check(!encodeHandoff(wrong),"oversized document");
    unsigned nativeMutations=0,nativeCalls=0;
    HandoffCommit commit=[&](const std::string& id,const std::string& hash){
        check(id==offer->walkId&&hash==offer->departureHash,"native journal receives exact ID/hash");
        ++nativeCalls;if(!nativeMutations)++nativeMutations;return true;
    };
    check(!host->authorizeCommit()&&!host->commit(commit)&&!nativeCalls,"no commit before durable receiver prepare/confirmation");
    {
        Pair pair;
        check(!pair.host.queue(*offer,now()),"no payload before pairing");pair.pair();
        check(!pair.walker.queue(*offer,now()),"receiver cannot send host frame");
        auto received=pair.transfer(*offer,true);
        check(received.document==doc,"large encrypted session exact");
        w.failBefore=true;
        check(!walker->prepareWalker(received)&&walker->storageFailed()&&!walker->activeSession(error),"failed prepare is not acknowledged");
        w.failBefore=false;walker=w.restart(PairSide::Receiver);
        auto prepared=walker->prepareWalker(received);
        check(prepared&&walker->record()->phase==HandoffPhase::WalkerPrepared&&!walker->activeSession(error),"prepared walker cannot play");
        // Reconstruct from persisted bytes before sending its prepare receipt.
        walker=w.restart(PairSide::Receiver);
        prepared=walker->prepareWalker(received);check(prepared.has_value(),"resend exact nonce after restart");
        check(host->acceptPrepared(pair.transfer(*prepared,false)),"prepared receipt bound to same offer");
        check(!host->decision()&&!host->commit(commit)&&!nativeCalls,"host must still explicitly authorize");
        auto torn=h.bytes;torn[4]=static_cast<std::uint8_t>(HandoffPhase::HostCommitted);
        check(!decodeHandoffRecord(torn.data(),torn.size()),"corrupt prepared phase cannot become committed");
        check(host->authorizeCommit()&&!host->cancelHost(),"durable irreversible intent");
    }
    // Connection lost after commit intent: finish locally once, but receipt
    // remains locked until reconnect proves the same receiver.
    host=h.restart(PairSide::Sender);
    check(!host->decision()&&!host->cancelHost(),"after intent restart cannot cancel or expose proof");
    check(!host->commit([](const auto&,const auto&){return false;}),"native failure remains pending");
    h.failAfter=true;check(!host->commit(commit)&&host->storageFailed()&&nativeMutations==1,"durable native commit but uncertain host record write");
    h.failAfter=false;host=h.restart(PairSide::Sender);
    check(host->record()->phase==HandoffPhase::HostCommitted&&!host->decision(),"recover durable committed stage without reapplying");
    walker=w.restart(PairSide::Receiver);
    {
        Pair pair;pair.pair();
        auto received=pair.transfer(*host->offer(),true);
        auto prepared=walker->prepareWalker(received);check(prepared.has_value(),"prepared resume");
        auto wrongPeer=*prepared;wrongPeer.receiverToken[0]^=1;
        check(!host->acceptPrepared(wrongPeer)&&!host->decision(),"wrong receiver nonce cannot get activation proof");
        check(host->acceptPrepared(pair.transfer(*prepared,false)),"same receiver proved possession");
        auto activation=host->decision();check(activation&&activation->kind==HandoffKind::Activate,"activation after verified native commit");
        auto transposed=*activation;transposed.kind=HandoffKind::Abort;
        check(!encodeHandoff(transposed)&&!walker->applyDecision(transposed),"activation proof cannot authorize cancellation");
        auto forged=*activation;forged.proof[0]^=1;
        check(!walker->applyDecision(forged),"forged proof rejected");
        w.failBefore=true;
        check(!walker->applyDecision(pair.transfer(*activation,true))&&walker->storageFailed(),"activation not acknowledged before persistence");
        w.failBefore=false;walker=w.restart(PairSide::Receiver);
        check(!walker->activeSession(error),"failed write leaves walker prepared");
        // Connection context must be recreated before receiving any decision.
        check(!walker->applyDecision(*activation),"no unsolicited activation on fresh connection");
        auto again=walker->prepareWalker(received);check(again.has_value(),"reconfirm same offer");
        w.failAfter=true;
        check(!walker->applyDecision(*activation)&&walker->storageFailed(),"uncertain activation record freezes live machine");
        w.failAfter=false;
    }
    walker=w.restart(PairSide::Receiver);host=h.restart(PairSide::Sender);
    check(walker->activeSession(error)!=nullptr,"durably activated session survives restart");
    check(!host->decision(),"new TLS link must prove receiver again");
    {
        Pair pair;pair.pair();
        auto prep=walker->prepareWalker(pair.transfer(*host->offer(),true));
        check(prep&&host->acceptPrepared(pair.transfer(*prep,false)),"resume after lost activation ACK");
        auto ack=walker->applyDecision(pair.transfer(*host->decision(),true));
        check(ack&&ack->kind==HandoffKind::Activated,"idempotent activation response");
        check(host->acceptAcknowledgment(pair.transfer(*ack,false))&&host->record()->phase==HandoffPhase::HostDone,"durable final ACK");
        check(host->acceptAcknowledgment(*ack),"ACK replay harmless");
        check(!host->commit(commit)&&nativeCalls==1&&nativeMutations==1,"completed handoff cannot commit twice");
    }
    // A new unrelated offer cannot replace an active or pending walker.
    Journal other;auto rogue=other.restart(PairSide::Sender);
    check(rogue->startHost(doc)&&!walker->prepareWalker(*rogue->offer()),"same walk ID with different commitment rejected");
    auto badRecord=w.bytes;badRecord[4]=static_cast<std::uint8_t>(HandoffPhase::HostCommitted);
    check(!decodeHandoffRecord(badRecord.data(),badRecord.size()),"transposed private journal rejected");
    // If the native commit succeeds but recording HostCommitted definitely
    // fails, re-run the exact idempotent callback under the original intent.
    Journal h2,w2;auto host2=h2.restart(PairSide::Sender),walk2=w2.restart(PairSide::Receiver);
    check(host2->startHost(doc),"second fixture");
    auto prep2=walk2->prepareWalker(*host2->offer());
    check(prep2&&host2->acceptPrepared(*prep2)&&host2->authorizeCommit(),"second intent");
    h2.failBefore=true;check(!host2->commit(commit)&&host2->storageFailed(),"native commit with failed record");
    h2.failBefore=false;host2=h2.restart(PairSide::Sender);
    check(host2->record()->phase==HandoffPhase::HostCommitIntent&&host2->commit(commit)&&nativeCalls==3&&nativeMutations==1,"exact idempotent native callback retry");

    Journal hc,wc;auto cancel=hc.restart(PairSide::Sender),cancelled=wc.restart(PairSide::Receiver);
    check(cancel->startHost(doc),"cancel fixture");
    auto pending=cancelled->prepareWalker(*cancel->offer());check(pending.has_value(),"receiver prepared before ACK lost");
    check(cancel->cancelHost()&&!cancel->authorizeCommit()&&!cancel->commit(commit),"host cancels before intent");
    cancel=hc.restart(PairSide::Sender);cancelled=wc.restart(PairSide::Receiver);
    pending=cancelled->prepareWalker(*cancel->offer());
    check(pending&&cancel->acceptPrepared(*pending),"recover pending cancellation on reconnect");
    auto abort=cancel->decision();check(abort&&abort->kind==HandoffKind::Abort,"host abort decision");
    auto switched=*abort;switched.kind=HandoffKind::Activate;
    check(!encodeHandoff(switched)&&!cancelled->applyDecision(switched),"abort secret cannot activate walk");
    auto ack=cancelled->applyDecision(*abort);
    check(ack&&cancel->acceptAcknowledgment(*ack)&&cancel->record()->phase==HandoffPhase::HostCancelDone&&
        !cancelled->activeSession(error),"cancel tombstone, no gameplay");
    check(!cancel->authorizeCommit()&&!cancel->commit(commit),"cancelled host cannot ever commit");
    {
        Pair diagnostic(ReceivePurpose::Diagnostic);diagnostic.pair();
        check(!diagnostic.host.queue(*offer,now()),"diagnostic pairing cannot carry departure");
        diagnostic.host.tick(now());check(diagnostic.host.failed(),"wrong-purpose channel fails closed");
    }
    {
        Pair pair;pair.pair();
        auto invalid=*frame;invalid.resize(kHandoffHeader);invalid[6]=0xff;
        check(pair.sender.queueWrite(invalid.data(),invalid.size()),"malformed header test injection");
        const auto deadline=now()+3000;
        while(now()<deadline&&!pair.walker.failed()){pair.tick();pair.walker.tick(now());}
        check(pair.walker.failed(),"oversized incoming header closes TLS without allocation");
    }
    {
        Pair pair;pair.pair();
        auto raw=encodeHandoff(*pending);check(raw.has_value(),"prepared control codec");
        check(pair.sender.queueWrite(raw->data(),raw->size()),"wrong direction test injection");
        const auto deadline=now()+3000;
        while(now()<deadline&&!pair.walker.failed()){pair.tick();pair.walker.tick(now());}
        check(pair.walker.failed(),"wrong-direction incoming valid control closes TLS");
    }
    {
        Pair pair;pair.pair();
        check(pair.sender.queueWrite(frame->data(),1),"partial header injection");
        const auto limit=now()+2000;
        while(pair.sender.pendingWrite()&&now()<limit)pair.tick();
        for(int i=0;i<10;++i){pair.tick();pair.walker.tick(now());std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        pair.walker.tick(now()+30001);
        check(pair.walker.failed(),"partial frame timeout closes link");
    }
    {
        TempDir temp;
        const auto root=temp.path;
        DiskJournal diskHost(root/"host"),diskWalker(root/"walker");
        auto sh=diskHost.restart(PairSide::Sender),sw=diskWalker.restart(PairSide::Receiver);
        // Save generation zero, then clone just the synthetic private state
        // into independent crash fixtures for each interruption scenario.
        check(sh->startHost(doc),"persist actual host offer");
        const auto originalData=readBytes(diskHost.directory/"g0000.dat");
        const auto originalMarker=readBytes(diskHost.directory/"g0000.c0");
        auto fixture=[&](const char* name,bool marker){
            auto dir=root/name;check(fs::create_directory(dir),"create crash fixture");
            writeBytes(dir/"g0000.dat",originalData);
            if(marker)writeBytes(dir/"g0000.c0",originalMarker);
            return dir;
        };
        auto intact=fixture("intact-unmarked",false);
        HandoffFileStore intactStore(intact.string(),PairSide::Sender);
        check(intactStore.load()==HandoffStoreStatus::NeedsRecovery&&!intactStore.current(),"intact unmarked tail is uncertain");
        check(intactStore.recoverTail()==HandoffStoreStatus::Ready&&intactStore.current()->phase==HandoffPhase::HostOffered,
              "seal same intact candidate after restart");
        check(readBytes(intact/"g0000.dat")==originalData,"never overwrite candidate");
        auto tornMarker=fixture("torn-marker",false);
        auto prefix=originalMarker;prefix.resize(17);writeBytes(tornMarker/"g0000.c0",prefix);
        HandoffFileStore markerStore(tornMarker.string(),PairSide::Sender);
        check(markerStore.load()==HandoffStoreStatus::NeedsRecovery&&!markerStore.current(),"partial receipt not accepted");
        check(markerStore.recoverTail()==HandoffStoreStatus::Ready&&readBytes(tornMarker/"g0000.c0")==prefix&&
              fs::exists(tornMarker/"g0000.c1"),"retry marker exclusively without overwriting torn prefix");
        auto corruptMarker=fixture("corrupt-marker",true);
        auto badMarker=originalMarker;badMarker.back()^=1;writeBytes(corruptMarker/"g0000.c0",badMarker);
        HandoffFileStore markerBad(corruptMarker.string(),PairSide::Sender);
        check(markerBad.load()==HandoffStoreStatus::Error&&markerBad.recoverTail()==HandoffStoreStatus::Error&&!markerBad.current(),
              "corrupt complete receipt fails closed");
        auto damaged=fixture("damaged-committed",true);
        auto badData=originalData;badData[30]^=1;writeBytes(damaged/"g0000.dat",badData);
        HandoffFileStore damagedStore(damaged.string(),PairSide::Sender);
        check(damagedStore.load()==HandoffStoreStatus::Error&&damagedStore.recoverTail()==HandoffStoreStatus::Error&&!damagedStore.current(),
              "committed generation damaged: never fall back");
        auto partial=fixture("torn-data",true);
        writeBytes(partial/"g0001.dat",{1,2,3});
        HandoffFileStore partialStore(partial.string(),PairSide::Sender);
        check(partialStore.load()==HandoffStoreStatus::NeedsRecovery&&!partialStore.current(),"torn data tail requires explicit recovery");
        check(partialStore.recoverTail()==HandoffStoreStatus::Ready&&partialStore.current()->phase==HandoffPhase::HostOffered&&
              readBytes(partial/"g0001.dat")==std::vector<std::uint8_t>({1,2,3})&&fs::exists(partial/"g0001.s0"),
              "seal torn never-committed tail as skipped");
        StrollHandoff partialMachine(PairSide::Sender,partialStore.persistence());
        check(partialMachine.restore(*partialStore.current())&&partialMachine.cancelHost()&&fs::exists(partial/"g0002.c0"),
              "chain valid entries across preserved skipped generation");
        auto detached=fixture("detached",true);writeBytes(detached/"g0001.c0",originalMarker);
        HandoffFileStore detachedStore(detached.string(),PairSide::Sender);
        check(detachedStore.load()==HandoffStoreStatus::Error,"detached marker and missing generation rejected");
        HandoffFileStore wrongRole(diskHost.directory.string(),PairSide::Receiver);
        check(wrongRole.load()==HandoffStoreStatus::Error,"role-specific journal");
        HandoffFileStore stale(diskHost.directory.string(),PairSide::Sender);
        check(stale.load()==HandoffStoreStatus::Ready,"stale reader starts valid");
        auto old=*stale.current();
        auto ready=sw->prepareWalker(*sh->offer());check(ready&&sh->acceptPrepared(*ready),"durably prepared both devices");
        check(!stale.save(old)&&!stale.current(),"stale writer rejected even on previously valid record");
        auto impossible=*sh->record();impossible.phase=HandoffPhase::HostCommitted;
        check(!diskHost.store->save(impossible),"validly encoded but nonmonotonic phase rejected");
        sh=diskHost.restart(PairSide::Sender);sw=diskWalker.restart(PairSide::Receiver);
        ready=sw->prepareWalker(*sh->offer());check(ready&&sh->acceptPrepared(*ready)&&sh->cancelHost(),"cancel before native intent");
        auto abort=sh->decision();check(abort.has_value(),"cancel proof available");
        auto ack=sw->applyDecision(*abort);check(ack&&sh->acceptAcknowledgment(*ack),"durable cancellation acknowledged");
        // Start a different ID only after terminal cancellation; the old
        // record stays usable for idempotent cancellation retries.
        std::string nextDoc=doc;auto at=nextDoc.find("0123456789abcdef0123456789abcdef");
        check(at!=std::string::npos,"sample walk id");nextDoc.replace(at,32,"99999999999999999999999999999999");
        StrollHandoff newHost(PairSide::Sender,diskHost.store->persistence());
        StrollHandoff newWalker(PairSide::Receiver,diskWalker.store->persistence());
        check(newHost.startHost(nextDoc),"new walk after verified cancellation");
        ready=newWalker.prepareWalker(*newHost.offer());check(ready&&newHost.acceptPrepared(*ready),"new receiver after cancellation");
        auto tomb=diskWalker.store->cancelledTombstone(old.offer.walkId);
        check(tomb&&tomb->phase==HandoffPhase::WalkerCancelled,"previous cancellation tombstone retained");
        check(!newWalker.prepareWalker(*sh->offer()),"old offer cannot replace pending walker");
        check(newHost.authorizeCommit()&&newHost.commit([](const auto&,const auto&){return true;}),"new walk committed");
        ack=newWalker.applyDecision(*newHost.decision());
        check(ack&&newHost.acceptAcknowledgment(*ack)&&newWalker.activeSession(error),"new receiver active");
        StrollHandoff bypass(PairSide::Receiver,diskWalker.store->persistence());
        check(!bypass.prepareWalker(*sh->offer()),"store independently rejects fresh machine over active walker");
        sw=diskWalker.restart(PairSide::Receiver);
        check(sw->activeSession(error)&&sw->record()->offer.walkId=="99999999999999999999999999999999",
              "restart active record preserves exact session identity");
        // Interrupt the final activation marker. Recovery must promote
        // that same exact active record, not roll back to WalkerPrepared.
        const auto activeMarker=diskWalker.directory/"g0003.c0";
        auto activePrefix=readBytes(activeMarker);activePrefix.resize(12);writeBytes(activeMarker,activePrefix);
        HandoffFileStore uncertainActive(diskWalker.directory.string(),PairSide::Receiver);
        check(uncertainActive.load()==HandoffStoreStatus::NeedsRecovery&&!uncertainActive.current(),"uncertain activation does not expose previous phase");
        check(uncertainActive.recoverTail()==HandoffStoreStatus::Ready&&uncertainActive.current()->phase==HandoffPhase::WalkerActive,
              "seal same active record after torn receipt");
        // Corrupt a later committed generation, retaining earlier valid ones.
        const auto last=diskWalker.directory/"g0003.dat";
        auto later=readBytes(last);later.back()^=1;writeBytes(last,later);
        HandoffFileStore corrupted(diskWalker.directory.string(),PairSide::Receiver);
        check(corrupted.load()==HandoffStoreStatus::Error&&!corrupted.current(),"damaged active phase cannot roll back to prepared");
        std::cout<<"File-backed private handoff journal, torn tails, monotonic phases, stale writers and replay tombstones passed.\n";
    }
    if(argc==3){
        // The Python harness generates this independent fixture, never an
        // original player save. Publish only a separate disposable copy.
        namespace fs=std::filesystem;
        namespace hg=pwx::host;
        const fs::path fixture=argv[2],root=fixture.parent_path();
        const auto copy=root/"remote-host-copy.sav";
        check(fs::copy_file(fixture,copy),"disposable host save copy");
        auto before=hg::readHgssSaveFile(copy.string(),error);
        check(before.has_value(),"read native fixture");
        auto preview=hg::previewHgss(before->data(),before->size(),error);
        auto stage=hg::stageHgssDeparture(before->data(),before->size(),{18,30},0,error);
        check(preview&&stage,"native departure stage");
        // Host builder accepts actual selected artwork (synthetic here) and
        // retains the native return binding/seed privately.
        std::array<Shade,kPokemonWidth*kPokemonHeight> frameA{},frameB{};
        std::array<Shade,kSmallWidth*kSmallHeight> smallA{},smallB{};
        frameA.fill(Shade::Mid);frameB.fill(Shade::Light);smallA.fill(Shade::Ink);smallB.fill(Shade::Transparent);
        hg::NativeDepartureOptions opts;opts.selected={18,30};opts.course=0;opts.encounterSeed=123;
        opts.noSleep=true;opts.uncappedXp=true;opts.walkingFriendship=true;
        opts.creatureArt.companion.large={SpriteView{kPokemonWidth,kPokemonHeight,frameA.data(),frameA.size()},
            SpriteView{kPokemonWidth,kPokemonHeight,frameB.data(),frameB.size()}};
        opts.creatureArt.encounters[0].small={SpriteView{kSmallWidth,kSmallHeight,smallA.data(),smallA.size()},
            SpriteView{kSmallWidth,kSmallHeight,smallB.data(),smallB.size()}};
        // Contextual native restart only retires a verified unused draft.
        // Simulate separate actual host records including old, exposed,
        // changed-source and torn-marker cases; never use a personal save.
        {
            const auto journal=(root/"draft-journal").string(),backups=(root/"draft-backups").string();
            const auto source=root/"native-unused.sav";
            writeBytes(source,*before);
            auto draft=hg::prepareNativeDeparture(source.string(),journal,backups,*before,opts,error);
            check(draft.has_value(),"prepare unused native draft");
            DiskJournal disk(root/"draft-handoff");auto machine=disk.restart(PairSide::Sender);
            check(machine->startHost(draft->sessionDocument,draft->hostContextHash),"stage host draft");
            using Draft=hg::HgssDraftState;
            check(hg::hgssDraftState(draft->transaction)==Draft::Unknown&&
                !hg::retireNativeDraft(*machine->record(),journal,error),"legacy offered host cannot silently abandon");
            check(hg::markHgssDraftFresh(draft->transaction)&&
                hg::hgssDraftState(draft->transaction)==Draft::Fresh,"explicit durable fresh proof");
            auto mismatched=*machine->record();mismatched.hostContextHash.assign(64,'a');
            check(!hg::retireNativeDraft(mismatched,journal,error),"private draft context must match");
            auto stale=*before;stale[1]^=1;writeBytes(source,stale);
            check(!hg::retireNativeDraft(*machine->record(),journal,error)&&
                hg::hgssDraftState(draft->transaction)==Draft::Fresh,"changed save cannot start over");
            writeBytes(source,*before);
            check(hg::retireNativeDraft(*machine->record(),journal,error)&&
                hg::hgssDraftState(draft->transaction)==Draft::Retired&&
                hg::readHgssSaveFile(source.string(),error)==before,"unused native draft retired without source write");
            check(!hg::markHgssDraftExposed(draft->transaction),"retired draft cannot expose an offer");
            check(machine->cancelHost()&&machine->record()->phase==HandoffPhase::HostCancelled,
                "retirement seals a cancelled handoff tombstone");
            machine=disk.restart(PairSide::Sender);
            check(machine->record()->phase==HandoffPhase::HostCancelled&&
                hg::hgssDraftState(draft->transaction)==Draft::Retired,"retirement survives restart");
            check(hg::publishHgssTransaction(draft->transaction,error,{},[](const auto&,const auto&,const auto&){return true;})==
                hg::HgssPublication::Rejected&&hg::readHgssSaveFile(source.string(),error)==before,"retired native journal cannot publish even with a guard");
            auto second=hg::prepareNativeDeparture(source.string(),journal,backups,*before,opts,error);
            check(second.has_value(),"new transfer can stage after retirement");
            DiskJournal exposed(root/"draft-exposed-handoff");auto host=exposed.restart(PairSide::Sender);
            check(host->startHost(second->sessionDocument,second->hostContextHash)&&hg::markHgssDraftFresh(second->transaction),"fresh second draft");
            auto marker=fs::path(journal)/second->transaction.id/"draft-exposed-0";
            writeBytes(marker,{1});
            check(hg::hgssDraftState(second->transaction)==Draft::Exposed&&!hg::retireNativeDraft(*host->record(),journal,error),
                "torn exposure proof blocks local abandonment");
            check(hg::markHgssDraftExposed(second->transaction)&&!hg::retireNativeDraft(*host->record(),journal,error),
                "durably exposed draft requires existing peer recovery");
            auto third=hg::prepareNativeDeparture(source.string(),journal,backups,*before,opts,error);
            check(third&&hg::markHgssDraftFresh(third->transaction),"prepare third draft");
            DiskJournal retiring(root/"draft-retiring-handoff");auto unfinished=retiring.restart(PairSide::Sender);
            check(unfinished->startHost(third->sessionDocument,third->hostContextHash),"third host draft");
            writeBytes(fs::path(journal)/third->transaction.id/"draft-retired-0",{1});
            check(hg::hgssDraftState(third->transaction)==Draft::RetirePending&&!hg::markHgssDraftExposed(third->transaction),
                "torn retirement blocks exposure and commit");
            check(hg::retireNativeDraft(*unfinished->record(),journal,error)&&hg::hgssDraftState(third->transaction)==Draft::Retired,
                "verified fresh draft can finish interrupted retirement");
        }
        const auto journal=(root/"native-journal").string(),backups=(root/"backups").string();
        auto stale=*before;stale[1]^=1;writeBytes(copy,stale);
        check(!hg::prepareNativeDeparture(copy.string(),journal,backups,*before,opts,error)&&!fs::exists(journal),
              "stale preview prevents native preparation");
        writeBytes(copy,*before);
        auto badOpts=opts;badOpts.encounterSeed=86400;
        check(!hg::prepareNativeDeparture(copy.string(),journal,backups,*before,badOpts,error),"invalid native seed");
        badOpts=opts;badOpts.creatureArt.companion.large[1]={};
        check(!hg::prepareNativeDeparture(copy.string(),journal,backups,*before,badOpts,error)&&!fs::exists(journal),
              "incomplete art pair rejected before backup");
        const auto departure=hg::prepareNativeDeparture(copy.string(),journal,backups,*before,opts,error);
        check(departure.has_value(),"actual native departure builder");
        const auto& id=departure->transaction.id;const auto& hash=departure->departureHash;
        const auto& tx=departure->transaction;const auto& session=departure->sessionDocument;
        const auto& c=stage->companion;
        const auto digest=handoffSha256(stage->image.data(),stage->image.size());
        check(id.size()==32&&digest==hash&&departure->binding.originalPk4==stage->binding.originalPk4,
              "builder binds exact independently staged image and original Pokémon");
        check(hg::readHgssSaveFile(copy.string(),error)==before,"preparation never mutates source");
        const auto identity=hg::readHgssTransactionIdentity(journal,id,error);
        check(identity&&identity->sourcePath==copy.string()&&identity->id==id,"trusted source path recovered from journal");
        const auto inspected=hg::inspectHgssDepartureJournal(*identity,error);
        check(inspected&&inspected->recipe.remote&&inspected->recipe.remote->encounterSeed==opts.encounterSeed&&
            inspected->recipe.remote->uncappedXp&&inspected->recipe.remote->walkingFriendship&&
            inspected->binding.originalPk4==stage->binding.originalPk4,"private return context recovered from immutable journal");
        check(hg::publishHgssTransaction(tx,error)==hg::HgssPublication::Rejected,"remote departure cannot bypass binding guard");
        DiskJournal nativeHost(root/"host-handoff"),nativeWalker(root/"walker-handoff");
        auto gameHost=nativeHost.restart(PairSide::Sender),gameWalker=nativeWalker.restart(PairSide::Receiver);
        check(gameHost->startHost(session,departure->hostContextHash),"actual HGSS staged session");
        auto outgoing=encodeHandoff(*gameHost->offer());
        check(outgoing.has_value(),"real native offer encoded");
        const std::string wire(outgoing->begin(),outgoing->end());
        check(wire.find(copy.string())==std::string::npos&&wire.find(departure->hostContextHash)==std::string::npos,
              "local save path and private context never enter the wire");
        check(hg::commitNativeDeparture(*nativeHost.store,journal,id,hash,error)==hg::HgssPublication::Rejected,
              "no native commit before host intent");
        {
            Pair pair;pair.pair();
            auto ready=gameWalker->prepareWalker(pair.transfer(*gameHost->offer(),true));
            check(ready&&gameHost->acceptPrepared(pair.transfer(*ready,false)),"actual native session transferred and prepared");
            check(hg::readHgssSaveFile(copy.string(),error)==before&&!gameWalker->activeSession(error),"real save and walker unchanged until explicit commit");
            check(gameHost->authorizeCommit(),"actual host commit intent");
            check(hg::commitNativeDeparture(*nativeHost.store,journal,std::string(32,'a'),hash,error)==hg::HgssPublication::Rejected,
                  "wrong walk ID cannot authorize native write");
            check(hg::commitNativeDeparture(*nativeHost.store,journal,id,std::string(64,'a'),error)==hg::HgssPublication::Rejected,
                  "wrong native hash cannot authorize native write");
            // A separate local transaction with the same image and ID but
            // no private remote operation context cannot be substituted.
            auto falseRoot=(root/"unbound-native-journal").string();
            hg::HgssTransaction unbound{id,copy.string(),falseRoot};
            check(hg::prepareHgssTransaction(unbound,(root/"unbound-backup").string(),*before,
                hg::HgssDepartureRecipe{{18,30},0},error),"unbound synthetic native journal");
            check(hg::commitNativeDeparture(*nativeHost.store,falseRoot,id,hash,error)==hg::HgssPublication::Rejected,
                  "unbound journal rejected even with exact image hash");
            // Even a byte-identical save in another selected path and a
            // remote recipe cloned from the legitimate one cannot substitute
            // for the locally committed source/journal context.
            const auto wrongCopy=root/"wrong-source.sav";writeBytes(wrongCopy,*before);
            const auto wrongRoot=(root/"wrong-native-journal").string();
            hg::HgssTransaction wrongTx{id,wrongCopy.string(),wrongRoot};
            check(hg::prepareHgssTransaction(wrongTx,(root/"wrong-backup").string(),*before,inspected->recipe,error),
                "synthetic alternate remote journal");
            check(hg::commitNativeDeparture(*nativeHost.store,wrongRoot,id,hash,error)==hg::HgssPublication::Rejected&&
                hg::readHgssSaveFile(wrongCopy.string(),error)==before,"different local source and journal context rejected");
            const auto afterPath=fs::path(journal)/id/"after.sav";
            auto altered=stage->image;altered[5]^=1;writeBytes(afterPath,altered);
            check(hg::commitNativeDeparture(*nativeHost.store,journal,id,hash,error)==hg::HgssPublication::Rejected,
                  "altered staged bytes rejected");
            writeBytes(afterPath,stage->image);
            auto backup=fs::directory_iterator(backups)->path()/"original.sav";
            writeBytes(backup,stale);
            check(hg::commitNativeDeparture(*nativeHost.store,journal,id,hash,error)==hg::HgssPublication::Rejected,
                  "altered backup rejected");
            writeBytes(backup,*before);
            check(hg::readHgssSaveFile(copy.string(),error)==before,"invalid authorizations never write source");
            check(!gameHost->commit([&](const auto& walkId,const auto& departureHash){
                return hg::commitNativeDeparture(*nativeHost.store,journal,walkId,departureHash,error,
                    [](hg::HgssWriteBoundary b){return b!=hg::HgssWriteBoundary::ImageFlushed;})==hg::HgssPublication::Committed;
            }),"interruption after native publication before receipt");
            check(hg::readHgssSaveFile(copy.string(),error)==std::optional<std::vector<std::uint8_t>>(stage->image)&&!gameHost->decision(),
                "native image exact but no activation before verified receipt");
        }
        gameHost=nativeHost.restart(PairSide::Sender);gameWalker=nativeWalker.restart(PairSide::Receiver);
        check(gameHost->record()->hostContextHash==departure->hostContextHash,"private context survives host restart");
        check(!gameHost->commit([&](const auto& walkId,const auto& departureHash){
            const auto result=hg::commitNativeDeparture(*nativeHost.store,journal,walkId,departureHash,error);
            check(result==hg::HgssPublication::Committed,"native receipt completed");
            // The native commit succeeded; simulate a lost callback result
            // before the host durable phase was advanced.
            return false;
        }),"lost native commit callback result");
        gameHost=nativeHost.restart(PairSide::Sender);
        check(gameHost->record()->phase==HandoffPhase::HostCommitIntent&&!gameHost->decision(),"host intent survives lost receipt");
        check(hg::publishHgssTransaction(tx,error)==hg::HgssPublication::Rejected,"unbound completed-receipt replay rejected");
        check(gameHost->commit([&](const auto& walkId,const auto& departureHash){
            return hg::commitNativeDeparture(*nativeHost.store,journal,walkId,departureHash,error)==hg::HgssPublication::AlreadyCommitted;
        }),"exact authenticated native receipt retry verified");
        {
            Pair pair;pair.pair();
            auto ready=gameWalker->prepareWalker(pair.transfer(*gameHost->offer(),true));
            check(ready&&gameHost->acceptPrepared(pair.transfer(*ready,false)),"real receiver reconnect");
            auto ack=gameWalker->applyDecision(pair.transfer(*gameHost->decision(),true));
            check(ack&&gameHost->acceptAcknowledgment(pair.transfer(*ack,false)),"native departure remotely activated");
        }
        auto active=gameWalker->activeSession(error);
        check(active&&active->view().companion.species==c.display.species&&active->transfer()->departureHash==hash&&
              active->view().noSleep&&active->view().sprites.pokemon[0].pixels[0]==Shade::Mid&&
              active->view().sprites.pokemon[1].pixels[0]==Shade::Light&&active->view().sprites.wildSmall[0][0].pixels[0]==Shade::Ink,
              "actual selected Pokémon, artwork and rule in activated receiver");
        check(hg::commitNativeDeparture(*nativeHost.store,journal,id,hash,error)==hg::HgssPublication::Rejected,
              "completed host no longer exposes commit authority outside the protocol");
        check(hg::publishHgssTransaction(tx,error)==hg::HgssPublication::Rejected,"receipt retry still requires binding guard");
        check(hg::readHgssSaveFile(fixture.string(),error)==before,"independent fixture untouched");
        check(hg::readHgssSaveFile(copy.string(),error)==std::optional<std::vector<std::uint8_t>>(stage->image),"no duplicated native write");
        // Recover a second committed departure with its receiver out of reach.
        // Use the same fixture but a separate game file and walk identity.
        {
            const auto lostFile=root/"lost-walker.sav",movedLost=root/"lost-walker-moved.sav";
            const auto historyPath=(root/"lost-return-history").string();
            writeBytes(lostFile,*before);
            auto lost=hg::prepareNativeDeparture(lostFile.string(),journal,backups,*before,opts,error);
            check(lost.has_value(),"prepare lost walker departure");
            DiskJournal lostHost(root/"lost-host"),lostDevice(root/"lost-device");
            auto sender=lostHost.restart(PairSide::Sender),receiver=lostDevice.restart(PairSide::Receiver);
            check(sender->startHost(lost->sessionDocument,lost->hostContextHash),"stage lost walker");
            check(!hg::mayRecoverNativeWalk(*sender->record(),journal,historyPath,error),"untouched departure cannot be recalled");
            Pair pair;pair.pair();
            auto prepared=receiver->prepareWalker(pair.transfer(*sender->offer(),true));
            check(prepared&&sender->acceptPrepared(pair.transfer(*prepared,false))&&sender->authorizeCommit(),"confirm lost walker departure");
            check(sender->commit([&](const auto& oldId,const auto& oldHash){
                return hg::commitNativeDeparture(*lostHost.store,journal,oldId,oldHash,error)==hg::HgssPublication::Committed;
            }),"publish lost walker departure");
            auto ack=receiver->applyDecision(pair.transfer(*sender->decision(),true));
            check(ack&&sender->acceptAcknowledgment(pair.transfer(*ack,false)),"activate lost walker before disconnect");
            auto late=makeReturnOffer(*receiver->record(),ReturnResults{500,5,{17},{},{}});
            check(late.has_value(),"capture hypothetical later authenticated return");
            auto image=hg::readHgssSaveFile(lostFile.string(),error);
            check(image.has_value(),"read latest departed save");
            // Simulate unrelated in-game progress in the current coherent
            // general chunk, then refresh the standard save-format checksum.
            auto live=hg::previewHgss(image->data(),image->size(),error);
            check(live&&live->nativeCompanionPresent,"active save before unrelated game progress");
            const auto base=std::size_t(live->sector)*0x40000;
            (*image)[base+0xe708]=77; // game-side Watts, not these walk rewards
            unsigned crc=0xffff;
            for(std::size_t n=0;n<0xf618;++n){
                crc^=unsigned((*image)[base+n])<<8;
                for(unsigned bit=0;bit<8;++bit)crc=((crc<<1)^((crc&0x8000)?0x1021:0))&0xffff;
            }
            (*image)[base+0xf626]=static_cast<std::uint8_t>(crc);
            (*image)[base+0xf627]=static_cast<std::uint8_t>(crc>>8);
            (*image)[0x3fff0]=0x5a; // also preserve unknown bytes outside both chunks
            writeBytes(lostFile,*image);fs::rename(lostFile,movedLost);
            auto expected=hg::stageHgssRecovery(image->data(),image->size(),lost->binding,error);
            check(expected&&expected->image[0x3fff0]==0x5a,"recovery preserves unrelated current data");
            const auto& hosted=*sender->record();
            ReturnFileHistory savedReturn((root/"authorized-return").string(),PairSide::Sender);
            check(savedReturn.remember(hosted,*late,error),"record independently authorized return");
            check(!hg::mayRecoverNativeWalk(hosted,journal,(root/"authorized-return").string(),error),
                "authorized return cannot be replaced by recall");
            check(hg::recoverNativeWalk(hosted,journal,historyPath,backups,movedLost.string(),&*image,error,
                [](hg::HgssWriteBoundary boundary){return boundary!=hg::HgssWriteBoundary::ImageFlushed;})==hg::HgssPublication::Pending,
                "interrupt recovery after durable save publication");
            check(hg::nativeRecoveryState(journal,lost->transaction.id)==hg::NativeRecoveryState::Pending&&
                hg::readHgssSaveFile(movedLost.string(),error)==std::optional<std::vector<std::uint8_t>>(expected->image),
                "pending recovery already wrote the exact save but cannot yet be marked complete");
            check(!hg::reviewNativeReturn(hosted,*late,journal,movedLost.string(),*image,{2026,12,18},error),
                "late authenticated return rejected while recovery pending");
            check(hg::recoverNativeWalk(hosted,journal,historyPath,backups,"",nullptr,error)==hg::HgssPublication::Committed&&
                hg::nativeRecoveryState(journal,lost->transaction.id)==hg::NativeRecoveryState::Complete,"resume recovery with no receiver");
            auto after=hg::readHgssSaveFile(movedLost.string(),error);
            check(after&&*after==expected->image,"recovered save matches exact staged restore");
            const auto preview=hg::previewHgss(after->data(),after->size(),error);
            check(preview&&!preview->nativeCompanionPresent&&preview->pokemon.size()==2&&
                std::count_if(preview->pokemon.begin(),preview->pokemon.end(),[](const auto& mon){
                    return !mon.egg&&mon.species==25&&mon.level==25;
                })==1&&preview->steps==123456&&preview->watts==77,
                "original companion restored exactly, no unsettled rewards");
            check(!hg::commitNativeReturn(hosted,*late,journal,backups,nullptr,error)&&
                hg::recoverNativeWalk(hosted,journal,historyPath,backups,"",nullptr,error)==hg::HgssPublication::AlreadyCommitted,
                "retired walk cannot return or recover twice");
        }
        // The player's copy can be moved between departure and return.
        const auto moved=copy.parent_path()/"moved.sav12";
        fs::rename(copy,moved);
        auto offer=makeReturnOffer(*gameWalker->record(),ReturnResults{500,5,{},{},{}});
        check(offer.has_value(),"walker signs settled results");
        const auto oldWire=encodeReturn(*offer);
        check(oldWire&&oldWire->size()==kReturnFrameSize&&(*oldWire)[3]=='1',"legacy return stays fixed");
        auto badLegacy=*oldWire;badLegacy[7]=0x80;
        check(!decodeReturn(badLegacy.data(),badLegacy.size()),"legacy joined flag rejected before captures");
        hg::HgssTrainerCard card{};
        card[0]=0x44;card[1]=0x91;card[4]=3;card[5]=2;card[6]=7;
        card[8]=0x2b;card[9]=1;
        std::fill(card.begin()+10,card.begin()+24,0xff);
        for(auto i:{0x18,0x20,0x28}){
            card[i]=4;card[i+2]=5;
            std::fill(card.begin()+i+4,card.begin()+i+8,0xff);
        }
        for(unsigned i=0;i<6;++i)
            std::fill_n(card.begin()+0x54+i*0x38,20,0xff);
        card[0x30]=25;card[0x4f]=2;card[0x50]=9;card[0x52]=25;
        auto extended=makeReturnOffer(*gameWalker->record(),ReturnResults{500,5,{},{},{},false,hg::encodeHgssTrainerCards({card})});
        const auto extendedWire=encodeReturn(*extended);
        check(extendedWire&&(*extendedWire)[3]=='3'&&decodeReturn(extendedWire->data(),extendedWire->size())&&
              !decodeReturn(extendedWire->data(),extendedWire->size()-1),"extended return strict size");
        auto edited=*extended;edited.results.supplement[0]^=1;
        check(!verifyReturnOffer(*gameHost->record(),edited),"changed optional records invalidate proof");
        offer=extended;
        auto transferReturn=[](Pair& pair,const ReturnMessage& msg,bool outgoing){
            ReturnChannel sending(pair.sender,PairSide::Sender),receiving(pair.receiver,PairSide::Receiver);
            auto& tx=outgoing?sending:receiving;auto& rx=outgoing?receiving:sending;
            check(tx.queue(msg,now()),"queue scoped return frame");
            const auto deadline=now()+5000;
            while(now()<deadline){
                pair.tick();
                auto received=rx.tick(now());if(received)return *received;
                check(!rx.failed(),"return frame valid");
            }
            check(false,"return receive timeout");return ReturnMessage{};
        };
        auto tag=hg::makeHgssSaveTag(departure->binding);
        check(tag&&active->saveTag()&&tag->identity==active->saveTag()->identity,
            "real receiver gets authenticated opaque save tag");
        hg::HgssCarrySupplement carryWire{};
        carryWire.parcel.previous={tag->identity,tag->departureCounter-2};
        carryWire.parcel.course=departure->binding.course;
        carryWire.parcel.rewards.steps=200;carryWire.parcel.rewards.watts=10;
        carryWire.occupiedCards.assign(hg::kHgssTrainerHouseLimit,card);
        carryWire.parcel.rewards.trainerCards.assign(hg::kHgssTrainerHouseLimit,card);
        auto exactCarry=hg::encodeHgssCarrySupplement(carryWire);
        check(exactCarry&&exactCarry->size()>4096,"both trainer logs fit the dedicated carry frame");
        auto carried=makeReturnOffer(*gameWalker->record(),ReturnResults{500,5,{},{},{},false,*exactCarry});
        Pair carryPair(ReceivePurpose::Return);carryPair.pair();
        auto receivedCarry=transferReturn(carryPair,*carried,true);
        check(encodeReturn(receivedCarry)==encodeReturn(*carried)&&verifyReturnOffer(*gameHost->record(),receivedCarry),
            "exact carry frame crossed real TLS");
        auto carryReview=hg::reviewNativeReturn(*gameHost->record(),receivedCarry,journal,moved.string(),stage->image,{2026,12,15},error);
        check(carryReview&&carryReview->summary.wattsAdded==15&&carryReview->summary.xpAdded==500,
            "authenticated portable rewards preview separately from companion XP");
        carryWire.parcel.previous.identity=std::string(64,'b');
        auto wrong=makeReturnOffer(*gameWalker->record(),ReturnResults{500,5,{},{},{},false,*hg::encodeHgssCarrySupplement(carryWire)});
        check(wrong&&!hg::reviewNativeReturn(*gameHost->record(),*wrong,journal,moved.string(),stage->image,{2026,12,15},error),
            "valid transport authentication cannot redirect rewards to a different save");
        Pair returning(ReceivePurpose::Return);returning.pair();
        auto received=transferReturn(returning,*offer,true);
        auto changed=received;++changed.results.steps;
        check(!verifyReturnOffer(*gameHost->record(),changed),"modified rewards rejected");
        auto returned=hg::reviewNativeReturn(*gameHost->record(),received,journal,moved.string(),stage->image,{2026,12,15},error);
        check(returned&&hg::readHgssSaveFile(moved.string(),error)==std::optional<std::vector<std::uint8_t>>(stage->image),
              "native return review is read-only, accepts moved save");
        auto planned=hg::previewHgss(returned->summary.image.data(),returned->summary.image.size(),error);
        check(planned&&std::equal(card.begin(),card.end(),
            returned->summary.image.begin()+planned->sector*0x40000+0xe714),"authenticated card reaches stock Trainer House");
        check(!hg::commitNativeReturn(*gameHost->record(),received,journal,backups,nullptr,error),
              "no write before user approval");
        // A valid MAC alone is not a return commit: the preceding native
        // publication must exist before the registered successor is admitted.
        auto hypothetical=makeReturnReceipt(*gameHost->record(),received,[](const auto&){return true;});
        check(hypothetical.has_value(),"test pre-commit hypothetical receipt");
        auto premature=makeEmptyReturnOffer(*gameWalker->record(),*hypothetical,ReturnResults{100,3,{17},{},{}});
        check(premature&&!hg::reviewNativeEmptyReturn(*gameHost->record(),*hypothetical,*premature,journal,
            moved.string(),stage->image,{2026,12,15},error),"uncommitted predecessor rejected");

        check(!hg::commitNativeReturn(*gameHost->record(),received,journal,backups,&*returned,error,
            [](hg::HgssWriteBoundary b){return b!=hg::HgssWriteBoundary::ImageFlushed;}),
              "receipt withheld when return interrupted");
        gameHost=nativeHost.restart(PairSide::Sender);gameWalker=nativeWalker.restart(PairSide::Receiver);
        Pair retry(ReceivePurpose::Return);retry.pair();
        received=transferReturn(retry,*offer,true);
        auto receipt=hg::commitNativeReturn(*gameHost->record(),received,journal,backups,nullptr,error);
        check(receipt&&verifyReturnReceipt(*gameWalker->record(),*offer,transferReturn(retry,*receipt,false)),
              "reconnect resumes native return and delivers authenticated receipt");
        auto different=makeReturnOffer(*gameWalker->record(),ReturnResults{500,5,{},{},{},false,{}});
        check(different&&!hg::commitNativeReturn(*gameHost->record(),*different,journal,backups,nullptr,error),
              "second valid but different offer cannot receive a committed receipt");
        check(hg::commitNativeReturn(*gameHost->record(),received,journal,backups,nullptr,error).has_value()&&
            hg::readHgssSaveFile(moved.string(),error)==std::optional<std::vector<std::uint8_t>>(returned->summary.image),
              "duplicate offer returns same receipt, never applies rewards twice");
        // Registered empty strolls retain the original root identity, but
        // distinct interval IDs and the preceding receipt prevent re-credit.
        const auto& rh=*gameHost->record();const auto& rw=*gameWalker->record();
        auto first=makeEmptyReturnOffer(rw,*receipt,ReturnResults{200,10,{17},{},{}});
        check(first&&first->emptySequence==1&&!verifyReturnOffer(rh,*first),"separate OWR2 domain");
        auto emptyWire=encodeReturn(*first);
        check(emptyWire&&emptyWire->size()==kReturnFrameSize&&(*emptyWire)[3]=='2',"fixed-size versioned registered return");
        auto noncanonical=*emptyWire;noncanonical[79]=1;
        check(!decodeReturn(noncanonical.data(),noncanonical.size()),"unused byte must be zero");
        auto forged=*first;forged.results.watts++;check(!verifyEmptyReturnOffer(rh,*receipt,forged),"tampered empty rewards rejected");
        forged=*first;forged.emptySequence++;check(!verifyEmptyReturnOffer(rh,*receipt,forged),"skipped interval rejected");
        auto wrongPrior=*receipt;wrongPrior.proof[0]^=1;
        check(!makeEmptyReturnOffer(rw,wrongPrior,first->results),"forged occupied predecessor rejected");
        check(returnTransactionId(rh.offer.walkId,0)!=returnTransactionId(rh.offer.walkId,1)&&
            returnTransactionId(rh.offer.walkId,1)!=returnTransactionId(rh.offer.walkId,2),"unique journal per interval");
        Pair emptyLink(ReceivePurpose::Return);emptyLink.pair();
        auto firstWire=transferReturn(emptyLink,*first,true);
        auto emptyReview=hg::reviewNativeEmptyReturn(rh,*receipt,firstWire,journal,moved.string(),
            returned->summary.image,{2026,12,16},error);
        check(emptyReview&&emptyReview->summary.capturedSpecies.empty()&&emptyReview->summary.xpAdded==0,
            "empty walk without joined Pokemon returns watts and items only");
        check(!hg::commitNativeEmptyReturn(rh,*receipt,firstWire,journal,backups,nullptr,error),"empty return review before commit");
        check(!hg::commitNativeEmptyReturn(rh,*receipt,firstWire,journal,backups,&*emptyReview,error,
            [](hg::HgssWriteBoundary b){return b!=hg::HgssWriteBoundary::Footer;}),"empty return interruption retains frozen result");
        auto firstReceipt=hg::commitNativeEmptyReturn(rh,*receipt,firstWire,journal,backups,nullptr,error);
        check(firstReceipt&&verifyEmptyReturnReceipt(rw,*receipt,*first,transferReturn(emptyLink,*firstReceipt,false)),
            "exact registered return receipt after interrupted commit");
        auto repeated=makeEmptyReturnOffer(rw,*receipt,ReturnResults{201,10,{17},{},{}});
        check(repeated&&!hg::commitNativeEmptyReturn(rh,*receipt,*repeated,journal,backups,nullptr,error),
            "new MAC for altered committed interval cannot re-credit");
        check(hg::commitNativeEmptyReturn(rh,*receipt,*first,journal,backups,nullptr,error).has_value(),
            "exact first interval is idempotent");
        auto second=makeEmptyReturnOffer(rw,*firstReceipt,ReturnResults{900,20,{},{},{0,1,2},true});
        check(second&&second->emptySequence==2&&second->results.joined&&!verifyEmptyReturnOffer(rh,*receipt,*second),
            "second interval requires committed first receipt");
        auto secondWire=encodeReturn(*second);auto secondDecoded=decodeReturn(secondWire->data(),secondWire->size());
        check(secondDecoded&&secondDecoded->results.joined&&secondDecoded->results.captures==std::vector<unsigned>({0,1,2}),
            "wild join separate from all three radar catches");
        auto secondReview=hg::reviewNativeEmptyReturn(rh,*firstReceipt,*second,journal,moved.string(),
            emptyReview->summary.image,{2026,12,16},error);
        check(secondReview&&secondReview->summary.capturedSpecies.size()==4&&secondReview->summary.xpAdded==0,
            "four captures stage without touching original companion");
        auto secondReceipt=hg::commitNativeEmptyReturn(rh,*firstReceipt,*second,journal,backups,&*secondReview,error);
        check(secondReceipt&&verifyEmptyReturnReceipt(rw,*firstReceipt,*second,*secondReceipt),"second chained receipt verified");
        check(!verifyEmptyReturnReceipt(rw,*firstReceipt,*second,*firstReceipt),"old receipt cannot retire later empty interval");
        check(hg::commitNativeEmptyReturn(rh,*receipt,*first,journal,backups,nullptr,error).has_value()&&
            hg::readHgssSaveFile(moved.string(),error)==std::optional<std::vector<std::uint8_t>>(secondReview->summary.image),
            "retry of old interval preserves newer save");
        ReturnFileHistory hostHistory((copy.parent_path()/"host-return-history").string(),PairSide::Sender);
        ReturnFileHistory walkerHistory((copy.parent_path()/"walker-return-history").string(),PairSide::Receiver);
        const auto historyTest=[&](ReturnFileHistory& history,const HandoffRecord& root){
            check(history.inspect(root,error)->empty(),"fresh receipt history");
            check(!history.remember(root,*first,error),"no successor before original receipt");
            check(history.remember(root,*offer,error),"freeze original exact offer");
            check(!history.remember(root,*first,error),"cannot skip frozen original");
            check(history.remember(root,*receipt,error)&&history.remember(root,*receipt,error),"persist initial receipt exactly once");
            check(history.remember(root,*first,error),"freeze empty offer");
            check(!history.remember(root,*repeated,error),"altered frozen offer rejected");
            check(!history.remember(root,*second,error),"cannot skip frozen empty interval");
            check(history.remember(root,*firstReceipt,error)&&history.remember(root,*second,error),"persist prior receipt then next interval");
            const auto pending=history.inspect(root,error);
            check(pending&&pending->size()==3&&!pending->back().receipt,"frozen last interval reconstructed");
            check(history.remember(root,*secondReceipt,error),"persist exact successor receipt");
            const auto complete=history.inspect(root,error);
            check(complete&&complete->size()==3&&complete->back().receipt&&
                complete->back().receipt->emptySequence==2,"entire authenticated receipt chain verified");
        };
        historyTest(hostHistory,rh);historyTest(walkerHistory,rw);
        // No silent rollback to a prior registration if a final file vanishes.
        const auto histPath=copy.parent_path()/"walker-return-history";
        fs::remove(histPath/"r00000001.receipt");
        check(!walkerHistory.inspect(rw,error),"detached later receipt rejected, no rollback");
        std::cout<<"Native HGSS copy and verified journal publication coupled to encrypted handoff; interrupted receipt recovered.\n";
    }
    std::cout<<"Bounded TLS departure framing, durable two-phase handoff, proof separation, reboot/retry and cancellation passed.\n";
}
