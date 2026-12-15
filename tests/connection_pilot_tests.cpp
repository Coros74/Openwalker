#include "pwx/transport/connection_pilot.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace pwx::transport;
namespace {
constexpr std::uint32_t ip=0x7f000001u,mask=0xff000000u;
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
std::uint64_t now(){return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count());}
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
}
int main(){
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
    std::cout<<"Pilot direct/discovery secure pairing and synthetic reply passed.\n";
}
