#include "pwx/transport/secure_link.hpp"
#include "pairing_sas.hpp"
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <psa/crypto.h>
#include <algorithm>
#include <mbedtls/build_info.h>
static_assert(MBEDTLS_VERSION_NUMBER==0x04010200,"Verify and review TLS dependency upgrades first");
#include <vector>
#include <cstdio>

namespace pwx::transport {
namespace detail {
// Binding a commitment to the exact TLS channel, role and purpose prevents
// forwarding a commitment across two different TLS sessions. Both sides must
// finish exchanging commitments before either sends its random nonce.
PairSide opposite(PairSide side){return side==PairSide::Sender?PairSide::Receiver:PairSide::Sender;}
SasFrame sasFrame(SasKind kind,ReceivePurpose purpose,PairSide side,const PairingCode& value){
    SasFrame frame{{'O','W','S','2',static_cast<std::uint8_t>(kind),
                    static_cast<std::uint8_t>(purpose),static_cast<std::uint8_t>(side==PairSide::Sender?1:2)}};
    std::copy(value.begin(),value.end(),frame.begin()+7);
    return frame;
}
bool sasValue(const SasFrame& frame,SasKind kind,ReceivePurpose purpose,PairSide side,PairingCode& out){
    const auto expected=sasFrame(kind,purpose,side,{});
    if(!std::equal(expected.begin(),expected.begin()+7,frame.begin()))return false;
    std::copy(frame.begin()+7,frame.end(),out.begin());return true;
}
static bool sha256(const std::uint8_t* input,std::size_t size,PairingCode& out){
    std::size_t written=0;
    return psa_hash_compute(PSA_ALG_SHA_256,input,size,out.data(),out.size(),&written)==PSA_SUCCESS
        && written==out.size();
}
bool commitment(const PairingCode& binding,ReceivePurpose purpose,PairSide side,const PairingCode& nonce,PairingCode& out){
    const auto frame=sasFrame(SasKind::Commitment,purpose,side,nonce);
    std::array<std::uint8_t,71> transcript{};
    std::copy(frame.begin(),frame.end(),transcript.begin());
    std::copy(binding.begin(),binding.end(),transcript.begin()+frame.size());
    return sha256(transcript.data(),transcript.size(),out);
}
bool verifyReveal(const SasFrame& frame,const PairingCode& binding,ReceivePurpose purpose,PairSide side,
                  const PairingCode& peerCommit,PairingCode& peerNonce){
    PairingCode expected{};
    return sasValue(frame,SasKind::Reveal,purpose,side,peerNonce)&&
        commitment(binding,purpose,side,peerNonce,expected)&&expected==peerCommit;
}
bool comparison(const PairingCode& binding,ReceivePurpose purpose,const PairingCode& sender,
                const PairingCode& receiver,PairingCode& out){
    std::array<std::uint8_t,102> transcript{{'O','W','S','2','C',static_cast<std::uint8_t>(purpose)}};
    std::copy(binding.begin(),binding.end(),transcript.begin()+6);
    std::copy(sender.begin(),sender.end(),transcript.begin()+38);
    std::copy(receiver.begin(),receiver.end(),transcript.begin()+70);
    return sha256(transcript.data(),transcript.size(),out);
}
}
using namespace detail;
namespace {
constexpr std::uint64_t kHandshakeMs=30000,kConfirmMs=120000;
constexpr char exporterLabel[]="EXPORTER-Channel-Binding"; // RFC 9266
constexpr std::array<int,2> suites{{MBEDTLS_TLS1_3_AES_128_GCM_SHA256,0}};
constexpr std::array<std::uint8_t,4> magic{{'O','W','P','2'}};
using Approval=std::array<std::uint8_t,6>;
Approval approval(ReceivePurpose purpose,PairSide side){
    return {{magic[0],magic[1],magic[2],magic[3],static_cast<std::uint8_t>(purpose),
             static_cast<std::uint8_t>(side==PairSide::Sender?1:2)}};
}
enum class SasStage { Tls, Commit, Reveal };
bool retry(int rc){return rc==MBEDTLS_ERR_SSL_WANT_READ||rc==MBEDTLS_ERR_SSL_WANT_WRITE;}
bool validPurpose(ReceivePurpose purpose){
    return purpose==ReceivePurpose::Walk||purpose==ReceivePurpose::Return||purpose==ReceivePurpose::TrainerExchange||purpose==ReceivePurpose::Diagnostic;
}
int sendBio(void* opaque,const unsigned char* bytes,size_t count){
    auto& s=*static_cast<ByteStream*>(opaque);
    auto r=s.write(bytes,count);
    if(r.status==IoStatus::Progress&&r.count>0&&r.count<=count)return static_cast<int>(r.count);
    if(r.status==IoStatus::WouldBlock)return MBEDTLS_ERR_SSL_WANT_WRITE;
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
int recvBio(void* opaque,unsigned char* bytes,size_t count){
    auto& s=*static_cast<ByteStream*>(opaque);
    auto r=s.read(bytes,count);
    if(r.status==IoStatus::Progress&&r.count>0&&r.count<=count)return static_cast<int>(r.count);
    if(r.status==IoStatus::WouldBlock)return MBEDTLS_ERR_SSL_WANT_READ;
    if(r.status==IoStatus::Closed)return 0;
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
}
std::string formatPairingCode(const PairingCode& code){
    // A full 64-bit prefix reduced to six decimal digits has negligible
    // modulo bias. The commitment protocol, not truncation, limits guessing.
    std::uint64_t value=0;
    for(std::size_t i=0;i<8;++i)value=(value<<8)|code[i];
    const unsigned digits=static_cast<unsigned>(value%1000000);
    char formatted[8]{};
    std::snprintf(formatted,sizeof(formatted),"%03u %03u",digits/1000,digits%1000);
    return formatted;
}
struct SecureLink::Impl {
    ByteStream& stream;
    PairSide side;
    ReceivePurpose purpose;
    PairStatus status=PairStatus::Idle;
    std::uint64_t phaseStart=0;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_pk_context pk;
    mbedtls_x509_crt cert;
    mbedtls_svc_key_id_t key=MBEDTLS_SVC_KEY_ID_INIT;
    bool keyCreated=false;
    std::optional<PairingCode> pairing;
    SasStage sasStage=SasStage::Tls;
    PairingCode binding{},nonce{},peerCommit{};
    SasFrame sasOutgoing{},sasIncoming{};
    std::size_t sasSent=0,sasReceived=0;
    Approval outgoing{},incoming{};
    std::size_t sent=0,received=0;
    std::vector<std::uint8_t> payload;
    std::size_t writeOffset=0;
    Impl(ByteStream& s,PairSide a,ReceivePurpose p):stream(s),side(a),purpose(p){
        mbedtls_ssl_init(&ssl);mbedtls_ssl_config_init(&config);
        mbedtls_pk_init(&pk);mbedtls_x509_crt_init(&cert);
    }
    ~Impl(){
        stream.close();
        mbedtls_ssl_free(&ssl);mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&cert);mbedtls_pk_free(&pk);
        if(keyCreated)psa_destroy_key(key);
    }
    PairStatus finish(PairStatus state){
        stream.close();pairing.reset();payload.clear();writeOffset=0;
        binding.fill(0);nonce.fill(0);peerCommit.fill(0);sasOutgoing.fill(0);sasIncoming.fill(0);
        return status=state;
    }
    bool certificate(){
        psa_key_attributes_t attrs=PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attrs,PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
        psa_set_key_bits(&attrs,256);
        psa_set_key_usage_flags(&attrs,PSA_KEY_USAGE_SIGN_HASH);
        psa_set_key_algorithm(&attrs,PSA_ALG_ECDSA(PSA_ALG_SHA_256));
        const auto generated=psa_generate_key(&attrs,&key);
        psa_reset_key_attributes(&attrs);
        if(generated!=PSA_SUCCESS)return false;
        keyCreated=true;
        if(mbedtls_pk_wrap_psa(&pk,key)!=0)return false;
        mbedtls_x509write_cert writer;
        mbedtls_x509write_crt_init(&writer);
        mbedtls_x509write_crt_set_subject_key(&writer,&pk);
        mbedtls_x509write_crt_set_issuer_key(&writer,&pk);
        mbedtls_x509write_crt_set_md_alg(&writer,MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_version(&writer,MBEDTLS_X509_CRT_VERSION_3);
        std::array<unsigned char,16> serial{};
        std::array<unsigned char,1024> der{};
        int n=-1;
        if(psa_generate_random(serial.data(),serial.size())==PSA_SUCCESS){
            serial[0]&=0x7f;serial[0]|=0x01;
            // The self-signed certificate establishes ephemeral TLS only.
            // User verification is of the channel, never its date or CN.
            if(mbedtls_x509write_crt_set_serial_raw(&writer,serial.data(),serial.size())==0 &&
               mbedtls_x509write_crt_set_subject_name(&writer,"CN=OpenWalker Pairing")==0 &&
               mbedtls_x509write_crt_set_issuer_name(&writer,"CN=OpenWalker Pairing")==0 &&
               mbedtls_x509write_crt_set_validity(&writer,"20200101000000","20991231235959")==0 &&
               mbedtls_x509write_crt_set_basic_constraints(&writer,0,-1)==0 &&
               mbedtls_x509write_crt_set_key_usage(&writer,MBEDTLS_X509_KU_DIGITAL_SIGNATURE)==0)
                n=mbedtls_x509write_crt_der(&writer,der.data(),der.size());
        }
        mbedtls_x509write_crt_free(&writer);
        return n>0 && mbedtls_x509_crt_parse_der(&cert,der.data()+der.size()-n,static_cast<std::size_t>(n))==0;
    }
    bool configure(){
        // PSA obtains entropy from the platform; a failure prevents pairing.
        if(psa_crypto_init()!=PSA_SUCCESS)return false;
        const int role=side==PairSide::Sender?MBEDTLS_SSL_IS_CLIENT:MBEDTLS_SSL_IS_SERVER;
        if(mbedtls_ssl_config_defaults(&config,role,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT)!=0)
            return false;
        mbedtls_ssl_conf_min_tls_version(&config,MBEDTLS_SSL_VERSION_TLS1_3);
        mbedtls_ssl_conf_max_tls_version(&config,MBEDTLS_SSL_VERSION_TLS1_3);
        mbedtls_ssl_conf_ciphersuites(&config,suites.data());
        mbedtls_ssl_conf_tls13_key_exchange_modes(&config,MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_EPHEMERAL);
        // No public PKI for an offline, fresh device. This connection is
        // UNTRUSTED until the users compare the TLS channel binding.
        mbedtls_ssl_conf_authmode(&config,MBEDTLS_SSL_VERIFY_NONE);
#if defined(MBEDTLS_SSL_SESSION_TICKETS) && defined(MBEDTLS_SSL_CLI_C)
        if(side==PairSide::Sender)mbedtls_ssl_conf_session_tickets(&config,MBEDTLS_SSL_SESSION_TICKETS_DISABLED);
#endif
#if defined(MBEDTLS_SSL_SESSION_TICKETS) && defined(MBEDTLS_SSL_SRV_C)
        if(side==PairSide::Receiver)mbedtls_ssl_conf_new_session_tickets(&config,0);
#endif
        if(side==PairSide::Receiver && (!certificate() || mbedtls_ssl_conf_own_cert(&config,&cert,&pk)!=0))return false;
        if(mbedtls_ssl_setup(&ssl,&config)!=0)return false;
        mbedtls_ssl_set_bio(&ssl,&stream,sendBio,recvBio,nullptr);
        return true;
    }
};
SecureLink::SecureLink(ByteStream& s,PairSide side,ReceivePurpose purpose):impl_(std::make_unique<Impl>(s,side,purpose)){}
SecureLink::~SecureLink()=default;
PairStatus SecureLink::status() const noexcept{return impl_->status;}
bool SecureLink::pairedFor(PairSide side,ReceivePurpose purpose) const noexcept{
    return impl_->status==PairStatus::Paired&&impl_->side==side&&impl_->purpose==purpose;
}
std::optional<PairingCode> SecureLink::code() const{
    return (impl_->status==PairStatus::AwaitingUser || impl_->status==PairStatus::AwaitingPeer)?impl_->pairing:std::nullopt;
}
bool SecureLink::start(std::uint64_t now){
    auto& i=*impl_;
    if(i.status!=PairStatus::Idle)return false;
    if(i.stream.status()!=ConnectStatus::Connected || !validPurpose(i.purpose) ||
       (i.side!=PairSide::Sender && i.side!=PairSide::Receiver) || !i.configure()){
        i.finish(PairStatus::Error);return false;
    }
    i.phaseStart=now;i.status=PairStatus::Handshake;return true;
}
PairStatus SecureLink::tick(std::uint64_t now){
    auto& i=*impl_;
    if(i.status==PairStatus::Handshake){
        if(now<i.phaseStart || now-i.phaseStart>=kHandshakeMs)return i.finish(PairStatus::TimedOut);
        if(i.sasStage==SasStage::Tls){
            const auto rc=mbedtls_ssl_handshake(&i.ssl);
            if(retry(rc))return i.status;
            if(rc!=0 || mbedtls_ssl_get_version_number(&i.ssl)!=MBEDTLS_SSL_VERSION_TLS1_3)
                return i.finish(PairStatus::Error);
            PairingCode localCommit{};
            if(mbedtls_ssl_export_keying_material(&i.ssl,i.binding.data(),i.binding.size(),
                exporterLabel,sizeof(exporterLabel)-1,nullptr,0,1)!=0 ||
                psa_generate_random(i.nonce.data(),i.nonce.size())!=PSA_SUCCESS ||
                !commitment(i.binding,i.purpose,i.side,i.nonce,localCommit))return i.finish(PairStatus::Error);
            i.sasOutgoing=sasFrame(SasKind::Commitment,i.purpose,i.side,localCommit);
            i.sasStage=SasStage::Commit;
        }
        if(i.sasSent<i.sasOutgoing.size()){
            const auto rc=mbedtls_ssl_write(&i.ssl,i.sasOutgoing.data()+i.sasSent,i.sasOutgoing.size()-i.sasSent);
            if(rc>0)i.sasSent+=static_cast<std::size_t>(rc);
            else if(!retry(rc))return i.finish(PairStatus::Error);
            if(i.sasSent<i.sasOutgoing.size())return i.status;
        }
        if(i.sasReceived<i.sasIncoming.size()){
            const auto rc=mbedtls_ssl_read(&i.ssl,i.sasIncoming.data()+i.sasReceived,i.sasIncoming.size()-i.sasReceived);
            if(rc>0)i.sasReceived+=static_cast<std::size_t>(rc);
            else if(!retry(rc))return i.finish(PairStatus::Error);
            if(i.sasReceived<i.sasIncoming.size())return i.status;
        }
        const auto peerSide=opposite(i.side);
        if(i.sasStage==SasStage::Commit){
            if(!sasValue(i.sasIncoming,SasKind::Commitment,i.purpose,peerSide,i.peerCommit))return i.finish(PairStatus::Error);
            i.sasOutgoing=sasFrame(SasKind::Reveal,i.purpose,i.side,i.nonce);
            i.sasIncoming.fill(0);i.sasSent=i.sasReceived=0;
            i.sasStage=SasStage::Reveal;return i.status;
        }
        PairingCode peerNonce{},digest{};
        if(!verifyReveal(i.sasIncoming,i.binding,i.purpose,peerSide,i.peerCommit,peerNonce)||
           !comparison(i.binding,i.purpose,i.side==PairSide::Sender?i.nonce:peerNonce,
               i.side==PairSide::Receiver?i.nonce:peerNonce,digest))return i.finish(PairStatus::Error);
        i.binding.fill(0);i.nonce.fill(0);i.peerCommit.fill(0);
        i.sasIncoming.fill(0);i.sasOutgoing.fill(0);
        i.pairing=digest;i.phaseStart=now;i.status=PairStatus::AwaitingUser;
    }else if(i.status==PairStatus::AwaitingUser || i.status==PairStatus::AwaitingPeer){
        if(now<i.phaseStart || now-i.phaseStart>=kConfirmMs)return i.finish(PairStatus::TimedOut);
        if(i.status==PairStatus::AwaitingUser)return i.status; // never process app data yet
        if(i.sent<i.outgoing.size()){
            const auto rc=mbedtls_ssl_write(&i.ssl,i.outgoing.data()+i.sent,i.outgoing.size()-i.sent);
            if(rc>0)i.sent+=static_cast<std::size_t>(rc);
            else if(!retry(rc))return i.finish(PairStatus::Error);
            if(i.sent<i.outgoing.size())return i.status;
        }
        if(i.received<i.incoming.size()){
            const auto rc=mbedtls_ssl_read(&i.ssl,i.incoming.data()+i.received,i.incoming.size()-i.received);
            if(rc>0)i.received+=static_cast<std::size_t>(rc);
            else if(!retry(rc))return i.finish(PairStatus::Error);
        }
        if(i.received==i.incoming.size() && i.incoming!=approval(i.purpose,i.side==PairSide::Sender?PairSide::Receiver:PairSide::Sender))
            return i.finish(PairStatus::Error);
        if(i.sent==i.outgoing.size() && i.received==i.incoming.size()){
            i.pairing.reset();i.status=PairStatus::Paired;
        }
    }else if(i.status==PairStatus::Paired && !i.payload.empty()){
        const auto rc=mbedtls_ssl_write(&i.ssl,i.payload.data()+i.writeOffset,i.payload.size()-i.writeOffset);
        if(rc>0){
            i.writeOffset+=static_cast<std::size_t>(rc);
            if(i.writeOffset==i.payload.size()){i.payload.clear();i.writeOffset=0;}
        }else if(!retry(rc))return i.finish(PairStatus::Error);
    }
    return i.status;
}
bool SecureLink::approve(const PairingCode& compared,std::uint64_t now){
    auto& i=*impl_;
    if(i.status!=PairStatus::AwaitingUser || !i.pairing)return false;
    if(now<i.phaseStart || now-i.phaseStart>=kConfirmMs){i.finish(PairStatus::TimedOut);return false;}
    if(compared!=*i.pairing){i.finish(PairStatus::Error);return false;}
    i.outgoing=approval(i.purpose,i.side);i.status=PairStatus::AwaitingPeer;return true;
}
void SecureLink::cancel() noexcept{impl_->finish(PairStatus::Closed);}
bool SecureLink::queueWrite(const std::uint8_t* data,std::size_t count){
    auto& i=*impl_;
    if(i.status!=PairStatus::Paired || !data || !count || count>kStreamChunkLimit || !i.payload.empty())return false;
    i.payload.assign(data,data+count);i.writeOffset=0;return true;
}
bool SecureLink::pendingWrite() const noexcept{return !impl_->payload.empty();}
IoResult SecureLink::read(std::uint8_t* data,std::size_t cap){
    auto& i=*impl_;
    if(i.status==PairStatus::Closed)return {IoStatus::Closed,0};
    if(i.status!=PairStatus::Paired || !data || !cap)return {IoStatus::Error,0};
    const auto rc=mbedtls_ssl_read(&i.ssl,data,std::min(cap,kStreamChunkLimit));
    if(rc>0)return {IoStatus::Progress,static_cast<std::size_t>(rc)};
    if(retry(rc))return {IoStatus::WouldBlock,0};
    if(rc==0 || rc==MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY){i.finish(PairStatus::Closed);return {IoStatus::Closed,0};}
    i.finish(PairStatus::Error);return {IoStatus::Error,0};
}
}
