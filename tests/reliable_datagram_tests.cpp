#include "pwx/transport/reliable_datagram.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/transport/departure_exchange.hpp"
#include "pwx/transport/stroll_return.hpp"
#include <fstream>
#include <algorithm>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <vector>
using namespace pwx::transport;
namespace {
using Bytes=std::vector<std::uint8_t>;
void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<"\n";std::exit(1);}}
struct Bus {
    std::deque<Bytes> queues[2];
    bool closed[2]{},dropAll=false;
    unsigned data[2]{},ack[2]{},busy[2]{};
};
class Radio final:public DatagramRadio{
    std::shared_ptr<Bus> bus_;unsigned side_;
public:
    Radio(std::shared_ptr<Bus> b,unsigned s):bus_(std::move(b)),side_(s){}
    IoResult send(const std::uint8_t* p,std::size_t n) override{
        if(bus_->closed[side_]||bus_->closed[1-side_])return {IoStatus::Closed,0};
        if(++bus_->busy[side_]%13==0)return {IoStatus::WouldBlock,0};
        const auto count=p[20]==1?++bus_->data[side_]:++bus_->ack[side_];
        // Lose first and every seventh data/ack; duplicate some delivered packets.
        if(!bus_->dropAll&&count!=1&&count%7!=0){
            auto& q=bus_->queues[1-side_];
            q.emplace_back(p,p+n);if(count%4==0)q.emplace_back(p,p+n);
        }
        return {IoStatus::Progress,n};
    }
    IoResult receive(std::uint8_t* p,std::size_t n) override{
        auto& q=bus_->queues[side_];
        if(q.empty())return {bus_->closed[1-side_]?IoStatus::Closed:IoStatus::WouldBlock,0};
        auto packet=std::move(q.front());q.pop_front();
        if(packet.size()>n)return {IoStatus::Error,0};
        std::copy(packet.begin(),packet.end(),p);return {IoStatus::Progress,packet.size()};
    }
    void close() noexcept override{bus_->closed[side_]=true;}
};
DatagramSessionId id(){DatagramSessionId n{};n[0]=0x41;return n;}
std::unique_ptr<ReliableDatagramStream> link(std::shared_ptr<Bus> b,unsigned side,DatagramSessionId token=id()){
    return std::make_unique<ReliableDatagramStream>(std::make_unique<Radio>(std::move(b),side),token);
}
}
int main(int argc,char** argv){
    auto b=std::make_shared<Bus>();
    {
        auto a=link(b,0),c=link(b,1);
        Bytes source(128*1024),dest(source.size());for(std::size_t k=0;k<source.size();++k)source[k]=std::uint8_t(k*31u+k/1024);
        std::size_t written=0,read=0;
        for(std::uint64_t now=1;now<120000&&(written<source.size()||read<source.size());now+=16){
            a->poll(now);c->poll(now);
            if(written<source.size()){
                auto r=a->write(source.data()+written,source.size()-written);
                check(r.status==IoStatus::Progress||r.status==IoStatus::WouldBlock,"reliable retry write");
                written+=r.count;
            }
            if(read<dest.size()){
                auto r=c->read(dest.data()+read,std::min<std::size_t>(397,dest.size()-read));
                check(r.status==IoStatus::Progress||r.status==IoStatus::WouldBlock,"bounded read");
                read+=r.count;
            }
        }
        check(written==source.size()&&read==source.size()&&source==dest,"entire 128KiB session transmitted exactly once under loss and duplicates");
    }
    check(b->closed[0]&&b->closed[1],"destruction closes radio");
    {
        auto dropped=std::make_shared<Bus>();dropped->dropAll=true;
        auto a=link(dropped,0),c=link(dropped,1);
        const std::uint8_t byte=7;
        check(a->write(&byte,1).status==IoStatus::WouldBlock,"enqueue packet not yet acknowledged");
        for(std::uint64_t n=1;n<11000;n+=100){a->poll(n);c->poll(n);}
        check(a->status()==ConnectStatus::TimedOut&&a->write(&byte,1).status==IoStatus::Error,"never credit unacknowledged packet");
    }
    {
        auto radio=std::make_shared<Bus>();auto a=link(radio,0),c=link(radio,1);
        const std::uint8_t one=1,two=2;
        check(a->write(&one,1).status==IoStatus::WouldBlock&&a->write(&two,1).status==IoStatus::Error,"reject changed pending write");
    }
    {
        auto radio=std::make_shared<Bus>();auto a=link(radio,0),c=link(radio,1,DatagramSessionId{0x42});
        auto value=std::uint8_t(1);
        a->write(&value,1);
        for(std::uint64_t now=1;now<11000;now+=16){a->poll(now);c->poll(now);}
        check(c->read(&value,1).count==0&&a->status()==ConnectStatus::TimedOut,"foreign session cannot inject data or ACK");
    }
    {
        auto radio=std::make_shared<Bus>();ConnectionPilot a,b;
        check(a.startConnected(link(radio,0),PairSide::Sender,1)&&b.startConnected(link(radio,1),PairSide::Receiver,1),"non-IP TLS starts");
        bool approvedA=false,approvedB=false;
        for(std::uint64_t now=1;now<30000;now+=16){
            auto x=a.tick(now),y=b.tick(now);
            if(x==PilotState::Error||y==PilotState::Error)std::cerr<<"at "<<now<<" states "<<int(x)<<" "<<int(y)<<" messages "<<a.message()<<" | "<<b.message()<<"\n";
            check(x!=PilotState::Error&&y!=PilotState::Error,"TLS remains healthy through packet loss");
            if(!approvedA&&x==PilotState::Confirm&&y==PilotState::Confirm){
                check(a.pairingCode()==b.pairingCode(),"same authenticated six-digit comparison");
                check(a.approve(now),"sender approves");approvedA=true;
            }
            // Peer approval deliberately delayed; radio must keep processing ACKs
            // even while secure-link state is waiting for human confirmation.
            if(approvedA&&!approvedB&&now>5000&&y==PilotState::Confirm){check(b.approve(now),"receiver approves");approvedB=true;}
            if(x==PilotState::Success&&y==PilotState::Success)break;
        }
        check(approvedA&&approvedB&&a.state()==PilotState::Success&&b.state()==PilotState::Success,"secure no-save radio diagnostic verified");
    }
    check(argc==2,"synthetic walk fixture path");
    std::ifstream input(argv[1]);std::string doc{std::istreambuf_iterator<char>(input),{}};
    check(!doc.empty(),"read synthetic walk fixture");
    doc.insert(doc.rfind('}'),",\"transfer\":{\"schema\":1,\"walk_id\":\"0123456789abcdef0123456789abcdef\","
        "\"departure_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}");
    doc.append(70000,' ');
    StrollHandoff host(PairSide::Sender,[](const auto&){return true;}),walker(PairSide::Receiver,[](const auto&){return true;});
    check(host.startHost(doc),"stage synthetic walk");
    std::uint64_t now=1;
    auto pair=[&](ConnectionPilot& a,ConnectionPilot& b){
        auto radio=std::make_shared<Bus>();
        check(a.startConnected(link(radio,0),PairSide::Sender,now)&&b.startConnected(link(radio,1),PairSide::Receiver,now),"open radio pair");
        for(auto end=now+30000;now<end;now+=16){
            a.tick(now);b.tick(now);
            check(a.state()!=PilotState::Error&&b.state()!=PilotState::Error,"pair stays connected");
            if(a.state()==PilotState::Confirm&&b.state()==PilotState::Confirm){
                check(a.pairingCode()==b.pairingCode()&&a.approve(now)&&b.approve(now),"authenticate radio pair");
            }
            if(a.pairedLink()&&b.pairedLink())return;
        }
        check(false,"radio pairing deadline");
    };
    {
        ConnectionPilot a(ReceivePurpose::Walk),b(ReceivePurpose::Walk);pair(a,b);
        DepartureExchange sender(*a.pairedLink(),PairSide::Sender,host),receiver(*b.pairedLink(),PairSide::Receiver,walker);
        unsigned writes=0;
        for(auto end=now+120000;now<end;now+=16){
            a.tick(now);b.tick(now);sender.tick(now);receiver.tick(now);
            check(sender.state()!=DepartureState::Error&&receiver.state()!=DepartureState::Error,"lossy radio handoff healthy");
            if(receiver.state()==DepartureState::ReviewOffer){
                std::string error;check(receiver.offeredSession(error)!=nullptr&&receiver.acceptOffer(now),"review then accept offered walk");
            }
            if(sender.state()==DepartureState::ReviewCommit){
                check(sender.commitDeparture([&](const auto&,const auto&){++writes;return true;},now),"commit synthetic departure once");
            }
            if(sender.state()==DepartureState::Complete&&receiver.state()==DepartureState::Complete)break;
        }
        check(writes==1&&sender.state()==DepartureState::Complete&&receiver.state()==DepartureState::Complete,
            "large encrypted departure exactly once over unreliable radio");
    }
    {
        ConnectionPilot a(ReceivePurpose::Return),b(ReceivePurpose::Return);pair(a,b);
        ReturnChannel sender(*a.pairedLink(),PairSide::Sender),receiver(*b.pairedLink(),PairSide::Receiver);
        auto offer=makeReturnOffer(*walker.record(),ReturnResults{500,10,{},{},{},false,std::vector<std::uint8_t>(3845,117)});
        check(offer&&sender.queue(*offer,now),"queue authenticated walk rewards");
        unsigned writes=0;bool received=false;
        for(auto end=now+30000;now<end;now+=16){
            a.tick(now);b.tick(now);
            if(auto r=receiver.tick(now)){
                check(r->results.supplement==offer->results.supplement,"exact authenticated supplementary records");
                auto receipt=makeReturnReceipt(*host.record(),*r,[&](const auto&){++writes;return true;});
                check(receipt&&receiver.queue(*receipt,now),"verify and commit return before issuing receipt");
            }
            if(auto r=sender.tick(now)){
                check(verifyReturnReceipt(*walker.record(),*offer,*r),"exact return receipt over radio");received=true;
            }
            check(!sender.failed()&&!receiver.failed(),"return channels healthy");
            if(received&&!receiver.pending())break;
        }
        check(received&&writes==1,"return completed exactly once");
    }
    std::cout<<"Reliable datagram stream: 128KiB, loss/duplicates/busy, isolation, timeout, TLS pairing passed.\n";
}
