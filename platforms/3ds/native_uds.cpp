#include "native_uds.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pwx::platform {
namespace {
using namespace transport;
constexpr u32 commId=0x4f574b31; // OpenWalker local communications v1
constexpr u8 channel=1;
constexpr std::array<std::uint8_t,4> magic{{'O','W','U','1'}};
using Beacon=std::array<std::uint8_t,21>;
Beacon encode(ReceivePurpose purpose,const DatagramSessionId& id){
    Beacon b{};std::copy(magic.begin(),magic.end(),b.begin());b[4]=static_cast<std::uint8_t>(purpose);
    std::copy(id.begin(),id.end(),b.begin()+5);return b;
}
bool decode(const Beacon& b,std::size_t n,ReceivePurpose purpose,DatagramSessionId& out){
    if(n!=b.size()||!std::equal(magic.begin(),magic.end(),b.begin())||b[4]!=static_cast<std::uint8_t>(purpose))return false;
    std::copy(b.begin()+5,b.end(),out.begin());
    return std::any_of(out.begin(),out.end(),[](auto v){return v!=0;});
}
std::string label(const DatagramSessionId& id){
    char s[32]{};std::snprintf(s,sizeof(s),"OpenWalker 3DS %02X%02X",unsigned(id[0]),unsigned(id[1]));return s;
}
bool randomId(DatagramSessionId& id){
    if(R_FAILED(psInit()))return false;
    const auto rc=PS_GenerateRandomBytes(id.data(),id.size());psExit();
    return R_SUCCEEDED(rc)&&std::any_of(id.begin(),id.end(),[](auto v){return v!=0;});
}
bool connectedTo(u16 peer){
    udsConnectionStatus status{};
    if(R_FAILED(udsGetConnectionStatus(&status))||peer<1||peer>UDS_MAXNODES||
        status.cur_NetworkNodeID<1||status.cur_NetworkNodeID>UDS_MAXNODES||status.total_nodes!=2)return false;
    return status.cur_NetworkNodeID!=peer&&(status.node_bitmask&(1u<<(peer-1)))!=0;
}
class Radio final:public DatagramRadio{
    const udsBindContext& bind_;u16 peer_;bool closed_=false;
public:
    Radio(const udsBindContext& bind,u16 peer):bind_(bind),peer_(peer){}
    IoResult send(const std::uint8_t* bytes,std::size_t n) override{
        if(closed_)return {IoStatus::Closed,0};
        if(!bytes||!n||n>kReliablePacketMax)return {IoStatus::Error,0};
        // libctru rounds IPC static buffers up to a word boundary.
        alignas(4) std::array<std::uint8_t,(kReliablePacketMax+3)&~std::size_t(3)> packet{};
        std::copy_n(bytes,n,packet.begin());
        const auto rc=udsSendTo(peer_,channel,UDS_SENDFLAG_Default,packet.data(),n);
        if(UDS_CHECK_SENDTO_FATALERROR(rc))return {IoStatus::Error,0};
        if(R_FAILED(rc))return {IoStatus::WouldBlock,0};
        return {IoStatus::Progress,n};
    }
    IoResult receive(std::uint8_t* bytes,std::size_t n) override{
        if(closed_)return {IoStatus::Closed,0};
        if(!bytes||!n)return {IoStatus::Error,0};
        alignas(4) std::array<std::uint8_t,(UDS_DATAFRAME_MAXSIZE+3)&~std::size_t(3)> packet{};
        for(unsigned i=0;i<8;++i){
            size_t count=0;u16 source=0;
            const auto rc=udsPullPacket(&bind_,packet.data(),UDS_DATAFRAME_MAXSIZE,&count,&source);
            if(R_FAILED(rc))return {IoStatus::Error,0};
            if(!count)return {connectedTo(peer_)?IoStatus::WouldBlock:IoStatus::Closed,0};
            if(source!=peer_)continue;
            if(count>n)return {IoStatus::Error,0};
            std::copy_n(packet.data(),count,bytes);return {IoStatus::Progress,count};
        }
        return {IoStatus::WouldBlock,0};
    }
    // The screen owns the network and leaves it only after destroying the
    // paired link. Do not discard queued final ACKs by tearing down here.
    void close() noexcept override{closed_=true;}
};
}
bool NativeUds::fail(const char* msg,Result rc){
    error_=msg;if(R_FAILED(rc)){char detail[16]{};std::snprintf(detail,sizeof(detail)," (%08lX)",static_cast<unsigned long>(static_cast<u32>(rc)));error_+=detail;}
    close();return false;
}
bool NativeUds::open(ReceivePurpose p,bool receiver,std::string_view alias){
    close();error_.clear();purpose_=p;host_=receiver;
    auto rc=udsInit(0x10000,"OpenWalker");
    if(R_FAILED(rc))return fail("Local wireless unavailable. Turn wireless on or use Wi-Fi.",rc);
    init_=true;
    if(!host_)return true;
    if(!randomId(id_))return fail("Could not create a secure discovery ID.");
    udsNetworkStruct network{};
    udsGenerateDefaultNetworkStruct(&network,commId,static_cast<u8>(p),2);
    // The radio passphrase is advertised publicly as the session token.
    // It separates networks, not users; TLS performs real authentication.
    rc=udsCreateNetwork(&network,id_.data(),id_.size(),&bind_,channel,UDS_DEFAULT_RECVBUFSIZE);
    if(R_FAILED(rc))return fail("Could not host local wireless.",rc);
    network_=true;
    const auto b=encode(p,id_);
    std::vector<std::uint8_t> advertised(b.begin(),b.end());
    if(p==ReceivePurpose::TrainerExchange){
        for(unsigned char c:alias)if(c>=32&&c<=126&&name_.size()<22)name_+=char(c);
        advertised.insert(advertised.end(),name_.begin(),name_.end());
    }
    rc=udsSetApplicationData(advertised.data(),advertised.size());
    if(R_FAILED(rc))return fail("Could not advertise local wireless.",rc);
    rc=udsUpdateNetworkAttribute(UDSNETATTR_DisableConnectSpectators,true);
    if(R_FAILED(rc))return fail("Could not limit local wireless to two devices.",rc);
    return true;
}
std::string NativeUds::alias()const{return name_.empty()?label(id_):name_+" "+label(id_).substr(15);}
bool NativeUds::scan(std::vector<LocalWirelessPeer>& peers){
    peers.clear();
    if(!init_||host_||network_)return false;
    auto buffer=std::make_unique<std::array<u32,0x4000/4>>();
    udsNetworkScanInfo* found=nullptr;size_t count=0;
    const auto rc=udsScanBeacons(buffer->data(),sizeof(*buffer),&found,&count,commId,static_cast<u8>(purpose_),nullptr,false);
    if(R_FAILED(rc)){std::free(found);return fail("Could not search for local wireless receivers.",rc);}
    for(size_t i=0;i<count&&peers.size()<16;++i){
        const auto& network=found[i].network;
        if(network.max_nodes!=2||network.total_nodes!=1||network.appdata_size<Beacon{}.size()||
            network.appdata_size>Beacon{}.size()+(purpose_==ReceivePurpose::TrainerExchange?22:0))continue;
        Beacon b{};size_t actual=0;DatagramSessionId id{};
        if(R_FAILED(udsGetNetworkStructApplicationData(&network,b.data(),b.size(),&actual))||!decode(b,actual,purpose_,id))continue;
        if(std::any_of(peers.begin(),peers.end(),[&](const auto& p){return p.id==id;}))continue;
        std::string name;
        for(std::size_t n=b.size();n<network.appdata_size;++n){
            const auto c=network.appdata[n];if(c<32||c>126){name.clear();break;}name+=char(c);
        }
        peers.push_back({network,id,name.empty()?label(id):name+" "+label(id).substr(15)});
    }
    std::free(found);return true;
}
std::unique_ptr<ByteStream> NativeUds::join(const LocalWirelessPeer& peer){
    if(!init_||host_||network_||issued_)return {};
    auto rc=udsConnectNetwork(&peer.network,peer.id.data(),peer.id.size(),&bind_,UDS_HOST_NETWORKNODEID,
        UDSCONTYPE_Client,channel,UDS_DEFAULT_RECVBUFSIZE);
    if(R_FAILED(rc)){fail("Could not join local wireless receiver.",rc);return {};}
    network_=true;
    id_=peer.id;
    // udsConnectNetwork can return before its node status becomes settled.
    // The caller can wait for accept() in the normal foreground loop.
    return accept();
}
std::unique_ptr<ByteStream> NativeUds::accept(){
    if(!init_||!network_||issued_)return {};
    udsConnectionStatus s{};const auto rc=udsGetConnectionStatus(&s);
    if(R_FAILED(rc)){fail("Local wireless status unavailable.",rc);return {};}
    if(s.total_nodes<2||s.cur_NetworkNodeID==0)return {};
    if(s.total_nodes!=2||s.cur_NetworkNodeID>UDS_MAXNODES){
        fail("Unexpected local wireless membership.");return {};
    }
    u16 peer=0;
    for(u16 n=1;n<=UDS_MAXNODES;++n)
        if(n!=s.cur_NetworkNodeID&&(s.node_bitmask&(1u<<(n-1)))){
            if(peer){fail("Unexpected additional local wireless device.");return {};}peer=n;
        }
    if(!peer||(!host_&&peer!=UDS_HOST_NETWORKNODEID))return {};
    if(!host_){
        std::array<std::uint8_t,0xc8> appData{};size_t actual=0;DatagramSessionId claimed{};
        const auto dataResult=udsGetApplicationData(appData.data(),appData.size(),&actual);
        Beacon b{};std::copy_n(appData.begin(),b.size(),b.begin());
        if(R_FAILED(dataResult)||(actual<b.size()||actual>b.size()+(purpose_==ReceivePurpose::TrainerExchange?22:0))||!decode(b,b.size(),purpose_,claimed)||claimed!=id_){
            fail("Receiver changed; choose it again.",dataResult);return {};
        }
    }
    if(host_){
        const auto blocked=udsSetNewConnectionsBlocked(true,true,false);
        if(R_FAILED(blocked)){fail("Could not lock the current local wireless peer.",blocked);return {};}
    }
    issued_=true;
    return std::make_unique<ReliableDatagramStream>(std::make_unique<Radio>(bind_,peer),id_);
}
void NativeUds::close() noexcept{
    if(network_){
        if(host_)udsDestroyNetwork();else udsDisconnectNetwork();
        udsUnbind(&bind_);
    }
    network_=false;issued_=false;bind_={};id_={};name_.clear();
    if(init_)udsExit();
    init_=false;
}
}
