#include "pwx/transport/discovery.hpp"
#include "pwx/transport/lan_udp.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace pwx::transport;
namespace {
void check(bool ok,const char* msg){
    if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}
}
Beacon sample(unsigned id,ReceivePurpose purpose=ReceivePurpose::Walk){
    Beacon b;
    b.id[0]=static_cast<std::uint8_t>(id);
    b.purpose=purpose;b.port=0x1234;b.deviceName="Isaac's walker";
    return b;
}
}
int main(){
    auto b=sample(1);
    auto encoded=encodeBeacon(b);
    check(encoded.has_value(),"encode valid beacon");
    check((*encoded)[0]=='O' && (*encoded)[3]=='D' &&
          (*encoded)[4]==2 && (*encoded)[5]==1 &&
          (*encoded)[6]==0x12 && (*encoded)[7]==0x34 &&
          (*encoded)[8]==1 && (*encoded)[24]==14,"canonical byte layout");
    auto decoded=decodeBeacon(encoded->data(),encoded->size());
    check(decoded && decoded->id==b.id && decoded->purpose==b.purpose &&
          decoded->port==b.port && decoded->deviceName==b.deviceName,"decode roundtrip");
    for(std::size_t i=0;i<encoded->size();++i)
        check(!decodeBeacon(encoded->data(),i),"reject truncation");
    check(!decodeBeacon(nullptr,encoded->size()),"reject null");
    auto malformed=*encoded;
    malformed.push_back(0);
    check(!decodeBeacon(malformed.data(),malformed.size()),"reject trailing bytes");
    malformed=*encoded;malformed[4]=1;
    check(!decodeBeacon(malformed.data(),malformed.size()),"reject incompatible version");
    malformed=*encoded;malformed[5]=255;
    check(!decodeBeacon(malformed.data(),malformed.size()),"reject invalid purpose");
    malformed=*encoded;malformed[25]='\n';
    check(!decodeBeacon(malformed.data(),malformed.size()),"reject control character");
    check(!encodeBeacon(sample(0)),"reject zero receive id");
    b.port=0;check(!encodeBeacon(b),"reject zero stream port");
    b=sample(1);b.deviceName.assign(kMaxDeviceName+1,'x');
    check(!encodeBeacon(b),"reject long name");
    b.deviceName="  ";check(!encodeBeacon(b),"reject blank name");
    b=sample(1);
    ReceiverList list(ReceivePurpose::Walk);
    const auto source=0xc0a80102u;
    auto observe=[&](const Beacon& beacon,std::uint32_t ip,std::uint64_t ms){
        const auto bytes=encodeBeacon(beacon);
        return bytes && list.observe(bytes->data(),bytes->size(),ip,ms);
    };
    check(!observe(sample(9,ReceivePurpose::Return),source,100),"filter unrelated roles");
    check(!observe(b,0xffffffffu,100),"reject broadcast as source");
    check(observe(b,source,100),"discover first receiver");
    check(observe(b,source,200),"refresh repeated beacon");
    check(list.available(200).size()==1,"deduplicate repeated broadcast");
    auto other=sample(2);
    check(observe(other,source+1,300),"discover second same-named receiver");
    auto entries=list.available(300);
    check(entries.size()==2 && entries[0].ipv4==source && entries[1].ipv4==source+1,
          "list both distinct source endpoints");
    auto changed=b;changed.port++;
    check(!observe(changed,source,400),"reject mutated endpoint with same receive ID");
    check(list.available(5199).size()==2,"present before timeout");
    check(list.available(5200).size()==1,"expire first stale receiver");
    check(list.available(5300).empty(),"expire all stale receivers");
    for(unsigned i=1;i<=kDiscoveryLimit;++i)
        check(observe(sample(i),source+i,6000),"bounded receiver list accepts capacity");
    check(!observe(sample(100),source+100,6000),"reject excess active entries");
    check(list.available(6000).size()==kDiscoveryLimit,"no unbounded entries");
    list.clear();check(list.available(6000).empty(),"cancel clears discovered list");
    check(observe(b,source,7000) && list.available(6999).empty(),"clock reset discards entries");
    // Genuine nonblocking UDP I/O between two broadcasters and a listener.
    // Loopback is deterministic even on CI runners without a shared LAN.
    LanUdp listener,first,second;
    check(listener.openListener(0),"bind UDP listener to available port");
    const auto port=listener.localPort();check(port!=0,"get actual port");
    check(first.openBroadcaster()&&second.openBroadcaster(),"open broadcaster sockets");
    Datagram d;
    check(listener.poll(d)==PollStatus::Empty,"nonblocking empty poll");
    check(first.broadcast(sample(3),0x7f000001u,port),"send first UDP beacon");
    check(second.broadcast(sample(4),0x7f000001u,port),"send second UDP beacon");
    auto start=std::chrono::steady_clock::now();
    while(std::chrono::steady_clock::now()-start<std::chrono::seconds(3)){
        auto status=listener.poll(d);
        check(status!=PollStatus::Error,"UDP receive");
        if(status==PollStatus::Received)
            check(list.observe(d.bytes.data(),d.count,d.sourceIpv4,8000),"receive valid UDP beacon");
        if(list.available(8000).size()==2)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    entries=list.available(8000);
    check(entries.size()==2 && entries[0].ipv4==0x7f000001u &&
          entries[0].beacon.id!=entries[1].beacon.id,"discover two real UDP receivers");
    listener.close();first.close();second.close();
    check(listener.poll(d)==PollStatus::Error && !first.broadcast(b),"closed sockets cannot send or receive");
    SendBrowser browser;
    ReceiveAdvertiser advertiser;
    check(browser.start(ReceivePurpose::Walk,0),"start send browser");
    check(advertiser.start(sample(5),{0x7f000001u},browser.localPort()),"start receive advertiser");
    check(advertiser.tick(0),"first advertisement");
    for(int i=0;i<100 && browser.available(0).empty();++i){
        check(browser.tick(0),"poll sender discovery");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(browser.available(0).size()==1,"shared send/receive lifecycle discovered endpoint");
    check(advertiser.tick(500),"no send until interval");
    // Poll using the simulated clock: early tick must not refresh the beacon.
    check(browser.tick(500) && browser.available(4999).size()==1 &&
          browser.available(5000).empty(),"advertisement interval and expiry");
    check(advertiser.tick(5000),"fresh advertisement after interval");
    for(int i=0;i<100 && browser.available(5000).empty();++i){
        check(browser.tick(5000),"poll resumed discovery");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const auto chosen=browser.select(sample(5).id,0x7f000001u,5000);
    check(chosen && chosen->beacon.port==0x1234 && !browser.active() &&
          browser.available(5000).empty(),"select exact live endpoint then stop scanning");
    advertiser.stop();
    check(!advertiser.active() && !advertiser.tick(6000),"cancel receive stops advertising");
    std::cout<<"Discovery encoding, receiver lifecycle and real UDP loopback passed.\n";
}
