#include "pwx/transport/connection_pilot.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <algorithm>
#include <deque>
using namespace pwx::transport;
namespace {
constexpr std::uint32_t ip=0x7f000001u,mask=0xff000000u;
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
std::uint64_t now(){return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count());}
// Small packet transport with bounded queue and short I/O, modelling GATT
// fragments. No TCP/IP socket or BLE hardware is used by this fixture.
struct Pipe {
    std::deque<std::uint8_t> queues[2];
    bool closed[2]{};
};
class FragmentStream final : public ByteStream {
    std::shared_ptr<Pipe> pipe;
    unsigned side,attempts=0;
public:
    FragmentStream(std::shared_ptr<Pipe> p,unsigned s):pipe(std::move(p)),side(s){}
    ~FragmentStream() override{close();}
    ConnectStatus status() const noexcept override{
        return pipe->closed[side]?ConnectStatus::Closed:ConnectStatus::Connected;
    }
    IoResult read(std::uint8_t* out,std::size_t capacity) override{
        auto& q=pipe->queues[side];
        const auto n=std::min({q.size(),capacity,std::size_t(13)});
        if(n){for(std::size_t i=0;i<n;++i){out[i]=q.front();q.pop_front();}return {IoStatus::Progress,n};}
        return {pipe->closed[1-side]?IoStatus::Closed:IoStatus::WouldBlock,0};
    }
    IoResult write(const std::uint8_t* in,std::size_t count) override{
        if(pipe->closed[side]||pipe->closed[1-side])return {IoStatus::Closed,0};
        if(++attempts%4==0)return {IoStatus::WouldBlock,0};
        auto& q=pipe->queues[1-side];
        const auto n=std::min({std::size_t(20),count,std::size_t(4096)-q.size()});
        if(!n)return {IoStatus::WouldBlock,0};
        q.insert(q.end(),in,in+n);return {IoStatus::Progress,n};
    }
    void close() noexcept override{pipe->closed[side]=true;}
};
void waitPair(ConnectionPilot& send,ConnectionPilot& receive){
    const auto deadline=now()+10000;
    while(now()<deadline){
        send.tick(now());receive.tick(now());
        check(send.state()!=PilotState::Error&&receive.state()!=PilotState::Error,"pairing remains healthy");
        if(send.state()==PilotState::Confirm&&receive.state()==PilotState::Confirm)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(send.state()==PilotState::Confirm&&receive.state()==PilotState::Confirm,"both screens show code");
    check(send.pairingCode()&&receive.pairingCode()&&send.pairingCode()==receive.pairingCode(),"both full codes match");
    check(send.approve(now()),"explicit first user approval");
    for(int i=0;i<5;++i){send.tick(now());receive.tick(now());}
    check(send.state()==PilotState::WaitingPeer&&receive.state()==PilotState::Confirm,"no synthetic exchange before both approvals");
    check(send.pairingCode()==receive.pairingCode(),"code remains visible on both screens");
    check(receive.approve(now()),"explicit receiver approval");
    while(now()<deadline){
        send.tick(now());receive.tick(now());
        if(send.state()==PilotState::Success&&receive.state()==PilotState::Success)break;
        if(send.state()==PilotState::Error||receive.state()==PilotState::Error){
            std::cerr<<send.message()<<" | "<<receive.message()<<"\n";break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(send.state()==PilotState::Success&&receive.state()==PilotState::Success,"synthetic diagnostic verified on both sides");
    check(!send.pairingCode()&&!receive.receiverEndpoint(),"diagnostic closes sockets and pairing state");
}
#ifndef _WIN32
void trainerRoster(){
    constexpr auto ipB=0x7f000002u;
    ConnectionPilot a(ReceivePurpose::TrainerExchange),b(ReceivePurpose::TrainerExchange);
    // Only A sends discovery packets. B must learn A from the query and reply
    // by unicast, mirroring a 3DS where SO_BROADCAST is unavailable.
    check(a.startTrainerRoster(ip,mask,ipB,"Same Name",now()),"trainer roster A starts");
    check(b.startTrainerRoster(ipB,mask,0,"Same Name",now()),"trainer roster B starts");
    auto counter=now()+3000;
    while(now()<counter&&(a.candidates(now()).empty()||b.candidates(now()).empty())){
        a.tick(now());b.tick(now());std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto ax=a.candidates(now()),bx=b.candidates(now());
    check(ax.size()==1&&bx.size()==1&&ax[0].ipv4==ipB&&bx[0].ipv4==ip,"both rosters discover each other even with only one broadcaster");
    check(trainerRosterKey(ax[0])!=trainerRosterKey(bx[0]),"duplicate trainer aliases have separate identities");
    check(!a.selectTrainer(bx[0].beacon.id,ax[0].ipv4,now()),"cannot select self or wrong identity");
    check(a.selectTrainer(ax[0].beacon.id,ax[0].ipv4,now())&&a.waitingForTrainer(),"first trainer selects");
    counter=now()+500;
    while(now()<counter){
        a.tick(now());b.tick(now());std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(a.state()==PilotState::Browsing&&b.state()==PilotState::Browsing,"one-sided selection never opens pairing");
    check(!a.approve(now())&&!b.approve(now()),"selection is not pairing approval");
    check(b.selectTrainer(bx[0].beacon.id,bx[0].ipv4,now()),"second trainer selects");
    counter=now()+3000;
    while(now()<counter&&(a.state()!=PilotState::Confirm||b.state()!=PilotState::Confirm)){
        a.tick(now());b.tick(now());std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(a.state()==PilotState::Confirm&&b.state()==PilotState::Confirm&&a.side()!=b.side(),"mutual selection elects one connector and one listener");
    check(a.pairingCode()&&a.pairingCode()==b.pairingCode(),"matched trainer connection retains real code");
    check(a.approve(now())&&!a.pairedLink()&&!b.pairedLink(),"no data channel after approval on only one LCD");
    check(b.approve(now()),"second trainer approves");
    counter=now()+3000;
    while(now()<counter&&(!a.pairedLink()||!b.pairedLink())){
        a.tick(now());b.tick(now());std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(a.pairedLink()&&b.pairedLink(),"both trainers pair");
    a.cancel();b.cancel();
    check(a.startTrainerRoster(ip,mask,ipB,"Retry",now()),"closing trainer link releases discovery sockets");
}
#endif

}
int main(){
#ifndef _WIN32
    trainerRoster();
#endif
    constexpr std::uint32_t lanIp=0xc0a8012au,lanMask=0xffffff00u,lanBroadcast=0xc0a801ffu;
    check(pilotBroadcastTargets(lanIp,lanMask,lanBroadcast,false)==std::vector<std::uint32_t>{lanBroadcast},
          "ordinary interface uses only its valid directed broadcast");
    check(pilotBroadcastTargets(lanIp,lanMask,0,false).empty(),"ordinary interface without broadcast stays direct only");
    check(pilotBroadcastTargets(lanIp,lanMask,0xffffffffu,true)==std::vector<std::uint32_t>{lanBroadcast,0xffffffffu},
          "native single-interface fallback handles limited firmware broadcast");
    check(pilotBroadcastTargets(lanIp,lanMask,0x0a0000ffu,true)==std::vector<std::uint32_t>{lanBroadcast,0xffffffffu},
          "native fallback never sends to an incorrect remote subnet");
    check(pilotBroadcastTargets(lanIp,0,0,true).empty(),"invalid mask rejects broadcast");
    check(pilotBroadcastTargets(lanIp,0xffffffffu,0,true).empty(),"host-only network rejects broadcast");
    check(pilotBroadcastTargets(ip,mask,ip,true)==std::vector<std::uint32_t>{ip},"loopback never emits limited broadcast");
    ConnectionPilot send,receive;
    check(!send.startBrowse(0,mask,now()),"no network rejected");
    check(!receive.startReceive(ip,0,0,"Invalid",now()),"invalid mask rejected");
    check(receive.startReceive(ip,mask,0,"Test direct",now()),"receiver without broadcast can listen");
    check(send.startBrowse(ip,mask,now()),"sender ready");
    check(!send.connect("10.0.0.1",now())&&send.state()==PilotState::Browsing,"outside subnet rejected without closing browser");
    auto endpoint=receive.receiverEndpoint();
    check(endpoint&&send.connect(formatEndpoint(*endpoint),now()),"direct IP path");
    waitPair(send,receive);
    send.cancel();receive.cancel();
    check(receive.startReceive(ip,mask,ip,"Test discovered",now()),"advertise via deterministic loopback");
    check(send.startBrowse(ip,mask,now()),"start browse");
    const auto deadline=now()+3000;
    // Send an unrelated gameplay beacon to make sure this remains a
    // separate diagnostic protocol and cannot collect a real walk.
    ReceiveAdvertiser unrelated;Beacon b;b.id[0]=99;b.purpose=ReceivePurpose::Walk;
    b.port=45873;b.deviceName="Real walk";check(unrelated.start(b,{ip}),"unrelated beacon");
    unrelated.tick(now());
    std::vector<Candidate> candidates;
    while(now()<deadline){
        receive.tick(now());send.tick(now());candidates=send.candidates(now());
        if(!candidates.empty())break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    unrelated.stop();
    check(candidates.size()==1&&candidates[0].beacon.purpose==ReceivePurpose::Diagnostic&&
        candidates[0].beacon.deviceName=="Test discovered","only diagnostic receiver listed");
    check(send.connect(*endpointFor(candidates[0]),now()),"discovered IP connects");
    waitPair(send,receive);
    send.cancel();receive.cancel();
    // Disable receiver-originated advertisements: discovery must still work
    // via the sender's query and a unicast reply from the receiver.
    check(receive.startReceive(ip,mask,0,"Query only",now()),"query-only receiver opens");
    check(send.startBrowse(ip,mask,now()),"query sender opens");
    send.tick(now());receive.tick(now());send.tick(now());
    const auto fallback=send.candidates(now());
    check(fallback.size()==1&&fallback[0].beacon.deviceName=="Query only","automatic query-only discovery");
    check(send.connect(*endpointFor(fallback[0]),now()),"unicast discovered endpoint connects");
    waitPair(send,receive);
    check(receive.startReceive(ip,mask,0,"Timeout",now()),"receive again");
    receive.tick(now()+120001);
    check(receive.state()==PilotState::Error&&!receive.receiverEndpoint(),"waiting screen timeout closes listener");
    check(send.startBrowse(ip,mask,now()),"browse again");
    send.cancel();check(send.state()==PilotState::Idle&&send.candidates(now()).empty(),"cancel clears discovery");
    auto pipe=std::make_shared<Pipe>();
    check(send.startConnected(std::make_unique<FragmentStream>(pipe,0),PairSide::Sender,now()),"start non-IP sender");
    check(receive.startConnected(std::make_unique<FragmentStream>(pipe,1),PairSide::Receiver,now()),"start non-IP receiver");
    check(!send.receiverEndpoint()&&send.candidates(now()).empty(),"external stream opens no LAN discovery");
    waitPair(send,receive);
    check(pipe->closed[0]&&pipe->closed[1],"pilot owns and closes both external streams");
    // Purpose authentication is independent of discovery's untrusted claim.
    {
        ConnectionPilot walk(ReceivePurpose::Walk),wrong(ReceivePurpose::Return);
        auto p=std::make_shared<Pipe>();
        check(walk.startConnected(std::make_unique<FragmentStream>(p,0),PairSide::Sender,now()),"start wrong-purpose sender");
        check(wrong.startConnected(std::make_unique<FragmentStream>(p,1),PairSide::Receiver,now()),"start wrong-purpose receiver");
        const auto until=now()+5000;
        while(now()<until&&walk.state()!=PilotState::Error&&wrong.state()!=PilotState::Error){
            walk.tick(now());wrong.tick(now());
            check(!walk.pairedLink()&&!wrong.pairedLink(),"wrong purpose never grants data access");
        }
        check(walk.state()==PilotState::Error||wrong.state()==PilotState::Error,"mismatched purpose rejected");
    }
    check(!send.startConnected(nullptr,PairSide::Sender,now()),"missing external transport rejected");
    std::cout<<"Pilot direct/discovery and fragmented external stream secure pairing passed.\n";
}
