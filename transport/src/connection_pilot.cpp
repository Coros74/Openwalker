#include "pwx/transport/connection_pilot.hpp"
#include <psa/crypto.h>
#include <algorithm>
#include <array>

namespace pwx::transport {
namespace {
constexpr std::uint64_t kFindMs=120000,kTestMs=15000;
constexpr std::array<std::uint8_t,7> probe{{'O','W','T','E','S','T','1'}};
constexpr std::array<std::uint8_t,5> reply{{'O','W','O','K','1'}};
constexpr std::array<std::uint8_t,6> ack{{'O','W','A','C','K','1'}};
bool validNetwork(std::uint32_t ip,std::uint32_t mask){
    if(!validUnicast({ip,1}) || !mask)return false;
    const auto host=~mask;
    if((host&(host+1u))!=0)return false;
    return host<2 || ((ip&host)!=0 && (ip&host)!=host);
}
bool sameNetwork(std::uint32_t ip,std::uint32_t mask,Ipv4Endpoint e){
    return validUnicast(e) && validNetwork(e.ipv4,mask) &&
        (ip&mask)==(e.ipv4&mask);
}
bool expired(std::uint64_t now,std::uint64_t started,std::uint64_t limit){
    return now<started||now-started>=limit;
}
}
std::vector<std::uint32_t> pilotBroadcastTargets(std::uint32_t ip,std::uint32_t mask,
    std::uint32_t reported,bool nativeWifiBroadcastFallback){
    if(!validNetwork(ip,mask))return {};
    if((ip>>24)==127)return reported==ip?std::vector<std::uint32_t>{ip}:std::vector<std::uint32_t>{};
    if(~mask<=1)return {};
    const auto directed=ip|~mask;
    if(nativeWifiBroadcastFallback){
        // Do not trust a firmware broadcast value that disagrees with the
        // address/mask. Try the computed subnet address and all-hosts local
        // broadcast. SOC has only one Wi-Fi interface; never scan addresses.
        if(directed==0xffffffffu)return {directed};
        return {directed,0xffffffffu};
    }
    return reported==directed?std::vector<std::uint32_t>{directed}:std::vector<std::uint32_t>{};
}
struct ConnectionPilot::Impl {
    LanTcp stream;
    LanTcpListener listener;
    ReceiveAdvertiser advertiser;
    SendBrowser browser;
    std::unique_ptr<SecureLink> secure;
    PilotState state=PilotState::Idle;
    PairSide side=PairSide::Sender;
    std::uint32_t ip=0,mask=0;
    std::uint64_t phaseStart=0;
    std::optional<Ipv4Endpoint> endpoint;
    std::string message;
    unsigned testPhase=0;
    std::array<std::uint8_t,7> incoming{};
    std::size_t received=0;
    void close() noexcept{
        secure.reset();stream.close();listener.close();advertiser.stop();browser.stop();
        endpoint.reset();testPhase=0;received=0;
    }
    PilotState finish(PilotState result,std::string msg){
        close();message=std::move(msg);return state=result;
    }
    PilotState beginPairing(std::uint64_t now){
        advertiser.stop();browser.stop();listener.close();
        secure=std::make_unique<SecureLink>(stream,side,ReceivePurpose::Diagnostic);
        if(!secure->start(now))return finish(PilotState::Error,
            "Secure handshake could not start. Check Wi-Fi and retry.");
        message="Establishing encrypted connection...";return state=PilotState::Pairing;
    }
    template<std::size_t N>
    int readExpected(const std::array<std::uint8_t,N>& expected){
        auto r=secure->read(incoming.data()+received,N-received);
        if(r.status==IoStatus::WouldBlock)return 0;
        if(r.status!=IoStatus::Progress || r.count>N-received)return -1;
        received+=r.count;
        if(received<N)return 0;
        const bool match=std::equal(expected.begin(),expected.end(),incoming.begin());
        received=0;return match?1:-1;
    }
    PilotState diagnostic(std::uint64_t now){
        if(expired(now,phaseStart,kTestMs))return finish(PilotState::Error,"Test exchange timed out.");
        const auto failed=[this](){return finish(PilotState::Error,"Encrypted test exchange failed.");};
        if(side==PairSide::Sender){
            if(testPhase==0){
                if(!secure->queueWrite(probe.data(),probe.size()))return failed();
                testPhase=1;
            }else if(testPhase==1&&!secure->pendingWrite()){
                const auto got=readExpected(reply);
                if(got<0)return failed();
                if(got>0){
                    if(!secure->queueWrite(ack.data(),ack.size()))return failed();
                    testPhase=2;
                }
            }else if(testPhase==2&&!secure->pendingWrite())
                return finish(PilotState::Success,"Success! Encrypted test message and reply verified. No save data was sent.");
        }else{
            if(testPhase==0){
                const auto got=readExpected(probe);
                if(got<0)return failed();
                if(got>0){
                    if(!secure->queueWrite(reply.data(),reply.size()))return failed();
                    testPhase=1;
                }
            }else if(testPhase==1&&!secure->pendingWrite()){
                const auto got=readExpected(ack);
                if(got<0)return failed();
                if(got>0)return finish(PilotState::Success,"Success! Encrypted test message and reply verified. No save data was sent.");
            }
        }
        return state;
    }
};
ConnectionPilot::ConnectionPilot():impl_(std::make_unique<Impl>()){}
ConnectionPilot::~ConnectionPilot()=default;
PilotState ConnectionPilot::state() const noexcept{return impl_->state;}
std::string ConnectionPilot::message() const{return impl_->message;}
std::optional<Ipv4Endpoint> ConnectionPilot::receiverEndpoint() const noexcept{return impl_->endpoint;}
std::optional<PairingCode> ConnectionPilot::pairingCode() const{
    return impl_->secure?impl_->secure->code():std::nullopt;
}
void ConnectionPilot::cancel() noexcept{
    impl_->close();impl_->state=PilotState::Idle;impl_->message.clear();
}
bool ConnectionPilot::startReceive(std::uint32_t ip,std::uint32_t mask,std::uint32_t broadcast,
                                   std::string_view alias,std::uint64_t now,bool nativeWifiBroadcastFallback){
    cancel();auto& i=*impl_;
    if(!validNetwork(ip,mask)){
        i.finish(PilotState::Error,"Connect to a local Wi-Fi network first.");return false;
    }
    i.ip=ip;i.mask=mask;i.side=PairSide::Receiver;i.phaseStart=now;
    if(!i.listener.open(ip,kStreamPort)&&!i.listener.open(ip,0)){
        i.finish(PilotState::Error,"Cannot open a Wi-Fi listener.");return false;
    }
    i.endpoint=i.listener.localEndpoint();
    if(!i.endpoint){
        i.finish(PilotState::Error,"Cannot determine receiver IP and port.");return false;
    }
    Beacon beacon;beacon.purpose=ReceivePurpose::Diagnostic;beacon.port=i.endpoint->port;
    beacon.deviceName=std::string(alias);
    // A fresh opaque receive ID; use the actual platform CSPRNG.
    if(psa_crypto_init()!=PSA_SUCCESS ||
       psa_generate_random(beacon.id.data(),beacon.id.size())!=PSA_SUCCESS){
        i.finish(PilotState::Error,"Secure random generator unavailable.");return false;
    }
    const auto targets=pilotBroadcastTargets(ip,mask,broadcast,nativeWifiBroadcastFallback);
    const bool advertised=!targets.empty()&&i.advertiser.start(beacon,targets);
    i.message=advertised?"Waiting for a sender. You can also connect directly.":
        "Waiting for direct IP (broadcast unavailable).\n"+
        (targets.empty()?std::string("No valid broadcast address."):i.advertiser.lastError());
    i.state=PilotState::ReceiveWaiting;return true;
}
bool ConnectionPilot::startBrowse(std::uint32_t ip,std::uint32_t mask,std::uint64_t now){
    cancel();auto& i=*impl_;
    if(!validNetwork(ip,mask)){
        i.finish(PilotState::Error,"Connect to a local Wi-Fi network first.");return false;
    }
    i.ip=ip;i.mask=mask;i.side=PairSide::Sender;i.phaseStart=now;
    i.message=i.browser.start(ReceivePurpose::Diagnostic)?
        "Searching for receivers. Enter IP if none appear.":"Discovery unavailable. Enter the receiver IP.";
    i.state=PilotState::Browsing;return true;
}
std::vector<Candidate> ConnectionPilot::candidates(std::uint64_t now){
    auto& i=*impl_;auto list=i.browser.available(now);
    list.erase(std::remove_if(list.begin(),list.end(),[&](const Candidate& c){
        const auto e=endpointFor(c);return !e||!sameNetwork(i.ip,i.mask,*e);
    }),list.end());return list;
}
bool ConnectionPilot::connect(std::string_view direct,std::uint64_t now){
    const auto e=parseEndpoint(direct);
    if(!e){
        if(impl_->state==PilotState::Browsing)impl_->message="Enter a valid IPv4 address, optionally with :port.";
        return false;
    }
    return connect(*e,now);
}
bool ConnectionPilot::connect(Ipv4Endpoint e,std::uint64_t now){
    auto& i=*impl_;
    if(i.state!=PilotState::Browsing)return false;
    if(!sameNetwork(i.ip,i.mask,e)){
        i.message="Enter a receiver IP on this local Wi-Fi subnet.";return false;
    }
    i.browser.stop();
    const auto status=i.stream.connectTo(e,now,i.ip);
    if(status==ConnectStatus::Connected)return i.beginPairing(now)!=PilotState::Error;
    if(status!=ConnectStatus::Connecting){
        i.finish(PilotState::Error,"Could not connect to receiver.\n"+i.stream.connectError());return false;
    }
    i.message="Connecting to "+formatEndpoint(e)+" ...";i.state=PilotState::Connecting;return true;
}
bool ConnectionPilot::approve(std::uint64_t now){
    auto& i=*impl_;
    if(i.state!=PilotState::Confirm||!i.secure)return false;
    const auto code=i.secure->code();
    if(!code || !i.secure->approve(*code,now)){
        i.finish(PilotState::Error,"Secure confirmation expired or failed.");return false;
    }
    i.state=PilotState::WaitingPeer;i.message="Waiting for confirmation on the other device...";
    return true;
}
PilotState ConnectionPilot::tick(std::uint64_t now){
    auto& i=*impl_;
    if(i.state==PilotState::Browsing||i.state==PilotState::ReceiveWaiting){
        if(expired(now,i.phaseStart,kFindMs))return i.finish(PilotState::Error,"Wi-Fi discovery timed out. Choose Retry.");
        if(i.state==PilotState::Browsing){
            if(i.browser.active()&&!i.browser.tick(now))
                i.message="Discovery unavailable. Enter the receiver IP.";
        }else{
            if(i.advertiser.active()){
                if(i.advertiser.tick(now))
                    i.message="Waiting for a sender. You can also connect directly.";
                else
                    i.message="Waiting for direct IP (broadcast unavailable).\n"+i.advertiser.lastError();
            }
            const auto accepted=i.listener.accept(i.stream);
            if(accepted==AcceptStatus::Error)return i.finish(PilotState::Error,"Wi-Fi listener failed. Retry.");
            if(accepted==AcceptStatus::Accepted){
                const auto remote=i.stream.peer();
                if(!remote||!sameNetwork(i.ip,i.mask,*remote))
                    return i.finish(PilotState::Error,"Receiver refused an endpoint outside this Wi-Fi subnet.");
                return i.beginPairing(now);
            }
        }
    }else if(i.state==PilotState::Connecting){
        const auto status=i.stream.pollConnect(now);
        if(status==ConnectStatus::Connected)return i.beginPairing(now);
        if(status!=ConnectStatus::Connecting)
            return i.finish(PilotState::Error,"Connection failed.\n"+i.stream.connectError());
    }else if(i.secure){
        const auto secure=i.secure->tick(now);
        if(secure==PairStatus::Error||secure==PairStatus::Closed||secure==PairStatus::TimedOut)
            return i.finish(PilotState::Error,"Secure pairing or connection failed. Retry.");
        if(secure==PairStatus::AwaitingUser){
            i.state=PilotState::Confirm;i.message="Compare ALL code groups on both devices. Approve only if identical.";
        }else if(secure==PairStatus::AwaitingPeer){
            i.state=PilotState::WaitingPeer;i.message="Waiting for confirmation on the other device...";
        }else if(secure==PairStatus::Paired){
            if(i.state!=PilotState::Testing){
                i.state=PilotState::Testing;i.phaseStart=now;i.message="Securely paired. Exchanging test message...";
            }
            return i.diagnostic(now);
        }
    }
    return i.state;
}
}
