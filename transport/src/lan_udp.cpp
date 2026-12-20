#include "pwx/transport/lan_udp.hpp"
#include <algorithm>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace pwx::transport {
namespace {
#ifdef _WIN32
using Socket=SOCKET;
using SockLen=int;
constexpr Socket invalid=INVALID_SOCKET;
void closeSocket(Socket s){closesocket(s);}
bool nonblock(Socket s){u_long on=1;return ioctlsocket(s,FIONBIO,&on)==0;}
bool wouldBlock(){return WSAGetLastError()==WSAEWOULDBLOCK;}
int socketError(){return WSAGetLastError();}
#else
using Socket=int;
using SockLen=socklen_t;
constexpr Socket invalid=-1;
void closeSocket(Socket s){::close(s);}
bool nonblock(Socket s){
    const auto flags=fcntl(s,F_GETFL,0);
    return flags>=0 && fcntl(s,F_SETFL,flags|O_NONBLOCK)==0;
}
bool wouldBlock(){return errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR;}
int socketError(){return errno;}
#endif
sockaddr_in address(std::uint32_t ip,std::uint16_t port){
    sockaddr_in a{};
    a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(ip);a.sin_port=htons(port);
    return a;
}
}
struct LanUdp::Impl {
    Socket socket=invalid;
    bool listener=false;
    const char* failure=nullptr;
    int error=0;
    bool fail(const char* stage,int code) noexcept {failure=stage;error=code;return false;}
#ifdef _WIN32
    bool ready=false;
    Impl(){WSADATA data{};ready=WSAStartup(MAKEWORD(2,2),&data)==0;}
    ~Impl(){if(ready) WSACleanup();}
#else
    bool ready=true;
#endif
};
LanUdp::LanUdp():impl_(std::make_unique<Impl>()){}
LanUdp::~LanUdp(){close();}
void LanUdp::close() noexcept {
    if(impl_->socket!=invalid) closeSocket(impl_->socket);
    impl_->socket=invalid;impl_->listener=false;
    impl_->failure=nullptr;impl_->error=0;
}
bool LanUdp::openListener(std::uint16_t port,std::uint32_t localIpv4){
    close();
    if(!impl_->ready) return false;
    impl_->socket=::socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(impl_->socket==invalid) return false;
#ifdef _WIN32
    // No ambiguous delivery or port sharing with another local process.
    const int exclusive=1;
    if(setsockopt(impl_->socket,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,
                  reinterpret_cast<const char*>(&exclusive),sizeof(exclusive))!=0){close();return false;}
#endif
    auto a=address(localIpv4,port);
    if(!nonblock(impl_->socket) || ::bind(impl_->socket,reinterpret_cast<const sockaddr*>(&a),sizeof(a))!=0){
        close();return false;
    }
    impl_->listener=true;
    return true;
}
std::string LanUdp::lastError() const {
    if(!impl_->failure)return {};
    return std::string(impl_->failure)+" (socket error "+std::to_string(impl_->error)+")";
}
bool LanUdp::openBroadcaster(){
    close();
    if(!impl_->ready)return impl_->fail("Initialize UDP",0);
    impl_->socket=::socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(impl_->socket==invalid)return impl_->fail("Open UDP socket",socketError());
    const int on=1;
    if(setsockopt(impl_->socket,SOL_SOCKET,SO_BROADCAST,reinterpret_cast<const char*>(&on),sizeof(on))!=0){
        const auto e=socketError();close();return impl_->fail("Set SO_BROADCAST",e);
    }
    if(!nonblock(impl_->socket)){
        const auto e=socketError();close();return impl_->fail("Set UDP nonblocking",e);
    }
    return true;
}
bool LanUdp::broadcast(const Beacon& beacon,std::uint32_t destination,std::uint16_t discoveryPort){
    impl_->failure=nullptr;impl_->error=0;
    if(impl_->socket==invalid || impl_->listener || !destination || !discoveryPort)
        return impl_->fail("Invalid broadcast socket or address",0);
    auto bytes=encodeBeacon(beacon);
    if(!bytes)return impl_->fail("Invalid beacon",0);
    return send(bytes->data(),bytes->size(),destination,discoveryPort);
}
bool LanUdp::send(const std::uint8_t* data,std::size_t count,std::uint32_t destination,std::uint16_t port){
    impl_->failure=nullptr;impl_->error=0;
    if(impl_->socket==invalid || !data || !count || count>kMaxDiscoveryDatagram || !destination || !port)
        return impl_->fail("Invalid UDP socket or datagram",0);
    const auto a=address(destination,port);
    const auto sent=sendto(impl_->socket,reinterpret_cast<const char*>(data),
        static_cast<int>(count),0,reinterpret_cast<const sockaddr*>(&a),sizeof(a));
    if(sent<0)return impl_->fail("Send UDP datagram",socketError());
    if(static_cast<std::size_t>(sent)!=count)return impl_->fail("Incomplete UDP datagram",0);
    return true;
}
PollStatus LanUdp::poll(Datagram& datagram,std::size_t limit){
    datagram={};
    if(impl_->socket==invalid || limit>kMaxDiscoveryDatagram || !limit) return PollStatus::Error;
    sockaddr_in from{};SockLen len=sizeof(from);
    // One extra byte detects oversized datagrams on POSIX; Winsock returns
    // WSAEMSGSIZE for truncation. Never accept a valid-looking prefix.
    std::array<std::uint8_t,kMaxDiscoveryDatagram+1> buffer{};
    const auto count=recvfrom(impl_->socket,reinterpret_cast<char*>(buffer.data()),
        static_cast<int>(limit+1),0,reinterpret_cast<sockaddr*>(&from),&len);
    if(count<0){
#ifdef _WIN32
        // Windows reports an ICMP port-unreachable from an earlier UDP send
        // as WSAECONNRESET on this socket. Another receiver may still reply.
        if(WSAGetLastError()==WSAEMSGSIZE || WSAGetLastError()==WSAECONNRESET)
            return PollStatus::Ignored;
#endif
        return wouldBlock()?PollStatus::Empty:PollStatus::Error;
    }
    if(!count || static_cast<std::size_t>(count)>limit ||
       len!=sizeof(from) || from.sin_family!=AF_INET) return PollStatus::Ignored;
    datagram.count=static_cast<std::size_t>(count);
    std::copy_n(buffer.begin(),datagram.count,datagram.bytes.begin());
    datagram.sourceIpv4=ntohl(from.sin_addr.s_addr);
    datagram.sourcePort=ntohs(from.sin_port);
    return PollStatus::Received;
}
std::uint16_t LanUdp::localPort() const noexcept {
    if(impl_->socket==invalid) return 0;
    sockaddr_in a{};SockLen len=sizeof(a);
    if(getsockname(impl_->socket,reinterpret_cast<sockaddr*>(&a),&len)!=0 || len!=sizeof(a)) return 0;
    return ntohs(a.sin_port);
}
bool ReceiveAdvertiser::start(const Beacon& beacon,
                              const std::vector<std::uint32_t>& destinations,
                              std::uint16_t discoveryPort) {
    stop();
    if(!encodeBeacon(beacon) || !discoveryPort || destinations.empty() ||
       destinations.size()>8 ||
       std::any_of(destinations.begin(),destinations.end(),[](auto d){return !d;}) ||
       !udp_.openBroadcaster()) return false;
    beacon_=beacon;destinations_=destinations;port_=discoveryPort;active_=true;
    return true;
}
bool ReceiveAdvertiser::tick(std::uint64_t now) {
    if(!active_) return false;
    if(lastSent_ && now>=*lastSent_ && now-*lastSent_<kBeaconIntervalMs) return lastSendOk_;
    lastSent_=now;
    bool sent=false;
    for(auto address:destinations_) sent=udp_.broadcast(beacon_,address,port_)||sent;
    lastSendOk_=sent;
    return sent;
}
void ReceiveAdvertiser::stop() noexcept {
    udp_.close();destinations_.clear();lastSent_.reset();port_=0;active_=false;lastSendOk_=false;
}
bool SendBrowser::start(ReceivePurpose purpose,std::uint16_t port) {
    stop();
    if(purpose!=ReceivePurpose::Walk && purpose!=ReceivePurpose::Return &&
       purpose!=ReceivePurpose::TrainerExchange && purpose!=ReceivePurpose::Diagnostic) return false;
    if(!udp_.openListener(port)) return false;
    list_.emplace(purpose);return true;
}
bool SendBrowser::tick(std::uint64_t now) {
    if(!list_) return false;
    // Bounded per-call work, even on a busy or hostile LAN.
    for(unsigned i=0;i<64;++i) {
        Datagram d;
        const auto status=udp_.poll(d);
        if(status==PollStatus::Empty) break;
        if(status==PollStatus::Error){stop();return false;}
        if(status==PollStatus::Received) list_->observe(d.bytes.data(),d.count,d.sourceIpv4,now);
    }
    return true;
}
bool SendBrowser::observe(const std::uint8_t* bytes,std::size_t count,std::uint32_t source,std::uint64_t now){
    return list_ && list_->observe(bytes,count,source,now);
}
std::vector<Candidate> SendBrowser::available(std::uint64_t now) {
    return list_?list_->available(now):std::vector<Candidate>{};
}
std::optional<Candidate> SendBrowser::select(const ReceiveId& id,std::uint32_t ipv4,
                                             std::uint64_t now) {
    for(auto& c:available(now)) {
        if(c.beacon.id==id && c.ipv4==ipv4) {
            stop();return c;
        }
    }
    return std::nullopt;
}
void SendBrowser::stop() noexcept { list_.reset();udp_.close(); }

}
