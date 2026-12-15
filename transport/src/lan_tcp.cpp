#include "pwx/transport/lan_tcp.hpp"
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
#include <sys/select.h>
#include <unistd.h>
#endif

namespace pwx::transport {
namespace {
#ifdef _WIN32
using Socket=SOCKET;
using SockLen=int;
constexpr Socket invalid=INVALID_SOCKET;
struct SocketRuntime {
    bool ready=false;
    SocketRuntime(){WSADATA d{};ready=WSAStartup(MAKEWORD(2,2),&d)==0;}
    ~SocketRuntime(){if(ready) WSACleanup();}
};
void closeSocket(Socket s){closesocket(s);}
bool nonblock(Socket s){u_long on=1;return ioctlsocket(s,FIONBIO,&on)==0;}
bool wouldBlock(){const auto e=WSAGetLastError();return e==WSAEWOULDBLOCK||e==WSAEINTR;}
int socketError(){return WSAGetLastError();}
bool inProgress(){const auto e=socketError();return e==WSAEWOULDBLOCK||e==WSAEINPROGRESS||e==WSAEALREADY;}
#else
using Socket=int;
using SockLen=socklen_t;
constexpr Socket invalid=-1;
struct SocketRuntime {bool ready=true;};
void closeSocket(Socket s){::close(s);}
bool nonblock(Socket s){
    const auto flags=fcntl(s,F_GETFL,0);
    return flags>=0 && fcntl(s,F_SETFL,flags|O_NONBLOCK)==0;
}
bool wouldBlock(){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR;}
int socketError(){return errno;}
bool inProgress(){
#ifdef __3DS__
    // SOC may report would-block while the native connect is pending.
    if(errno==EAGAIN||errno==EWOULDBLOCK)return true;
#endif
    return errno==EINPROGRESS||errno==EALREADY||errno==EINTR;
}
#endif
sockaddr_in address(Ipv4Endpoint e){
    sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(e.ipv4);a.sin_port=htons(e.port);
    return a;
}
Ipv4Endpoint endpoint(const sockaddr_in& a){return {ntohl(a.sin_addr.s_addr),ntohs(a.sin_port)};}
bool connectedTo(Socket s,Ipv4Endpoint expected){
    sockaddr_in actual{};SockLen len=sizeof(actual);
    return getpeername(s,reinterpret_cast<sockaddr*>(&actual),&len)==0 &&
           len==sizeof(actual) && actual.sin_family==AF_INET && endpoint(actual)==expected;
}
bool setup(Socket s){
#ifdef SO_NOSIGPIPE
    const int on=1;
    if(setsockopt(s,SOL_SOCKET,SO_NOSIGPIPE,reinterpret_cast<const char*>(&on),sizeof(on))!=0)return false;
#endif
    return nonblock(s);
}
#ifdef MSG_NOSIGNAL
constexpr int sendFlags=MSG_NOSIGNAL;
#else
constexpr int sendFlags=0;
#endif
}
struct LanTcp::Impl {
    SocketRuntime runtime;
    Socket socket=invalid;
    ConnectStatus status=ConnectStatus::Closed;
    std::optional<Ipv4Endpoint> remote;
    std::uint64_t started=0,timeout=0;
    const char* failure=nullptr;
    int nativeError=0;
    ConnectStatus fail(const char* stage,int error,ConnectStatus result=ConnectStatus::Error) noexcept {
        failure=stage;nativeError=error;reset(result);return status;
    }
    void reset(ConnectStatus s) noexcept {
        if(socket!=invalid)closeSocket(socket);
        socket=invalid;status=s;remote.reset();started=timeout=0;
    }
};
LanTcp::LanTcp():impl_(std::make_unique<Impl>()){}
LanTcp::~LanTcp(){close();}
void LanTcp::close() noexcept{impl_->reset(ConnectStatus::Closed);impl_->failure=nullptr;impl_->nativeError=0;}
std::string LanTcp::connectError() const {
    const auto& i=*impl_;
    if(!i.failure)return {};
    return std::string(i.failure)+" (socket error "+std::to_string(i.nativeError)+")";
}
ConnectStatus LanTcp::status() const noexcept{return impl_->status;}
std::optional<Ipv4Endpoint> LanTcp::peer() const noexcept{return impl_->remote;}

ConnectStatus LanTcp::connectTo(Ipv4Endpoint remote,std::uint64_t now,
                                std::uint32_t localIpv4,std::uint64_t timeout){
    close();
    auto& i=*impl_;
    if(!i.runtime.ready || !validUnicast(remote) || !timeout || timeout>30000 ||
       (localIpv4 && !validUnicast({localIpv4,1})))return i.fail("Invalid connection parameters",0);
    i.socket=::socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(i.socket==invalid)return i.fail("Open TCP socket",socketError());
    if(!setup(i.socket))return i.fail("Set nonblocking TCP",socketError());
#ifndef __3DS__
    if(localIpv4){
        auto local=address({localIpv4,0});
        if(::bind(i.socket,reinterpret_cast<const sockaddr*>(&local),sizeof(local))!=0){
            return i.fail("Bind local TCP address",socketError());
        }
    }
#endif
    // The 3DS SOC service has one Wi-Fi interface. Let it assign the
    // outbound ephemeral source port/address, rather than explicitly bind
    // the client socket. The enclosing pilot still validates the subnet.
    auto a=address(remote);
    i.remote=remote;i.started=now;i.timeout=timeout;
    if(::connect(i.socket,reinterpret_cast<const sockaddr*>(&a),sizeof(a))==0){
        if(connectedTo(i.socket,remote))return i.status=ConnectStatus::Connected;
        return i.fail("Verify TCP peer",socketError());
    }
    if(inProgress())return i.status=ConnectStatus::Connecting;
    return i.fail("Start TCP connect",socketError());
}
ConnectStatus LanTcp::pollConnect(std::uint64_t now){
    auto& i=*impl_;
    if(i.status!=ConnectStatus::Connecting)return i.status;
    if(now<i.started || now-i.started>=i.timeout)return i.fail("TCP connect timeout",0,ConnectStatus::TimedOut);
#ifndef _WIN32
    if(i.socket>=FD_SETSIZE)return i.fail("TCP descriptor out of range",0);
#endif
    fd_set writeSet,errorSet;
    FD_ZERO(&writeSet);FD_ZERO(&errorSet);
    FD_SET(i.socket,&writeSet);FD_SET(i.socket,&errorSet);
    timeval immediate{};
#ifdef _WIN32
    const int ready=::select(0,nullptr,&writeSet,&errorSet,&immediate);
#else
    const int ready=::select(i.socket+1,nullptr,&writeSet,&errorSet,&immediate);
#endif
    if(ready==0)return i.status;
    if(ready<0){
        if(wouldBlock())return i.status;
        return i.fail("Poll TCP connect",socketError());
    }
#ifdef __3DS__
    // libctru's SO_ERROR has historically returned an unsupported-option
    // error. Complete a nonblocking connect using the native EISCONN path.
    auto a=address(*i.remote);
    if(::connect(i.socket,reinterpret_cast<const sockaddr*>(&a),sizeof(a))==0 || errno==EISCONN){
        if(connectedTo(i.socket,*i.remote))return i.status=ConnectStatus::Connected;
        return i.fail("Verify TCP peer",socketError());
    }
    if(inProgress())return i.status;
    return i.fail("Complete TCP connect",socketError());
#else
    int error=0;SockLen size=sizeof(error);
    if(getsockopt(i.socket,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&error),&size)!=0)
        return i.fail("Read TCP connect status",socketError());
    if(error||size!=sizeof(error))return i.fail("Complete TCP connect",error);
    if(!connectedTo(i.socket,*i.remote))return i.fail("Verify TCP peer",socketError());
    return i.status=ConnectStatus::Connected;
#endif
}
IoResult LanTcp::read(std::uint8_t* buffer,std::size_t cap){
    auto& i=*impl_;
    if(i.status==ConnectStatus::Closed)return {IoStatus::Closed,0};
    if(i.status!=ConnectStatus::Connected || !buffer || !cap)return {IoStatus::Error,0};
    const auto count=recv(i.socket,reinterpret_cast<char*>(buffer),
                          static_cast<int>(std::min(cap,kStreamChunkLimit)),0);
    if(count>0)return {IoStatus::Progress,static_cast<std::size_t>(count)};
    if(count==0){i.reset(ConnectStatus::Closed);return {IoStatus::Closed,0};}
    if(wouldBlock())return {IoStatus::WouldBlock,0};
    i.reset(ConnectStatus::Error);return {IoStatus::Error,0};
}
IoResult LanTcp::write(const std::uint8_t* data,std::size_t count){
    auto& i=*impl_;
    if(i.status==ConnectStatus::Closed)return {IoStatus::Closed,0};
    if(i.status!=ConnectStatus::Connected || !data || !count)return {IoStatus::Error,0};
    const auto sent=send(i.socket,reinterpret_cast<const char*>(data),
                         static_cast<int>(std::min(count,kStreamChunkLimit)),sendFlags);
    if(sent>0)return {IoStatus::Progress,static_cast<std::size_t>(sent)};
    if(sent<0 && wouldBlock())return {IoStatus::WouldBlock,0};
    i.reset(sent==0?ConnectStatus::Closed:ConnectStatus::Error);
    return {sent==0?IoStatus::Closed:IoStatus::Error,0};
}
struct LanTcpListener::Impl {
    SocketRuntime runtime;
    Socket socket=invalid;
};
LanTcpListener::LanTcpListener():impl_(std::make_unique<Impl>()){}
LanTcpListener::~LanTcpListener(){close();}
void LanTcpListener::close() noexcept {
    if(impl_->socket!=invalid)closeSocket(impl_->socket);
    impl_->socket=invalid;
}
bool LanTcpListener::open(std::uint32_t ip,std::uint16_t port){
    close();
    // Require a specific local interface, not INADDR_ANY. An adapter obtains
    // the Wi-Fi address from the OS and displays this actual endpoint.
    if(!impl_->runtime.ready || !validUnicast({ip,1}))return false;
    auto& socket=impl_->socket;
    socket=::socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(socket==invalid)return false;
#ifdef _WIN32
    const int exclusive=1;
    if(setsockopt(socket,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive))!=0){
        close();return false;
    }
#endif
    auto a=address({ip,port});
    if(!setup(socket) || ::bind(socket,reinterpret_cast<const sockaddr*>(&a),sizeof(a))!=0 ||
       ::listen(socket,1)!=0){close();return false;}
    return true;
}
std::optional<Ipv4Endpoint> LanTcpListener::localEndpoint() const noexcept {
    if(impl_->socket==invalid)return std::nullopt;
    sockaddr_in a{};SockLen len=sizeof(a);
    if(getsockname(impl_->socket,reinterpret_cast<sockaddr*>(&a),&len)!=0 || len!=sizeof(a) ||
       a.sin_family!=AF_INET)return std::nullopt;
    const auto e=endpoint(a);
    return validUnicast(e)?std::optional<Ipv4Endpoint>(e):std::nullopt;
}
AcceptStatus LanTcpListener::accept(LanTcp& target){
    if(impl_->socket==invalid || target.status()!=ConnectStatus::Closed ||
       !target.impl_->runtime.ready)return AcceptStatus::Error;
    sockaddr_in from{};SockLen len=sizeof(from);
    const auto accepted=::accept(impl_->socket,reinterpret_cast<sockaddr*>(&from),&len);
    if(accepted==invalid)return wouldBlock()?AcceptStatus::Empty:AcceptStatus::Error;
    const auto remote=endpoint(from);
    if(len!=sizeof(from) || from.sin_family!=AF_INET || !validUnicast(remote) || !setup(accepted)){
        closeSocket(accepted);return AcceptStatus::Error;
    }
    target.impl_->socket=accepted;target.impl_->remote=remote;
    target.impl_->status=ConnectStatus::Connected;
    // One attempt per receive invitation. No second connection accepted
    // while pairing. The adapter can explicitly reopen after cancel.
    close();
    return AcceptStatus::Accepted;
}
}
