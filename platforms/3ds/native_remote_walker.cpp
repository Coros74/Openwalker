#include "native_remote_walker.hpp"
#include "pwx/transport/departure_exchange.hpp"
#include "pwx/transport/handoff_file_store.hpp"
#include "pwx/transport/stroll_return.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef PWX_NATIVE_WALKER_TEST
#include "native_wireless.hpp"
#include <3ds.h>
#endif

namespace pwx::platform {
namespace {
using namespace pwx::transport;
using Bytes=std::vector<std::uint8_t>;
std::string chain(const std::string& root){return root+"/remote-walker-live";}
std::string folder(const std::string& root,std::string_view id){return root+"/remote-walker-"+std::string(id);}
bool validId(std::string_view id){
    return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
bool present(const std::string& path){struct stat s{};return stat(path.c_str(),&s)==0||errno!=ENOENT;}
bool directory(const std::string& path){
    struct stat s{};return mkdir(path.c_str(),0700)==0||(errno==EEXIST&&stat(path.c_str(),&s)==0&&S_ISDIR(s.st_mode));
}
bool syncParent(const std::string& path){
#ifdef __3DS__
    // FAT devoptab flushes files; directory fsync isn't available.
    (void)path;return true;
#else
    const auto parent=path.substr(0,path.find_last_of('/'));
    const auto fd=open(parent.c_str(),O_RDONLY|O_DIRECTORY);
    if(fd<0)return false;
    const bool synced=fsync(fd)==0;
    return close(fd)==0&&synced;
#endif
}
std::optional<Bytes> readFrame(const std::string& path,std::size_t size){
    auto* f=std::fopen(path.c_str(),"rb");
    if(!f)return {};
    Bytes data(size);
    const bool ok=std::fread(data.data(),1,size,f)==size&&std::fgetc(f)==EOF&&!std::ferror(f);
    return std::fclose(f)==0&&ok?std::optional<Bytes>(std::move(data)):std::nullopt;
}
bool persist(const std::string& path,const Bytes& data){
    if(!present(path)){
        const auto temp=path+".tmp";
        auto* f=std::fopen(temp.c_str(),"wb");
        if(!f)return false;
        const bool ok=std::fwrite(data.data(),1,data.size(),f)==data.size()&&
            std::fflush(f)==0&&fsync(fileno(f))==0;
        if(std::fclose(f)!=0||!ok||readFrame(temp,data.size())!=data||
           present(path)||std::rename(temp.c_str(),path.c_str())!=0)return false;
    }
    if(readFrame(path,data.size())!=data)return false;
    const auto fd=open(path.c_str(),O_RDWR);
    if(fd<0)return false;
    const bool ok=fsync(fd)==0;
    return close(fd)==0&&ok&&syncParent(path);
}
bool load(HandoffFileStore& store,std::string& error,bool recover=false){
    auto s=store.load();
    if(recover&&s==HandoffStoreStatus::NeedsRecovery)s=store.recoverTail();
    if(s==HandoffStoreStatus::Ready||s==HandoffStoreStatus::Empty)return true;
    error=store.error();if(error.empty())error="Cannot verify wireless walker journal.";
    return false;
}
std::string profileBase(const std::string& root,const HandoffRecord& r){return folder(root,r.offer.walkId)+"/profile";}
bool prepareProfile(const std::string& root,const HandoffRecord& r,const LocalProfile& idle){
    std::string error;auto s=parseWalkSession(r.offer.document,error);
    if(!s||!s->transfer()||!s->view().walkingPokemon)return false;
    const auto dir=folder(root,r.offer.walkId);
    if(!directory(dir))return false;
    ProfileStore store(profileBase(root,r));LocalProfile profile;
    const auto status=store.load(profile);
    if(status==LoadProfile::Loaded)return profile.sessionFingerprint==s->fingerprint();
    if(status!=LoadProfile::Missing)return false;
    profile.sessionFingerprint=s->fingerprint();
    profile.walker.walkingPokemon=true;
    profile.walker.settings=idle.walker.settings;
    profile.walker.rng=idle.walker.rng;
    profile.systemSteps=idle.systemSteps;
    return store.save(profile);
}
std::optional<ReturnMessage> frozenOffer(const std::string& root,const HandoffRecord& r){
    const auto path=folder(root,r.offer.walkId)+"/return.offer";
    const auto raw=readFrame(path,kReturnFrameSize);
    if(!raw)return {};
    const auto message=decodeReturn(raw->data(),raw->size());
    if(!message||message->kind!=ReturnKind::Results)return {};
    const auto valid=makeReturnOffer(r,message->results);
    if(!valid||encodeReturn(*valid)!=raw)return {};
    return valid;
}
bool retire(const std::string& root,const HandoffRecord& r,const ReturnMessage& offer,const ReturnMessage& receipt){
    if(!verifyReturnReceipt(r,offer,receipt))return false;
    const auto dir=folder(root,r.offer.walkId), old=chain(root), target=dir+"/retired";
    const auto bytes=encodeReturn(receipt);
    if(!bytes||!persist(dir+"/return.receipt",*bytes)||present(target)||
        std::rename(old.c_str(),target.c_str())!=0||!syncParent(target)||!syncParent(old))return false;
    HandoffFileStore archived(target,PairSide::Receiver);std::string error;
    return !present(old)&&load(archived,error)&&archived.current()&&
        archived.current()->phase==HandoffPhase::WalkerActive&&archived.current()->offer.walkId==r.offer.walkId;
}
RemoteWalkerState state(const std::string& root,const HandoffFileStore& store,std::string& error){
    if(!store.current()||store.current()->phase==HandoffPhase::WalkerCancelled)return RemoteWalkerState::Idle;
    const auto& r=*store.current();
    if(!validId(r.offer.walkId)){error="Invalid wireless walk ID.";return RemoteWalkerState::Error;}
    if(r.phase==HandoffPhase::WalkerPrepared)return RemoteWalkerState::Prepared;
    if(r.phase!=HandoffPhase::WalkerActive){error="Invalid wireless walker phase.";return RemoteWalkerState::Error;}
    const auto dir=folder(root,r.offer.walkId);
    return present(dir+"/return.offer")||present(dir+"/return.receipt")?RemoteWalkerState::Frozen:RemoteWalkerState::Active;
}
}
RemoteWalkerState inspectNativeRemoteWalker(const std::string& root,std::string& error){
    error.clear();HandoffFileStore store(chain(root),PairSide::Receiver);
    return load(store,error,true)?state(root,store,error):RemoteWalkerState::Error;
}
std::unique_ptr<NativeStartup> openNativeRemoteWalker(const std::string& root,std::string& error){
    error.clear();HandoffFileStore store(chain(root),PairSide::Receiver);
    if(!load(store,error,true))return {};
    const auto s=state(root,store,error);
    if(s!=RemoteWalkerState::Active&&s!=RemoteWalkerState::Frozen)return {};
    const auto& r=*store.current();
    auto result=std::make_unique<NativeStartup>();
    result->session=parseWalkSession(r.offer.document,error);
    if(!result->session||!result->session->transfer())return {};
    result->store=std::make_unique<ProfileStore>(profileBase(root,r));
    if(result->store->load(result->profile)!=LoadProfile::Loaded||
       result->profile.sessionFingerprint!=result->session->fingerprint()){
        error="Wireless checkpoint missing or mismatched; files preserved.";return {};
    }
    return result;
}
#ifndef PWX_NATIVE_WALKER_TEST
namespace {
class Receiver final:public NativeWirelessTask{
public:
    Receiver(SecureLink& link,StrollHandoff& h): exchange_(link,PairSide::Receiver,h){}
    void tick(std::uint64_t now,std::uint32_t keys) override{
        if(exchange_.state()==DepartureState::ReviewOffer&&(keys&KEY_A))exchange_.acceptOffer(now);
        exchange_.tick(now);
    }
    std::vector<std::pair<std::string,std::uint32_t>> actions()const override{
        return exchange_.state()==DepartureState::ReviewOffer?std::vector<std::pair<std::string,std::uint32_t>>{{"Accept Pokemon",KEY_A}}:std::vector<std::pair<std::string,std::uint32_t>>{};
    }
    std::string display()const override{
        switch(exchange_.state()){
        case DepartureState::ReviewOffer:{
            std::string e;auto s=exchange_.offeredSession(e);
            if(s){const auto v=s->view();return "Receive "+std::string(v.companion.name)+"?\nTrainer: "+std::string(v.trainerName)+"\nRoute: "+std::string(v.route.name);}
            return "Invalid Pokemon offer. Press B to disconnect.";
        }
        case DepartureState::Aborted:return "The game device cancelled the departure.";
        case DepartureState::Complete:return "Pokemon received! Press B to open the walker.";
        case DepartureState::Error:return "Transfer paused. Reconnect on both devices to resume.";
        default:return "Waiting for the game device to finish departure.";
        }
    }
private:
    DepartureExchange exchange_;
};
class ReturnSender final:public NativeWirelessTask{
public:
    ReturnSender(SecureLink& link,std::string root,const HandoffRecord& record,ReturnMessage offer)
      :channel_(link,PairSide::Sender),root_(std::move(root)),record_(record),offer_(std::move(offer)){}
    void tick(std::uint64_t now,std::uint32_t keys)override{
        if(phase_==0&&(keys&KEY_A)){
            const auto bytes=encodeReturn(offer_);
            if(!bytes||!persist(folder(root_,offer_.walkId)+"/return.offer",*bytes)||!channel_.queue(offer_,now)){
                phase_=3;return;
            }
            sent_=now;phase_=1;
        }
        if(phase_!=1)return;
        const auto receipt=channel_.tick(now);
        if(channel_.failed()||now<sent_||now-sent_>=180000){phase_=3;return;}
        if(receipt)phase_=retire(root_,record_,offer_,*receipt)?2:3;
    }
    std::vector<std::pair<std::string,std::uint32_t>> actions()const override{
        return phase_==0?std::vector<std::pair<std::string,std::uint32_t>>{{"Send walk results",KEY_A}}:std::vector<std::pair<std::string,std::uint32_t>>{};
    }
    std::string display()const override{
        switch(phase_){
        case 0:return "Send this stroll journal to the original game device. Keep the game closed.";
        case 1:return "Waiting for a verified receipt. Walk results are frozen.";
        case 2:return "Return confirmed! Press B to open the walker.";
        default:return "Return paused or refused. Reconnect to finish this return.";
        }
    }
private:
    ReturnChannel channel_;std::string root_;const HandoffRecord& record_;ReturnMessage offer_;
    unsigned phase_=0;std::uint64_t sent_=0;
};
}
bool receiveNativeRemoteWalk(const std::string& root,const LocalProfile& idle,std::string& error){
    HandoffFileStore store(chain(root),PairSide::Receiver);
    if(!load(store,error,true))return true;
    const auto s=state(root,store,error);
    if(s==RemoteWalkerState::Frozen||s==RemoteWalkerState::Error){
        if(error.empty())error="Finish the pending return first.";
        return true;
    }
    StrollHandoff handoff(PairSide::Receiver,[&](const HandoffRecord& r){
        if(!validId(r.offer.walkId))return false;
        const auto dir=folder(root,r.offer.walkId);
        if(present(dir+"/retired")||present(dir+"/cancelled"))return false;
        if(r.phase==HandoffPhase::WalkerPrepared){
            std::string e;auto offered=parseWalkSession(r.offer.document,e);
            if(!offered||!offered->transfer()||!offered->view().walkingPokemon)return false;
            if(store.current()&&store.current()->phase==HandoffPhase::WalkerCancelled&&
               store.current()->offer.walkId!=r.offer.walkId){
                const auto old=folder(root,store.current()->offer.walkId);
                if(!directory(old)||!persist(old+"/cancelled",Bytes{1}))return false;
            }
        }
        if(r.phase==HandoffPhase::WalkerActive&&!prepareProfile(root,r,idle))return false;
        return store.save(r);
    });
    if(store.current()&&!handoff.restore(*store.current())){
        error="Cannot restore the previous wireless handoff.";return true;
    }
    return runNativeWireless(ReceivePurpose::Walk,PairSide::Receiver,[&](SecureLink& link){
        return std::make_unique<Receiver>(link,handoff);
    });
}
bool returnNativeRemoteWalk(const std::string& root,std::string_view doc,std::string& error){
    HandoffFileStore store(chain(root),PairSide::Receiver);
    if(!load(store,error,true))return true;
    const auto s=state(root,store,error);
    if(s!=RemoteWalkerState::Active&&s!=RemoteWalkerState::Frozen){
        if(error.empty())error="No wireless stroll to return.";
        return true;
    }
    const auto& r=*store.current();
    auto offer=s==RemoteWalkerState::Frozen?frozenOffer(root,r):makeReturnOffer(r,doc);
    if(!offer){error="Cannot verify the return journal. Files preserved.";return true;}
    const auto receiptPath=folder(root,r.offer.walkId)+"/return.receipt";
    if(present(receiptPath)){
        const auto saved=readFrame(receiptPath,kReturnFrameSize);
        const auto receipt=saved?decodeReturn(saved->data(),saved->size()):std::nullopt;
        if(!receipt||!retire(root,r,*offer,*receipt))error="Cannot verify retirement. Keep the wireless files.";
        return true;
    }
    return runNativeWireless(ReceivePurpose::Return,PairSide::Sender,[&](SecureLink& link){
        return std::make_unique<ReturnSender>(link,root,r,*offer);
    });
}
#endif
}
