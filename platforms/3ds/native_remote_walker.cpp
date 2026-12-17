#include "pwx/host/save_preview.hpp"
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
std::string fallback(const std::string& root){return root+"/remote-walker-fallback";}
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
std::string profileBase(const std::string& root,const HandoffRecord& r,std::uint32_t seq=0){
    return folder(root,r.offer.walkId)+(seq?"/empty-"+std::to_string(seq):"/profile");
}
std::string returnDirectory(const std::string& root,const HandoffRecord& r){return folder(root,r.offer.walkId)+"/returns";}
std::unique_ptr<NativeStartup> readProfile(const std::string& root,const HandoffRecord& r,std::uint32_t seq,std::string& error){
    auto out=std::make_unique<NativeStartup>();
    const auto base=profileBase(root,r,seq);
    out->store=std::make_unique<ProfileStore>(base);
    if(out->store->load(out->profile)!=LoadProfile::Loaded){
        error="Wireless checkpoint missing; files preserved.";return {};
    }
    if(seq)out->session=prepareSession(out->profile,true,base.c_str(),nullptr,false,{},error);
    else out->session=parseWalkSession(r.offer.document,error);
    if(!out->session||out->profile.sessionFingerprint!=out->session->fingerprint()||
       (seq?out->session->transfer().has_value()||out->session->view().walkingPokemon:!out->session->transfer())){
        error="Wireless checkpoint mismatched; files preserved.";return {};
    }
    return out;
}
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
// Recover the old occupied return filenames if an update occurred while a
// return was frozen. The new history never accepts an unmatched receipt.
bool importLegacyReturn(const std::string& root,const HandoffRecord& r,std::string& error){
    const auto dir=folder(root,r.offer.walkId);
    ReturnFileHistory history(returnDirectory(root,r),PairSide::Receiver);
    const auto intervals=history.inspect(r,error);if(!intervals)return false;
    const auto op=dir+"/return.offer",rp=dir+"/return.receipt";
    if(!present(op)&&!present(rp))return true;
    const auto bytes=readFrame(op,kReturnFrameSize);
    const auto offer=bytes?decodeReturn(bytes->data(),bytes->size()):std::nullopt;
    if(!offer||offer->emptySequence||offer->kind!=ReturnKind::Results||!history.remember(r,*offer,error)){
        error="Cannot verify the original frozen return.";return false;
    }
    if(present(rp)){
        const auto raw=readFrame(rp,kReturnFrameSize);
        const auto receipt=raw?decodeReturn(raw->data(),raw->size()):std::nullopt;
        if(!receipt||receipt->emptySequence||receipt->kind!=ReturnKind::Committed||!history.remember(r,*receipt,error)){
            error="Cannot verify the original return receipt.";return false;
        }
    }
    return true;
}
struct Interval {
    std::uint32_t sequence=0;
    std::optional<ReturnMessage> previous,offer;
};
std::optional<ReturnMessage> checkpointOffer(const HandoffRecord& r,const Interval& interval,const NativeStartup& saved,std::string& error){
    auto supplement=pwx::host::encodeHgssTrainerCards(pwx::host::pendingHgssTrainerCards(saved.profile.walker.peer));
    if(interval.sequence==0){
        const auto doc=makeWalkReturnResult(*saved.session,saved.profile.walker,saved.profile.sessionFingerprint,error);
        const auto data=doc?parseWalkReturnResult(*doc):std::nullopt;
        if(!data)return {};
        return makeReturnOffer(r,ReturnResults{
            data->steps,data->watts,data->items,data->friendGifts,data->captures,false,std::move(supplement)});
    }
    if(!interval.previous){error="Missing committed predecessor receipt.";return {};}
    const auto data=emptyWalkReturnData(*saved.session,saved.profile.walker,saved.profile.sessionFingerprint,error);
    if(!data)return {};
    return makeEmptyReturnOffer(r,*interval.previous,ReturnResults{
        data->steps,data->watts,data->items,data->friendGifts,data->captures,data->joined,std::move(supplement)});
}
std::optional<Interval> interval(const std::string& root,const HandoffRecord& r,std::string& error){
    if(!importLegacyReturn(root,r,error))return {};
    ReturnFileHistory history(returnDirectory(root,r),PairSide::Receiver);
    const auto intervals=history.inspect(r,error);
    if(!intervals)return {};
    Interval out{};
    for(const auto& entry:*intervals){
        out.offer=entry.offer;
        if(!entry.receipt)break;
        out.previous=entry.receipt;++out.sequence;out.offer.reset();
    }
    // Only the final committed transition might be interrupted after the
    // receipt was recorded but before its independently retained successor.
    if(out.sequence){
        const auto predSeq=out.sequence-1;
        const auto& pred=(*intervals)[predSeq];
        auto saved=readProfile(root,r,predSeq,error);
        if(!saved)return {};
        Interval predecessor{predSeq,predSeq?(*intervals)[predSeq-1].receipt:std::nullopt,pred.offer};
        const auto expected=checkpointOffer(r,predecessor,*saved,error);
        if(!expected||encodeReturn(*expected)!=encodeReturn(pred.offer)){
            error="Committed return differs from its frozen checkpoint.";return {};
        }
        if(!retainEmptySuccessor(profileBase(root,r,predSeq),*saved->session,saved->profile,profileBase(root,r,out.sequence),error))
            return {};
    }
    if(out.offer){
        auto saved=readProfile(root,r,out.sequence,error);
        if(!saved)return {};
        const auto expected=checkpointOffer(r,out,*saved,error);
        if(!expected||encodeReturn(*expected)!=encodeReturn(*out.offer)){
            error="Frozen return differs from retained checkpoint.";return {};
        }
    }
    return out;
}
bool completeReturn(const std::string& root,const HandoffRecord& r,const ReturnMessage& offer,const ReturnMessage& receipt,std::string& error){
    ReturnFileHistory history(returnDirectory(root,r),PairSide::Receiver);
    const auto current=interval(root,r,error);
    if(!current||!current->offer||encodeReturn(*current->offer)!=encodeReturn(offer)||
       !history.remember(r,receipt,error))return false;
    const auto successor=interval(root,r,error);
    return successor&&successor->sequence==offer.emptySequence+1&&!successor->offer;
}
RemoteWalkerState state(const std::string& root,const HandoffFileStore& store,std::string& error){
    if(!store.current()||store.current()->phase==HandoffPhase::WalkerCancelled)return RemoteWalkerState::Idle;
    const auto& r=*store.current();
    if(!validId(r.offer.walkId)){error="Invalid wireless walk ID.";return RemoteWalkerState::Error;}
    if(r.phase==HandoffPhase::WalkerPrepared)return RemoteWalkerState::Prepared;
    if(r.phase!=HandoffPhase::WalkerActive){error="Invalid wireless walker phase.";return RemoteWalkerState::Error;}
    const auto active=interval(root,r,error);if(!active)return RemoteWalkerState::Error;
    if(active->sequence)return active->offer?RemoteWalkerState::RegisteredFrozen:RemoteWalkerState::Registered;
    return active->offer?RemoteWalkerState::Frozen:RemoteWalkerState::Active;
}
std::unique_ptr<HandoffFileStore> currentStore(const std::string& root,std::string& error){
    auto live=std::make_unique<HandoffFileStore>(chain(root),PairSide::Receiver);
    if(!load(*live,error,true))return {};
    if(live->current()&&live->current()->phase!=HandoffPhase::WalkerCancelled)return live;
    if(!present(fallback(root)))return live;
    auto old=std::make_unique<HandoffFileStore>(fallback(root),PairSide::Receiver);
    if(!load(*old,error,true)||!old->current()||state(root,*old,error)!=RemoteWalkerState::Registered){
        // A fallback can itself have a frozen empty return after a cancelled
        // receive; preserve that state and allow exact recovery.
        if(old->current()&&state(root,*old,error)==RemoteWalkerState::RegisteredFrozen)return old;
        if(error.empty())error="Retained registration is invalid.";return {};
    }
    return old;
}
bool moveChain(const std::string& from,const std::string& to){
    return !present(to)&&std::rename(from.c_str(),to.c_str())==0&&syncParent(from)&&syncParent(to);
}
}
RemoteWalkerState inspectNativeRemoteWalker(const std::string& root,std::string& error){
    error.clear();auto store=currentStore(root,error);
    return store?state(root,*store,error):RemoteWalkerState::Error;
}
std::unique_ptr<NativeStartup> openNativeRemoteWalker(const std::string& root,std::string& error){
    error.clear();auto store=currentStore(root,error);if(!store||!store->current())return {};
    const auto s=state(root,*store,error);
    if(s!=RemoteWalkerState::Active&&s!=RemoteWalkerState::Frozen&&s!=RemoteWalkerState::Registered&&s!=RemoteWalkerState::RegisteredFrozen)return {};
    const auto& r=*store->current();
    const auto current=interval(root,r,error);
    return current?readProfile(root,r,current->sequence,error):nullptr;
}
bool suspendNativeRemoteRegistration(const std::string& root,std::string& error){
    error.clear();auto store=currentStore(root,error);if(!store)return false;
    const auto s=state(root,*store,error);
    if(s==RemoteWalkerState::Idle)return true;
    if(s!=RemoteWalkerState::Registered||!store->current()){error="Return the current stroll first.";return false;}
    auto profile=openNativeRemoteWalker(root,error);
    if(!profile||!cleanEmptyInterval(*profile->session,profile->profile)){
        error="Return the empty walk rewards before receiving another Pokemon.";return false;
    }
    if(present(fallback(root)))return true;
    if(!moveChain(chain(root),fallback(root))){error="Cannot preserve the previous registration.";return false;}
    return true;
}
bool nativeRemoteFallbackPresent(const std::string& root){return present(fallback(root));}
bool retireNativeRemoteFallback(const std::string& root,std::string& error){
    error.clear();
    if(!present(fallback(root)))return true;
    HandoffFileStore old(fallback(root),PairSide::Receiver);
    if(!load(old,error,true)||!old.current()||state(root,old,error)!=RemoteWalkerState::Registered)return false;
    const auto current=interval(root,*old.current(),error);
    auto profile=current?readProfile(root,*old.current(),current->sequence,error):nullptr;
    if(!profile||!cleanEmptyInterval(*profile->session,profile->profile)){
        error="Previous registration still has rewards.";return false;
    }
    const auto target=folder(root,old.current()->offer.walkId)+"/retired";
    if(!moveChain(fallback(root),target)){error="Cannot archive the previous registration.";return false;}
    return true;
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
            ReturnFileHistory history(returnDirectory(root_,record_),PairSide::Receiver);
            std::string error;
            if(!history.remember(record_,offer_,error)||!channel_.queue(offer_,now)){
                phase_=3;return;
            }
            sent_=now;phase_=1;
        }
        if(phase_!=1)return;
        const auto receipt=channel_.tick(now);
        if(channel_.failed()||now<sent_||now-sent_>=180000){phase_=3;return;}
        if(receipt){std::string error;phase_=completeReturn(root_,record_,offer_,*receipt,error)?2:3;}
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
    const auto selected=inspectNativeRemoteWalker(root,error);
    if(selected==RemoteWalkerState::Registered&&!suspendNativeRemoteRegistration(root,error))return true;
    if(selected==RemoteWalkerState::Active||selected==RemoteWalkerState::Frozen||
       selected==RemoteWalkerState::RegisteredFrozen||selected==RemoteWalkerState::Error){
        if(error.empty())error="Return the current stroll first.";return true;
    }
    HandoffFileStore store(chain(root),PairSide::Receiver);
    if(!load(store,error,true))return true;
    const auto s=state(root,store,error);
    if(s==RemoteWalkerState::Frozen||s==RemoteWalkerState::RegisteredFrozen||s==RemoteWalkerState::Error||s==RemoteWalkerState::Active){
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
        if(r.phase==HandoffPhase::WalkerActive&&(!prepareProfile(root,r,idle)||!retireNativeRemoteFallback(root,error)))return false;
        return store.save(r);
    });
    if(store.current()&&!handoff.restore(*store.current())){
        error="Cannot restore the previous wireless handoff.";return true;
    }
    return runNativeWireless(ReceivePurpose::Walk,PairSide::Receiver,[&](SecureLink& link){
        return std::make_unique<Receiver>(link,handoff);
    });
}
bool returnNativeRemoteWalk(const std::string& root,std::string& error){
    auto store=currentStore(root,error);if(!store||!store->current())return true;
    const auto s=state(root,*store,error);
    if(s!=RemoteWalkerState::Active&&s!=RemoteWalkerState::Frozen&&s!=RemoteWalkerState::Registered&&s!=RemoteWalkerState::RegisteredFrozen){
        if(error.empty())error="No wireless stroll to return.";return true;
    }
    const auto& r=*store->current();
    const auto current=interval(root,r,error);
    if(!current)return true;
    auto saved=readProfile(root,r,current->sequence,error);
    if(!saved)return true;
    auto offer=current->offer?current->offer:checkpointOffer(r,*current,*saved,error);
    if(!offer){error="Cannot verify return checkpoint. Files preserved.";return true;}
    return runNativeWireless(ReceivePurpose::Return,PairSide::Sender,[&](SecureLink& link){
        return std::make_unique<ReturnSender>(link,root,r,*offer);
    });
}
#endif
}
