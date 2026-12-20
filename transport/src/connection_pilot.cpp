#include "pwx/transport/connection_pilot.hpp"
#include <psa/crypto.h>
#include <algorithm>
#include <array>

namespace pwx::transport {
namespace {
constexpr std::uint16_t kQueryPort=45874;
constexpr std::uint16_t kTrainerPort=45875;
constexpr std::array<std::uint8_t,4> trainerKnock{{'O','W','T','Q'}};
constexpr std::array<std::uint8_t,4> trainerAnswer{{'O','W','T','R'}};
constexpr std::array<std::uint8_t,4> trainerSelect{{'O','W','T','S'}};
constexpr std::size_t trainerSelectionSize=4+2*ReceiveId{}.size();
constexpr std::size_t kQueryHeader=21;
constexpr std::array<std::uint8_t,4> queryMagic{{'O','W','Q','2'}};
constexpr std::array<std::uint8_t,4> queryReply{{'O','W','R','2'}};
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
    explicit Impl(ReceivePurpose p):purpose(p){}
    const ReceivePurpose purpose;
    LanTcp stream;
    std::unique_ptr<ByteStream> externalStream;
    LanTcpListener listener;
    ReceiveAdvertiser advertiser;
    SendBrowser browser;
    LanUdp discoveryQuery;
    bool queryActive=false;
    std::optional<std::uint64_t> lastQuery;
    std::array<std::uint8_t,kMaxDiscoveryDatagram> query{};
    BeaconBytes queryBeacon;
    LanUdp trainerInbox,trainerBroadcast;
    bool roster=false,trainerMutual=false;
    std::vector<std::uint32_t> trainerTargets;
    ReceiverList trainers{ReceivePurpose::TrainerExchange};
    ReceiveId trainerId{};
    std::optional<Candidate> chosenTrainer;
    std::optional<std::uint64_t> lastRosterQuery,lastSelection;
    void closeRoster(){
        trainerInbox.close();trainerBroadcast.close();
        roster=false;trainerMutual=false;trainerTargets.clear();trainers.clear();chosenTrainer.reset();lastRosterQuery.reset();lastSelection.reset();
    }
    void tickRoster(std::uint64_t now){
        // Announce by querying with our short-lived alias. A 3DS that cannot
        // send broadcasts still learns who asked and replies by unicast.
        std::array<std::uint8_t,kMaxDiscoveryDatagram> data{};
        auto beacon=[&](const auto& tag){
            std::copy(tag.begin(),tag.end(),data.begin());
            std::copy(queryBeacon.begin(),queryBeacon.end(),data.begin()+4);
            return 4+queryBeacon.size();
        };
        if(!lastRosterQuery||expired(now,*lastRosterQuery,750)){
            lastRosterQuery=now;const auto n=beacon(trainerKnock);
            for(const auto target:trainerTargets)trainerBroadcast.send(data.data(),n,target,kTrainerPort);
        }
        auto select=[&]{
            std::copy(trainerSelect.begin(),trainerSelect.end(),data.begin());
            std::copy(trainerId.begin(),trainerId.end(),data.begin()+4);
            const auto& dest=chosenTrainer->beacon.id;
            std::copy(dest.begin(),dest.end(),data.begin()+4+trainerId.size());
            trainerInbox.send(data.data(),trainerSelectionSize,chosenTrainer->ipv4,kTrainerPort);
            lastSelection=now;
        };
        if(chosenTrainer&&(!lastSelection||expired(now,*lastSelection,350)))select();
        bool mutual=false;
        auto process=[&](LanUdp& socket,bool inbox){
            for(unsigned n=0;n<16;++n){
                Datagram d;const auto result=socket.poll(d,kMaxDiscoveryDatagram);
                if(result==PollStatus::Empty||result==PollStatus::Error)break;
                if(result!=PollStatus::Received||d.count<4||d.sourceIpv4==ip||
                   !sameNetwork(ip,mask,{d.sourceIpv4,d.sourcePort}))continue;
                if(inbox&&chosenTrainer&&d.sourcePort==kTrainerPort&&d.sourceIpv4==chosenTrainer->ipv4&&
                   d.count==trainerSelectionSize&&std::equal(trainerSelect.begin(),trainerSelect.end(),d.bytes.begin())&&
                   std::equal(chosenTrainer->beacon.id.begin(),chosenTrainer->beacon.id.end(),d.bytes.begin()+4)&&
                   std::equal(trainerId.begin(),trainerId.end(),d.bytes.begin()+4+trainerId.size())){
                    mutual=true;continue;
                }
                const bool knock=inbox&&std::equal(trainerKnock.begin(),trainerKnock.end(),d.bytes.begin());
                const bool answer=!inbox&&d.sourcePort==kTrainerPort&&
                    std::equal(trainerAnswer.begin(),trainerAnswer.end(),d.bytes.begin());
                if(!knock&&!answer)continue;
                if(!trainers.observe(d.bytes.data()+4,d.count-4,d.sourceIpv4,now))continue;
                if(knock){
                    const auto len=beacon(trainerAnswer);
                    trainerInbox.send(data.data(),len,d.sourceIpv4,d.sourcePort);
                }
            }
        };
        process(trainerInbox,true);process(trainerBroadcast,false);
        trainerMutual=trainerMutual||mutual;
        if(!chosenTrainer)return;
        // The listener continues sending its selection until TCP arrives,
        // which covers lost/early UDP packets. Exactly one side dials.
        if(trainerId<chosenTrainer->beacon.id){
            if(!trainerMutual)return;
            select();side=PairSide::Sender;
            const auto remote=endpointFor(*chosenTrainer);
            const auto status=remote?stream.connectTo(*remote,now,ip):ConnectStatus::Error;
            if(status==ConnectStatus::Connected)beginPairing(now);
            else if(status==ConnectStatus::Connecting){state=PilotState::Connecting;message="Connecting...";}
            else finish(PilotState::Error,"Could not connect to selected trainer.");
        }else{
            side=PairSide::Receiver;
            const auto status=listener.accept(stream);
            if(status==AcceptStatus::Error){finish(PilotState::Error,"Trainer connection failed.");return;}
            if(status==AcceptStatus::Accepted){
                const auto remote=stream.peer();
                if(remote&&remote->ipv4==chosenTrainer->ipv4)beginPairing(now);
                else stream.close();
            }
        }
    }
    void stopQuery() noexcept {
        discoveryQuery.close();queryActive=false;lastQuery.reset();queryBeacon.clear();
    }
    bool receiveQueries(const Beacon& beacon){
        auto encoded=encodeBeacon(beacon);
        if(!encoded || !discoveryQuery.openListener(kQueryPort))return false;
        queryBeacon=std::move(*encoded);return queryActive=true;
    }
    void reportReceive(bool advertised){
        if(advertised)message="Waiting for a sender. You can also connect directly.";
        else if(queryActive)message="Waiting for sender discovery requests. Direct IP also works.";
        else {
            const auto detail=advertiser.lastError();
            message="Waiting for direct IP (automatic discovery unavailable).";
            if(!detail.empty())message+="\n"+detail;
        }
    }
    void startQuery(){
        // Disposable browse-screen nonce, bounded by kFindMs. It is never
        // accepted on the normal beacon socket or used for authentication.
        query.fill(0);
        std::copy(queryMagic.begin(),queryMagic.end(),query.begin());
        query[4]=static_cast<std::uint8_t>(purpose);
        if(psa_crypto_init()==PSA_SUCCESS &&
           psa_generate_random(query.data()+5,kQueryHeader-5)==PSA_SUCCESS)
            queryActive=discoveryQuery.openBroadcaster();
    }
    void tickQuery(std::uint64_t now){
        if(!queryActive)return;
        const bool sending=side==PairSide::Sender;
        if(sending && (!lastQuery || expired(now,*lastQuery,kBeaconIntervalMs))){
            lastQuery=now;
            if((ip>>24)==127)discoveryQuery.send(query.data(),query.size(),ip,kQueryPort);
            else if(~mask>1){
                discoveryQuery.send(query.data(),query.size(),ip|~mask,kQueryPort);
                discoveryQuery.send(query.data(),query.size(),0xffffffffu,kQueryPort);
            }
        }
        for(unsigned n=0;n<16;++n){
            Datagram d;
            const auto status=discoveryQuery.poll(d,kMaxDiscoveryDatagram);
            if(status==PollStatus::Empty)break;
            if(status==PollStatus::Error){stopQuery();break;}
            if(status!=PollStatus::Received || d.count<kQueryHeader ||
               d.bytes[4]!=static_cast<std::uint8_t>(purpose) ||
               !sameNetwork(ip,mask,{d.sourceIpv4,d.sourcePort}))continue;
            if(sending){
                if(lastQuery && d.sourcePort==kQueryPort &&
                   std::equal(queryReply.begin(),queryReply.end(),d.bytes.begin()) &&
                   std::equal(query.begin()+5,query.begin()+kQueryHeader,d.bytes.begin()+5))
                    browser.observe(d.bytes.data()+kQueryHeader,d.count-kQueryHeader,d.sourceIpv4,now);
            }else{
                if(d.count!=query.size() || !std::equal(queryMagic.begin(),queryMagic.end(),d.bytes.begin()) ||
                   std::any_of(d.bytes.begin()+kQueryHeader,d.bytes.end(),[](auto v){return v!=0;}) ||
                   (lastQuery && !expired(now,*lastQuery,50)))continue;
                lastQuery=now;
                std::copy(queryReply.begin(),queryReply.end(),d.bytes.begin());
                std::copy(queryBeacon.begin(),queryBeacon.end(),d.bytes.begin()+kQueryHeader);
                discoveryQuery.send(d.bytes.data(),kQueryHeader+queryBeacon.size(),d.sourceIpv4,d.sourcePort);
            }
        }
    }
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
        secure.reset();
        if(externalStream){externalStream->close();externalStream.reset();}
        stream.close();listener.close();advertiser.stop();browser.stop();stopQuery();
        closeRoster();endpoint.reset();testPhase=0;received=0;
    }
    PilotState finish(PilotState result,std::string msg){
        close();message=std::move(msg);return state=result;
    }
    PilotState beginPairing(std::uint64_t now){
        advertiser.stop();browser.stop();stopQuery();listener.close();closeRoster();
        secure=std::make_unique<SecureLink>(externalStream?*externalStream:static_cast<ByteStream&>(stream),side,purpose);
        if(!secure->start(now))return finish(PilotState::Error,
            "Secure handshake could not start. Reconnect and retry.");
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
ConnectionPilot::ConnectionPilot(ReceivePurpose purpose):impl_(std::make_unique<Impl>(purpose)){}
SecureLink* ConnectionPilot::pairedLink() const noexcept{
    return impl_->state==PilotState::Paired?impl_->secure.get():nullptr;
}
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
    Beacon beacon;beacon.purpose=i.purpose;beacon.port=i.endpoint->port;
    beacon.deviceName=std::string(alias);
    // A fresh opaque receive ID; use the actual platform CSPRNG.
    if(psa_crypto_init()!=PSA_SUCCESS ||
       psa_generate_random(beacon.id.data(),beacon.id.size())!=PSA_SUCCESS){
        i.finish(PilotState::Error,"Secure random generator unavailable.");return false;
    }
    const auto targets=pilotBroadcastTargets(ip,mask,broadcast,nativeWifiBroadcastFallback);
    i.receiveQueries(beacon);
    const bool advertised=!targets.empty()&&i.advertiser.start(beacon,targets);
    i.reportReceive(advertised);
    i.state=PilotState::ReceiveWaiting;return true;
}
bool ConnectionPilot::startBrowse(std::uint32_t ip,std::uint32_t mask,std::uint64_t now){
    cancel();auto& i=*impl_;
    if(!validNetwork(ip,mask)){
        i.finish(PilotState::Error,"Connect to a local Wi-Fi network first.");return false;
    }
    i.ip=ip;i.mask=mask;i.side=PairSide::Sender;i.phaseStart=now;
    i.message=i.browser.start(i.purpose)?
        "Searching for receivers. Enter IP if none appear.":"Discovery unavailable. Enter the receiver IP.";
    if(i.browser.active())i.startQuery();
    i.state=PilotState::Browsing;return true;
}
bool ConnectionPilot::startTrainerRoster(std::uint32_t ip,std::uint32_t mask,std::uint32_t broadcast,
    std::string_view alias,std::uint64_t now,bool nativeFallback){
    if(impl_->purpose!=ReceivePurpose::TrainerExchange)return false;
    cancel();auto& i=*impl_;
    if(!validNetwork(ip,mask)){i.finish(PilotState::Error,"Connect to Wi-Fi first.");return false;}
    i.ip=ip;i.mask=mask;i.phaseStart=now;
    if(!i.listener.open(ip,0)){i.finish(PilotState::Error,"Cannot open trainer listener.");return false;}
    i.endpoint=i.listener.localEndpoint();
    if(!i.endpoint){i.finish(PilotState::Error,"Cannot open trainer listener.");return false;}
    Beacon beacon;beacon.purpose=i.purpose;beacon.port=i.endpoint->port;beacon.deviceName=std::string(alias.substr(0,kMaxDeviceName));
    for(auto& ch:beacon.deviceName)
        if(static_cast<unsigned char>(ch)<32||static_cast<unsigned char>(ch)>126)ch='?';
    if(beacon.deviceName.find_first_not_of(' ')==std::string::npos)beacon.deviceName="Trainer";
    if(psa_crypto_init()!=PSA_SUCCESS||psa_generate_random(beacon.id.data(),beacon.id.size())!=PSA_SUCCESS){
        i.finish(PilotState::Error,"Could not open trainer discovery.");return false;
    }
    auto encoded=encodeBeacon(beacon);
    const bool loopback=(ip>>24)==127;
    if(!encoded||!i.trainerInbox.openListener(kTrainerPort,loopback?ip:0)){
        i.finish(PilotState::Error,"Could not open trainer discovery.");return false;
    }
    if(loopback){
        // Deterministic socket integration tests on two loopback addresses.
        if((broadcast>>24)==127&&broadcast!=ip&&i.trainerBroadcast.openListener(0,ip))
            i.trainerTargets={broadcast};
    }else if(i.trainerBroadcast.openBroadcaster()){
        i.trainerTargets=pilotBroadcastTargets(ip,mask,broadcast,nativeFallback);
        if(i.trainerTargets.empty()&&~mask>1)i.trainerTargets={ip|~mask};
    } // transmitter optional on native 3DS
    i.queryBeacon=std::move(*encoded);i.trainerId=beacon.id;
    i.roster=true;i.state=PilotState::Browsing;i.message="Looking for trainers...";
    return true;
}
bool ConnectionPilot::selectTrainer(const ReceiveId& id,std::uint32_t ipv4,std::uint64_t now){
    auto& i=*impl_;
    if(!i.roster||i.chosenTrainer||i.state!=PilotState::Browsing||id==i.trainerId)return false;
    for(auto& candidate:candidates(now)){
        if(candidate.ipv4==ipv4&&candidate.beacon.id==id){
            i.chosenTrainer=std::move(candidate);
            i.phaseStart=now;i.message="Waiting for the trainer to pick you.";
            return true;
        }
    }
    return false;
}
bool ConnectionPilot::waitingForTrainer() const noexcept {return impl_->roster&&impl_->chosenTrainer.has_value();}
PairSide ConnectionPilot::side() const noexcept {return impl_->side;}
bool ConnectionPilot::startConnected(std::unique_ptr<ByteStream> stream,PairSide side,std::uint64_t now){
    cancel();auto& i=*impl_;
    if(!stream||stream->status()!=ConnectStatus::Connected){
        if(stream)stream->close();
        i.finish(PilotState::Error,"Transport is not connected.");return false;
    }
    i.externalStream=std::move(stream);i.side=side;i.phaseStart=now;
    return i.beginPairing(now)!=PilotState::Error;
}
std::vector<Candidate> ConnectionPilot::candidates(std::uint64_t now){
    auto& i=*impl_;auto list=i.roster?i.trainers.available(now):i.browser.available(now);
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
    if(i.state!=PilotState::Browsing||i.roster)return false;
    if(!sameNetwork(i.ip,i.mask,e)){
        i.message="Enter a receiver IP on this local Wi-Fi subnet.";return false;
    }
    i.browser.stop();i.stopQuery();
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
    if(i.externalStream)i.externalStream->poll(now);
    if(i.roster&&i.state==PilotState::Browsing){
        if(expired(now,i.phaseStart,kFindMs))return i.finish(PilotState::Error,"Trainer discovery timed out.");
        i.tickRoster(now);return i.state;
    }
    if(i.state==PilotState::Browsing||i.state==PilotState::ReceiveWaiting){
        if(expired(now,i.phaseStart,kFindMs))return i.finish(PilotState::Error,"Wi-Fi discovery timed out. Choose Retry.");
        i.tickQuery(now);
        if(i.state==PilotState::Browsing){
            if(i.browser.active()&&!i.browser.tick(now))
                i.message="Discovery unavailable. Enter the receiver IP.";
        }else{
            i.reportReceive(i.advertiser.active()&&i.advertiser.tick(now));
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
        if(secure==PairStatus::Error||secure==PairStatus::Closed||secure==PairStatus::TimedOut){
            if(i.state==PilotState::Paired){
                i.message="Secure connection lost. Reconnect to resume.";return i.state=PilotState::Error;
            }
            if(i.state!=PilotState::Error)return i.finish(PilotState::Error,"Secure pairing failed. Check both devices use the same OpenWalker version, then retry.");
            return i.state;
        }
        if(secure==PairStatus::AwaitingUser){
            i.state=PilotState::Confirm;i.message="Compare the six-digit code on both devices. Approve only if identical.";
        }else if(secure==PairStatus::AwaitingPeer){
            i.state=PilotState::WaitingPeer;i.message="Waiting for confirmation on the other device...";
        }else if(secure==PairStatus::Paired){
            if(i.purpose!=ReceivePurpose::Diagnostic){
                i.message="Securely paired.";return i.state=PilotState::Paired;
            }
            if(i.state!=PilotState::Testing){
                i.state=PilotState::Testing;i.phaseStart=now;i.message="Securely paired. Exchanging test message...";
            }
            return i.diagnostic(now);
        }
    }
    return i.state;
}
}
