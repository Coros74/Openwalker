#include "pwx/transport/stroll_handoff.hpp"
#include "pwx/host/save_file.hpp"
#include "pwx/host/save_transaction.hpp"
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
}
int main(int argc,char** argv){
    check(argc==2||argc==3,"synthetic fixture path");
    const auto doc=sample(argv[1]);std::string error;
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
        const std::string id="abcdef0123456789abcdef0123456789";
        auto digest=handoffSha256(stage->image.data(),stage->image.size());
        check(digest.has_value(),"actual staged image SHA-256");
        const auto& c=stage->companion;
        Encounter mon{static_cast<std::uint16_t>(c.display.species),c.display.name,static_cast<std::uint16_t>(c.display.level)};
        mon.heldItem=static_cast<std::uint16_t>(c.heldItem);
        mon.form=static_cast<std::uint8_t>(c.display.form);mon.gender=static_cast<std::uint8_t>(c.display.gender);
        mon.shiny=c.display.shiny;for(unsigned i=0;i<4;++i)mon.moves[i]=static_cast<std::uint16_t>(c.moves[i]);
        const auto* course=pwx::hgss::course(0);
        check(course!=nullptr,"native selected course");
        auto session=makeSelectedSessionJson("hgss","0",preview->trainerName,mon,static_cast<std::uint8_t>(c.friendship),
            course->route(),pwx::hgss::selectEncounters(*course,123,c.type1,c.type2));
        session.insert(session.rfind('}'),",\"transfer\":{\"schema\":1,\"walk_id\":\""+id+"\",\"departure_sha256\":\""+*digest+"\"}");
        const hg::HgssTransaction tx{id,copy.string(),(root/"native-journal").string()};
        check(hg::prepareHgssTransaction(tx,(root/"backups").string(),*before,hg::HgssDepartureRecipe{{18,30},0},error),
            "real native journal prepare");
        Journal nativeHost,nativeWalker;
        auto gameHost=nativeHost.restart(PairSide::Sender),gameWalker=nativeWalker.restart(PairSide::Receiver);
        check(gameHost->startHost(session),"actual HGSS staged session");
        {
            Pair pair;pair.pair();
            auto ready=gameWalker->prepareWalker(pair.transfer(*gameHost->offer(),true));
            check(ready&&gameHost->acceptPrepared(pair.transfer(*ready,false)),"actual native session transferred and prepared");
            check(hg::readHgssSaveFile(copy.string(),error)==before&&!gameWalker->activeSession(error),"real save and walker unchanged until explicit commit");
            check(gameHost->authorizeCommit(),"actual host commit intent");
            check(!gameHost->commit([&](const auto& walkId,const auto& departureHash){
                check(walkId==id&&departureHash==*digest,"commit callback exact native transaction/hash");
                return hg::publishHgssTransaction(tx,error,[](hg::HgssWriteBoundary b){return b!=hg::HgssWriteBoundary::ImageFlushed;})==hg::HgssPublication::Committed;
            }),"interruption after native publication before receipt");
            check(hg::readHgssSaveFile(copy.string(),error)==std::optional<std::vector<std::uint8_t>>(stage->image)&&!gameHost->decision(),
                "native image exact but no activation before verified receipt");
        }
        gameHost=nativeHost.restart(PairSide::Sender);gameWalker=nativeWalker.restart(PairSide::Receiver);
        check(gameHost->commit([&](const auto& walkId,const auto& departureHash){
            check(walkId==id&&departureHash==*digest,"retry exact transaction/hash");
            const auto result=hg::publishHgssTransaction(tx,error);
            return result==hg::HgssPublication::Committed||result==hg::HgssPublication::AlreadyCommitted;
        }),"native journal resume verified");
        {
            Pair pair;pair.pair();
            auto ready=gameWalker->prepareWalker(pair.transfer(*gameHost->offer(),true));
            check(ready&&gameHost->acceptPrepared(pair.transfer(*ready,false)),"real receiver reconnect");
            auto ack=gameWalker->applyDecision(pair.transfer(*gameHost->decision(),true));
            check(ack&&gameHost->acceptAcknowledgment(pair.transfer(*ack,false)),"native departure remotely activated");
        }
        auto active=gameWalker->activeSession(error);
        check(active&&active->view().companion.species==c.display.species&&active->transfer()->departureHash==*digest,
              "actual native selected Pokémon in activated receiver");
        check(hg::readHgssSaveFile(fixture.string(),error)==before,"independent fixture untouched");
        check(hg::readHgssSaveFile(copy.string(),error)==std::optional<std::vector<std::uint8_t>>(stage->image),"no duplicated native write");
        std::cout<<"Native HGSS copy and verified journal publication coupled to encrypted handoff; interrupted receipt recovered.\n";
    }
    std::cout<<"Bounded TLS departure framing, durable two-phase handoff, proof separation, reboot/retry and cancellation passed.\n";
}
