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
bool inProgress(){const auto e=WSAGetLastError();return e==WSAEWOULDBLOCK||e==WSAEINPROGRESS||e==WSAEALREADY;}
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
bool inProgress(){return errno==EINPROGRESS||errno==EALREADY||errno==EINTR;}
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
    void reset(ConnectStatus s) noexcept {
        if(socket!=invalid)closeSocket(socket);
        socket=invalid;status=s;remote.reset();started=timeout=0;
    }
};
LanTcp::LanTcp():impl_(std::make_unique<Impl>()){}
LanTcp::~LanTcp(){close();}
void LanTcp::close() noexcept{impl_->reset(ConnectStatus::Closed);}
ConnectStatus LanTcp::status() const noexcept{return impl_->status;}
std::optional<Ipv4Endpoint> LanTcp::peer() const noexcept{return impl_->remote;}

ConnectStatus LanTcp::connectTo(Ipv4Endpoint remote,std::uint64_t now,
                                std::uint32_t localIpv4,std::uint64_t timeout){
    close();
    auto& i=*impl_;
    if(!i.runtime.ready || !validUnicast(remote) || !timeout || timeout>30000 ||
       (localIpv4 && !validUnicast({localIpv4,1})))return i.status=ConnectStatus::Error;
    i.socket=::socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(i.socket==invalid || !setup(i.socket)){i.reset(ConnectStatus::Error);return i.status;}
    if(localIpv4){
        auto local=address({localIpv4,0});
        if(::bind(i.socket,reinterpret_cast<const sockaddr*>(&local),sizeof(local))!=0){
            i.reset(ConnectStatus::Error);return i.status;
        }
    }
    auto a=address(remote);
    i.remote=remote;i.started=now;i.timeout=timeout;
    if(::connect(i.socket,reinterpret_cast<const sockaddr*>(&a),sizeof(a))==0){
        if(connectedTo(i.socket,remote))return i.status=ConnectStatus::Connected;
        i.reset(ConnectStatus::Error);return i.status;
    }
    if(inProgress())return i.status=ConnectStatus::Connecting;
    i.reset(ConnectStatus::Error);return i.status;
}
ConnectStatus LanTcp::pollConnect(std::uint64_t now){
    auto& i=*impl_;
    if(i.status!=ConnectStatus::Connecting)return i.status;
    if(now<i.started || now-i.started>=i.timeout){i.reset(ConnectStatus::TimedOut);return i.status;}
#ifndef _WIN32
    if(i.socket>=FD_SETSIZE){i.reset(ConnectStatus::Error);return i.status;}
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
        i.reset(ConnectStatus::Error);return i.status;
    }
#ifdef __3DS__
    // libctru's SO_ERROR has historically returned an unsupported-option
    // error. Complete a nonblocking connect using the native EISCONN path.
    auto a=address(*i.remote);
    if(::connect(i.socket,reinterpret_cast<const sockaddr*>(&a),sizeof(a))==0 || errno==EISCONN){
        if(connectedTo(i.socket,*i.remote))return i.status=ConnectStatus::Connected;
        i.reset(ConnectStatus::Error);return i.status;
    }
    if(inProgress())return i.status;
    i.reset(ConnectStatus::Error);return i.status;
#else
    int error=0;SockLen size=sizeof(error);
    if(getsockopt(i.socket,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&error),&size)!=0 ||
       error || size!=sizeof(error) || !connectedTo(i.socket,*i.remote)){
        i.reset(ConnectStatus::Error);return i.status;
    }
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
