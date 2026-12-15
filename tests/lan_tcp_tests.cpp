#include "pwx/transport/lan_tcp.hpp"
#include "pwx/transport/lan_udp.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
using namespace pwx::transport;
namespace{
void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
std::uint64_t now(){
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
void connect(LanTcpListener& listener,LanTcp& client,LanTcp& server,Ipv4Endpoint e){
    auto state=client.connectTo(e,now(),0x7f000001u);
    check(state==ConnectStatus::Connecting||state==ConnectStatus::Connected,"begin direct unicast");
    const auto deadline=now()+3000;
    while(now()<deadline){
        state=client.pollConnect(now());
        check(state==ConnectStatus::Connecting || state==ConnectStatus::Connected,"poll connection");
        if(server.status()==ConnectStatus::Closed)
            check(listener.accept(server)!=AcceptStatus::Error,"accept without blocking");
        if(state==ConnectStatus::Connected && server.status()==ConnectStatus::Connected)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(client.status()==ConnectStatus::Connected && server.status()==ConnectStatus::Connected,
          "successful TCP connection");
    check(client.peer() && *client.peer()==e && server.peer() && server.peer()->ipv4==0x7f000001u,
          "actual peer endpoint");
    check(!listener.localEndpoint(),"listener stops after accepting one peer");
}
}
int main(){
    const auto ep=parseEndpoint("192.168.4.23");
    check(ep && ep->ipv4==0xc0a80417 && ep->port==kStreamPort,"default direct port");
    const auto custom=parseEndpoint(" 192.168.4.23:61234 ");
    check(custom && custom->port==61234 && formatEndpoint(*custom)=="192.168.4.23:61234","custom port roundtrip");
    check(parseEndpoint("127.0.0.1",123)->port==123,"explicit default port");
    for(const auto* invalid:{"","localhost","http://192.168.1.2","192.168.1","192.168.1.2.4","192.168.1.256",
            "192.168.1.-1","192.168.01.2","192.168.1.2:","192.168.1.2:0","192.168.1.2:65536",
            "192.168.1.2:80:90","192.168.1.2:080","0.0.0.0","239.0.0.1","255.255.255.255",
            "192.168.1.2\n","192. 168.1.2","192.168..2","+192.168.1.2","::1"})
        check(!parseEndpoint(invalid),"reject malformed or unsupported endpoint");
    check(!parseEndpoint("192.168.1.2",0),"reject zero default port");
    Candidate candidate{};candidate.ipv4=ep->ipv4;candidate.beacon.port=ep->port;
    check(endpointFor(candidate) && *endpointFor(candidate)==*ep,"discovery and direct use same endpoint");

    LanTcpListener listener;
    LanTcp client,server;
    check(!listener.open(0),"no wildcard listener");
    check(listener.open(0x7f000001u,0),"bind selected interface with ephemeral port");
    auto address=listener.localEndpoint();
    check(address && address->ipv4==0x7f000001u && address->port,"receiver displays actual IP:port");
    check(listener.accept(server)==AcceptStatus::Empty,"empty poll is nonblocking");
    const auto direct=parseEndpoint(formatEndpoint(*address));
    check(direct && *direct==*address,"manual entry bypasses UDP discovery");
    connect(listener,client,server,*direct);
    std::uint8_t byte{};
    check(server.read(&byte,1).status==IoStatus::WouldBlock,"idle nonblocking socket");
    // Synthetic byte stream tests only, no personal or game data sent.
    std::vector<std::uint8_t> source(128*1024),destination(source.size());
    for(std::size_t n=0;n<source.size();++n)source[n]=static_cast<std::uint8_t>(n*13u);
    std::size_t written=0,read=0;
    const auto deadline=now()+5000;
    while(now()<deadline && read<source.size()){
        if(written<source.size()){
            const auto result=client.write(source.data()+written,source.size()-written);
            check(result.status==IoStatus::Progress||result.status==IoStatus::WouldBlock,"stream write");
            check(result.count<=kStreamChunkLimit,"bounded write chunk");
            written+=result.count;
        }
        const auto result=server.read(destination.data()+read,std::min<std::size_t>(997,source.size()-read));
        check(result.status==IoStatus::Progress||result.status==IoStatus::WouldBlock,"stream read");
        read+=result.count;
        if(!result.count)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(written==source.size() && read==source.size() && source==destination,"exact partial-read/write roundtrip");
    byte=42;check(server.write(&byte,1).count==1,"reverse response");
    std::uint8_t reply=0;auto end=now()+1000;
    while(now()<end && client.read(&reply,1).status==IoStatus::WouldBlock)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(reply==42,"bidirectional TCP");
    server.close();
    end=now()+1000;
    IoResult result;
    do{result=client.read(&reply,1);if(result.status==IoStatus::WouldBlock)std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    while(result.status==IoStatus::WouldBlock && now()<end);
    check(result.status==IoStatus::Closed||result.status==IoStatus::Error,"remote disconnect observed");
    client.close();check(client.write(&byte,1).status==IoStatus::Closed,"cancelled stream closed");

    check(listener.open(0x7f000001u,0),"reopen receiver");
    address=listener.localEndpoint();
    check(address.has_value(),"second endpoint");
    // An actual UDP advertisement and the direct path yield the same IP
    // and port. The TCP stream itself knows nothing about discovery.
    SendBrowser browser;ReceiveAdvertiser advertiser;
    check(browser.start(ReceivePurpose::Walk,0),"start discovery for connection");
    Beacon b;b.id[0]=7;b.port=address->port;b.deviceName="Test walker";
    check(advertiser.start(b,{0x7f000001u},browser.localPort()) && advertiser.tick(now()),"advertise listening port");
    end=now()+1000;
    while(browser.available(now()).empty() && now()<end){
        check(browser.tick(now()),"poll discovery");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto chosen=browser.select(b.id,0x7f000001u,now());
    check(chosen && endpointFor(*chosen) && *endpointFor(*chosen)==*address,"same endpoint via discovery");
    advertiser.stop();
    connect(listener,client,server,*endpointFor(*chosen));
    client.close();server.close();
    // Refusal/cancel never pretends to be a connected stream.
    auto state=client.connectTo(*address,now(),0x7f000001u,1000);
    end=now()+1200;
    while(state==ConnectStatus::Connecting && now()<end){
        state=client.pollConnect(now());std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(state==ConnectStatus::Error||state==ConnectStatus::TimedOut,"closed receiver refusal or timeout");
    check(!client.peer(),"failed connection drops offer");
    check(!client.connectError().empty(),"failed connection retains diagnostic stage");
    client.close();
    check(client.connectError().empty(),"explicit close clears diagnostic");
    check(client.connectTo({0,1},now())==ConnectStatus::Error,"invalid target fails closed");
    check(client.connectTo(*address,now(),0,0)==ConnectStatus::Error,"invalid timeout");
    std::cout<<"Direct IP and discovered TCP endpoints, real bidirectional loopback, bounds and cleanup passed.\n";
}
