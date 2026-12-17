#include "pwx/transport/reliable_datagram.hpp"
#include <algorithm>
#include <deque>
#include <limits>
#include <optional>
#include <vector>

namespace pwx::transport {
namespace {
constexpr std::array<std::uint8_t,4> magic{{'O','W','D','1'}};
constexpr std::uint8_t data=1,ack=2;
constexpr std::size_t rxLimit=256*1024;
constexpr std::uint64_t resendMs=80,limitMs=10000;
using Packet=std::vector<std::uint8_t>;
void put32(Packet& p,std::size_t i,std::uint32_t n){for(unsigned j=0;j<4;++j)p[i+j]=std::uint8_t(n>>(24-j*8));}
std::uint32_t get32(const std::uint8_t* p){return (std::uint32_t(p[0])<<24)|(std::uint32_t(p[1])<<16)|(std::uint32_t(p[2])<<8)|p[3];}
Packet frame(const DatagramSessionId& id,std::uint8_t type,std::uint32_t seq,const std::uint8_t* bytes,std::size_t n){
    Packet p(kReliablePacketHeader+n);
    std::copy(magic.begin(),magic.end(),p.begin());std::copy(id.begin(),id.end(),p.begin()+4);
    p[20]=type;put32(p,21,seq);p[25]=std::uint8_t(n>>8);p[26]=std::uint8_t(n);
    if(n)std::copy_n(bytes,n,p.begin()+kReliablePacketHeader);
    return p;
}
}
struct ReliableDatagramStream::Impl{
    std::unique_ptr<DatagramRadio> radio;
    DatagramSessionId id;
    ConnectStatus state=ConnectStatus::Connected;
    std::deque<std::uint8_t> rx;
    std::uint32_t writeSeq=1,readSeq=1;
    Packet pending,previous;
    std::optional<std::uint32_t> reply;
    unsigned replyCopies=0;
    std::uint64_t replyStart=0;
    bool confirmed=false;
    std::uint64_t now=0;
    std::optional<std::uint64_t> first,last;
    Impl(std::unique_ptr<DatagramRadio> r,DatagramSessionId i):radio(std::move(r)),id(i){
        if(!radio||std::all_of(id.begin(),id.end(),[](auto b){return b==0;}))state=ConnectStatus::Error;
    }
    void finish(ConnectStatus next){
        if(state==ConnectStatus::Closed||state==ConnectStatus::Error)return;
        state=next;if(radio)radio->close();
    }
    bool send(const Packet& bytes){
        const auto r=radio->send(bytes.data(),bytes.size());
        if(r.status==IoStatus::WouldBlock)return false;
        if(r.status!=IoStatus::Progress||r.count!=bytes.size()){finish(ConnectStatus::Error);return false;}
        return true;
    }
    void queueAck(std::uint32_t seq){
        // A final receiver may close immediately after consuming the last
        // record. Queue several copies before exposing its bytes to TLS.
        if(!reply||*reply!=seq){reply=seq;replyCopies=3;replyStart=now;}
    }
    void ingest(const std::uint8_t* p,std::size_t n){
        if(n<kReliablePacketHeader||n>kReliablePacketMax||
            !std::equal(magic.begin(),magic.end(),p)||!std::equal(id.begin(),id.end(),p+4))return;
        const auto type=p[20];const auto seq=get32(p+21);
        const auto len=std::size_t(p[25])*256+p[26];
        if(!seq||n!=kReliablePacketHeader+len)return;
        if(type==ack&&len==0){
            if(!pending.empty()&&first&&seq==writeSeq)confirmed=true;
            return;
        }
        if(type!=data||!len||len>kReliablePacketPayload)return;
        if(seq==readSeq-1&&readSeq>1){
            // Refuse conflicting retransmits, re-ack identical data only.
            if(previous.size()!=n||!std::equal(previous.begin(),previous.end(),p)){finish(ConnectStatus::Error);return;}
            queueAck(seq);return;
        }
        if(seq!=readSeq||rx.size()+len>rxLimit)return;
        if(readSeq==std::numeric_limits<std::uint32_t>::max()){finish(ConnectStatus::Error);return;}
        rx.insert(rx.end(),p+kReliablePacketHeader,p+n);
        previous.assign(p,p+n);queueAck(seq);++readSeq;
    }
};
ReliableDatagramStream::ReliableDatagramStream(std::unique_ptr<DatagramRadio> r,DatagramSessionId id):impl_(std::make_unique<Impl>(std::move(r),id)){}
ReliableDatagramStream::~ReliableDatagramStream(){close();}
ConnectStatus ReliableDatagramStream::status() const noexcept{return impl_->state;}
void ReliableDatagramStream::poll(std::uint64_t now){
    auto& i=*impl_;
    if(i.state!=ConnectStatus::Connected)return;
    if(now<i.now){i.finish(ConnectStatus::Error);return;}
    i.now=now;
    std::array<std::uint8_t,kReliablePacketMax> buf{};
    for(unsigned n=0;n<24;++n){
        const auto r=i.radio->receive(buf.data(),buf.size());
        if(r.status==IoStatus::WouldBlock)break;
        if(r.status!=IoStatus::Progress||!r.count||r.count>buf.size()){i.finish(r.status==IoStatus::Closed?ConnectStatus::Closed:ConnectStatus::Error);break;}
        i.ingest(buf.data(),r.count);
        if(i.state!=ConnectStatus::Connected)break;
    }
    if(i.state!=ConnectStatus::Connected)return;
    if(i.reply){
        if(now-i.replyStart>=limitMs){i.finish(ConnectStatus::TimedOut);return;}
        while(i.replyCopies&&i.state==ConnectStatus::Connected&&i.send(frame(i.id,ack,*i.reply,nullptr,0)))--i.replyCopies;
        if(!i.replyCopies)i.reply.reset();
    }
    if(i.state!=ConnectStatus::Connected||i.pending.empty()||i.confirmed)return;
    // Start deadline even when the radio is continuously busy.
    if(!i.first)i.first=now;
    if(now-*i.first>=limitMs){i.finish(ConnectStatus::TimedOut);return;}
    if(!i.last||now-*i.last>=resendMs){if(i.send(i.pending))i.last=now;}
}
IoResult ReliableDatagramStream::read(std::uint8_t* out,std::size_t n){
    auto& i=*impl_;
    if(!out||!n)return {IoStatus::Error,0};
    if(i.reply&&i.state==ConnectStatus::Connected)return {IoStatus::WouldBlock,0};
    const auto count=std::min(n,i.rx.size());
    if(count){for(std::size_t x=0;x<count;++x){out[x]=i.rx.front();i.rx.pop_front();}return {IoStatus::Progress,count};}
    if(i.state!=ConnectStatus::Connected)return {i.state==ConnectStatus::Closed?IoStatus::Closed:IoStatus::Error,0};
    return {IoStatus::WouldBlock,0};
}
IoResult ReliableDatagramStream::write(const std::uint8_t* bytes,std::size_t n){
    auto& i=*impl_;
    if(!bytes||!n)return {IoStatus::Error,0};
    if(!i.pending.empty()){
        const auto size=i.pending.size()-kReliablePacketHeader;
        if(n<size||!std::equal(i.pending.begin()+kReliablePacketHeader,i.pending.end(),bytes)){
            i.finish(ConnectStatus::Error);return {IoStatus::Error,0};
        }
        if(i.confirmed){
            i.pending.clear();i.first.reset();i.last.reset();i.confirmed=false;++i.writeSeq;
            return {IoStatus::Progress,size};
        }
    }
    if(i.state!=ConnectStatus::Connected)return {i.state==ConnectStatus::Closed?IoStatus::Closed:IoStatus::Error,0};
    if(i.pending.empty()){
        if(i.writeSeq==std::numeric_limits<std::uint32_t>::max()){i.finish(ConnectStatus::Error);return {IoStatus::Error,0};}
        i.pending=frame(i.id,data,i.writeSeq,bytes,std::min(n,kReliablePacketPayload));
    }
    return {IoStatus::WouldBlock,0};
}
void ReliableDatagramStream::close() noexcept{
    auto& i=*impl_;
    if(i.radio)i.radio->close();
    i.state=ConnectStatus::Closed;i.rx.clear();i.pending.clear();i.previous.clear();i.reply.reset();
}
}
