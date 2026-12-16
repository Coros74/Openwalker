#include "pwx/transport/secure_link.hpp"
#include "../transport/src/pairing_sas.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
using namespace pwx::transport;
namespace {
void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
std::uint64_t now(){return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count());}
struct Pair {
    LanTcpListener listener;
    LanTcp client,server;
    SecureLink sender,receiver;
    Pair(ReceivePurpose a=ReceivePurpose::Walk,ReceivePurpose b=ReceivePurpose::Walk):
        sender(client,PairSide::Sender,a),receiver(server,PairSide::Receiver,b){
        check(listener.open(0x7f000001u,0),"listen");
        check(listener.localEndpoint().has_value(),"endpoint");
        const auto state=client.connectTo(*listener.localEndpoint(),now(),0x7f000001u);
        check(state==ConnectStatus::Connecting||state==ConnectStatus::Connected,"start TCP");
        const auto deadline=now()+3000;
        while(now()<deadline){
            client.pollConnect(now());
            if(server.status()==ConnectStatus::Closed)listener.accept(server);
            if(client.status()==ConnectStatus::Connected&&server.status()==ConnectStatus::Connected)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(sender.start(now())&&receiver.start(now()),"start TLS");
    }
    void tick(){sender.tick(now());receiver.tick(now());}
    void waitHandshake(){
        const auto deadline=now()+5000;
        while(now()<deadline){
            tick();
            if(sender.status()==PairStatus::AwaitingUser&&receiver.status()==PairStatus::AwaitingUser)return;
            check(sender.status()==PairStatus::Handshake||sender.status()==PairStatus::AwaitingUser,"sender handshake");
            check(receiver.status()==PairStatus::Handshake||receiver.status()==PairStatus::AwaitingUser,"receiver handshake");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(false,"TLS deadline");
    }
    bool waitPaired(){
        const auto deadline=now()+2000;
        while(now()<deadline){
            tick();
            if(sender.status()==PairStatus::Paired&&receiver.status()==PairStatus::Paired)return true;
            if(sender.status()==PairStatus::Error||receiver.status()==PairStatus::Error)return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
};
}
int main(){
    const std::uint8_t probe=42;
    std::uint8_t byte=0;
    Pair first;
    check(!first.sender.queueWrite(&probe,1),"handshake has no game data access");
    first.waitHandshake();
    auto code=first.sender.code(),other=first.receiver.code();
    check(code&&other&&*code==*other,"same committed channel digest on both TLS endpoints");
    // TLS was initialized above. Verify the exact production commitment
    // parser, including a malicious changed reveal, wrong message ordering,
    // cross-channel replay, role reflection, wrong purpose and old version.
    {
        using namespace pwx::transport::detail;
        PairingCode binding{},nonce{},committed{},peerNonce{},differentBinding{};
        binding.fill(0x12);nonce.fill(0x34);differentBinding.fill(0x56);
        check(commitment(binding,ReceivePurpose::Walk,PairSide::Sender,nonce,committed),"commit nonce");
        auto frame=sasFrame(SasKind::Reveal,ReceivePurpose::Walk,PairSide::Sender,nonce);
        check(verifyReveal(frame,binding,ReceivePurpose::Walk,PairSide::Sender,committed,peerNonce)&&
              peerNonce==nonce,"valid reveal");
        auto changed=frame;changed.back()^=1;
        check(!verifyReveal(changed,binding,ReceivePurpose::Walk,PairSide::Sender,committed,peerNonce),"changed nonce rejected");
        check(!verifyReveal(frame,differentBinding,ReceivePurpose::Walk,PairSide::Sender,committed,peerNonce),"relayed commitment rejected");
        check(!verifyReveal(frame,binding,ReceivePurpose::Return,PairSide::Sender,committed,peerNonce),"wrong purpose rejected");
        check(!verifyReveal(frame,binding,ReceivePurpose::Walk,PairSide::Receiver,committed,peerNonce),"reflected role rejected");
        check(!sasValue(frame,SasKind::Commitment,ReceivePurpose::Walk,PairSide::Sender,peerNonce),"premature reveal rejected");
        changed=frame;changed[3]='1';
        check(!verifyReveal(changed,binding,ReceivePurpose::Walk,PairSide::Sender,committed,peerNonce),"incompatible version rejected");
    }
    const auto displayed=formatPairingCode(*code);
    check(displayed.size()==7&&displayed[3]==' '&&std::all_of(displayed.begin(),displayed.end(),
        [](char c){return c==' '||(c>='0'&&c<='9');}),"display six decimal digits");
    PairingCode known{};known[7]=42;
    check(formatPairingCode(known)=="000 042","preserve leading zeroes");
    known[5]=15;known[6]=66;known[7]=64; // 1000000
    check(formatPairingCode(known)=="000 000","decimal wrap");
    check(!first.sender.queueWrite(&probe,1)&&first.sender.read(&byte,1).status==IoStatus::Error,
          "no data before user approval");
    check(first.sender.approve(*other,now()),"sender local comparison");
    for(int i=0;i<10;++i){first.tick();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    check(first.sender.status()==PairStatus::AwaitingPeer&&first.receiver.status()==PairStatus::AwaitingUser,
          "one local confirmation insufficient");
    check(!first.sender.queueWrite(&probe,1),"peer approval also required");
    check(first.sender.code()==other,"sender keeps code visible until peer approves");
    check(first.receiver.approve(*code,now())&&first.waitPaired(),"both comparisons and matching role");
    check(!first.sender.code(),"discard displayed code after pairing");
    std::vector<std::uint8_t> source(kStreamChunkLimit),dest(source.size());
    for(std::size_t i=0;i<source.size();++i)source[i]=static_cast<std::uint8_t>(i*31u);
    check(first.sender.queueWrite(source.data(),source.size()),"enqueue synthetic encrypted data");
    check(!first.sender.queueWrite(&probe,1),"only one bounded pending write");
    std::size_t received=0;
    const auto deadline=now()+5000;
    while(received<dest.size()&&now()<deadline){
        first.tick();
        const auto r=first.receiver.read(dest.data()+received,std::min<std::size_t>(512,dest.size()-received));
        check(r.status==IoStatus::Progress||r.status==IoStatus::WouldBlock,"encrypted stream read");
        received+=r.count;
        if(!r.count)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(received==dest.size()&&dest==source&&!first.sender.pendingWrite(),"exact TLS data roundtrip");
    check(first.receiver.queueWrite(&probe,1),"reverse acknowledgement");
    auto until=now()+1500;
    while(now()<until){first.tick();auto r=first.sender.read(&byte,1);if(r.status==IoStatus::Progress)break;}
    check(byte==probe,"reverse encrypted message");
    first.sender.cancel();first.receiver.cancel();
    check(!first.sender.queueWrite(&probe,1),"cancel closes connection");

    Pair mismatch;
    mismatch.waitHandshake();
    check(mismatch.sender.code()&&*mismatch.sender.code()!=*code,"fresh connection fresh exporter");
    check(!mismatch.sender.approve(*code,now())&&mismatch.sender.status()==PairStatus::Error,
          "replayed/incorrect comparison fails closed");
    mismatch.receiver.cancel();

    Pair role(ReceivePurpose::Walk,ReceivePurpose::Return);
    const auto roleDeadline=now()+5000;
    while(now()<roleDeadline && role.sender.status()!=PairStatus::Error && role.receiver.status()!=PairStatus::Error){
        role.tick();std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check((role.sender.status()==PairStatus::Error||role.receiver.status()==PairStatus::Error)&&
          !role.sender.code()&&!role.receiver.code()&&!role.sender.queueWrite(&probe,1)&&
          !role.receiver.queueWrite(&probe,1),"mismatched purpose rejected before code display");
    role.sender.cancel();role.receiver.cancel();

    Pair expired;
    expired.waitHandshake();
    expired.sender.tick(now()+120001);
    check(expired.sender.status()==PairStatus::TimedOut&&!expired.sender.queueWrite(&probe,1),"confirmation timeout closes socket");
    expired.receiver.cancel();
    std::cout<<"TLS 1.3, matching committed SAS, both approvals, role checks, replay/cancel/timeout and encrypted synthetic data passed.\n";
}
