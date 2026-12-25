#include "pwx/host/save_preview.hpp"
#include "native_remote_walker.hpp"
#if PWX_WITH_HGSS_DEMO
#include "native_local.hpp"
#include "pwx/host/native_departure.hpp"
#endif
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
std::optional<Bytes> readBounded(const std::string& path,std::size_t limit){
    auto* f=std::fopen(path.c_str(),"rb");if(!f)return {};
    Bytes data(limit);
    const auto count=std::fread(data.data(),1,limit,f);
    const bool ok=count>0&&std::fgetc(f)==EOF&&!std::ferror(f);
    if(std::fclose(f)!=0||!ok)return {};
    data.resize(count);return data;
}
std::optional<ReturnMessage> checkpointOffer(const std::string& root,const HandoffRecord& r,const Interval& interval,const NativeStartup& saved,std::string& error){
    auto supplement=pwx::host::encodeHgssTrainerCards(pwx::host::pendingHgssTrainerCards(saved.profile.walker.peer));
    if(interval.sequence==0){
        const auto doc=makeWalkReturnResult(*saved.session,saved.profile.walker,saved.profile.sessionFingerprint,error);
        const auto data=doc?parseWalkReturnResult(*doc):std::nullopt;
        if(!data)return {};
        const auto base=folder(root,r.offer.walkId);
        const auto p=base+"/carried-rewards",decision=base+"/replacement";
        auto plan=present(decision)?readBounded(decision,kReturnWireLimit+1):std::nullopt;
        if((present(decision)&&!plan)||bool(present(p))!=(plan&&plan->front()=='C')){
            error="The carried rewards are missing or incomplete.";return {};
        }
        if(present(p)){
            auto bytes=readBounded(p,8192);
            auto carry=bytes?host::decodeHgssCarrySupplement(*bytes):std::nullopt;
            if(!carry||!carry->occupiedCards.empty()||!saved.session->saveTag()||
               saved.session->saveTag()->identity!=carry->parcel.previous.identity){
                error="Carried walk rewards could not be verified.";return {};
            }
            carry->occupiedCards=host::pendingHgssTrainerCards(saved.profile.walker.peer);
            auto complete=host::encodeHgssCarrySupplement(*carry);
            if(!complete){error="Carried rewards exceed the return limit.";return {};}
            supplement=std::move(*complete);
        }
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
        const auto expected=checkpointOffer(root,r,predecessor,*saved,error);
        if(!expected||encodeReturn(*expected)!=encodeReturn(pred.offer)){
            error="Committed return differs from its frozen checkpoint.";return {};
        }
        if(!retainEmptySuccessor(profileBase(root,r,predSeq),*saved->session,saved->profile,profileBase(root,r,out.sequence),error))
            return {};
    }
    if(out.offer){
        auto saved=readProfile(root,r,out.sequence,error);
        if(!saved)return {};
        const auto expected=checkpointOffer(root,r,out,*saved,error);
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
using namespace host;
struct PriorReview {
    std::optional<HandoffRecord> record;
    std::optional<Interval> settled;
    HgssReplacementReview review;
    std::optional<Bytes> localWitness{};
};
PriorReview reviewPrior(const std::string& root,const WalkSession& next){
    if(!present(fallback(root))){
#if PWX_WITH_HGSS_DEMO
        NativeLocal local(root);std::string reason;
        if(!local.read(reason))return {{},{},{HgssReplacement::Blocked,reason,{}}};
        if(local.fallbackRegistration()){
            const auto binding=local.registrationBinding(reason);
            auto package=local.session(reason);LocalProfile profile;
            ProfileStore store(local.profilePath());
            auto tag=binding?makeHgssSaveTag(*binding):std::nullopt;
            if(!package||!tag||store.load(profile)!=LoadProfile::Loaded)
                return {{},{},{HgssReplacement::Blocked,"Previous local registration could not be verified.",{}}};
            auto result=reviewHgssReplacement(*package,profile.walker,profile.sessionFingerprint,next,&*tag);
            const auto encoded=encodeProfile(profile);Bytes witness(encoded.begin(),encoded.end());
            const auto path=local.profilePath();witness.insert(witness.end(),path.begin(),path.end());
            return {{},{},std::move(result),std::move(witness)};
        }
#endif
        return {{},{},{HgssReplacement::Clean,{},{}}};
    }
    std::string error;HandoffFileStore old(fallback(root),PairSide::Receiver);
    if(!load(old,error,true)||!old.current()||state(root,old,error)!=RemoteWalkerState::Registered)
        return {{},{},{HgssReplacement::Blocked,"Finish the previous transfer first.",{}}};
    auto settled=interval(root,*old.current(),error);
    auto profile=settled?readProfile(root,*old.current(),settled->sequence,error):nullptr;
    if(!profile)return {{},{},{HgssReplacement::Blocked,error,{}}};
    return {*old.current(),settled,reviewHgssReplacement(*profile->session,
        profile->profile.walker,profile->profile.sessionFingerprint,next)};
}
std::optional<Bytes> replacementPlan(const std::string& root,const PriorReview& prior,std::string& error){
    if(prior.localWitness){
        auto digest=handoffSha256(prior.localWitness->data(),prior.localWitness->size());
        if(!digest)return {};
        Bytes plan{static_cast<std::uint8_t>(prior.review.decision==HgssReplacement::Carry?'C':'D'),'L'};
        plan.insert(plan.end(),digest->begin(),digest->end());return plan;
    }
    if(!prior.record||!prior.settled)return {};
    auto profile=readProfile(root,*prior.record,prior.settled->sequence,error);
    auto previous=profile?checkpointOffer(root,*prior.record,*prior.settled,*profile,error):std::nullopt;
    auto wire=previous?encodeReturn(*previous):std::nullopt;
    if(!wire)return {};
    Bytes plan{static_cast<std::uint8_t>(prior.review.decision==HgssReplacement::Carry?'C':'D')};
    plan.insert(plan.end(),wire->begin(),wire->end());return plan;
}
bool moveChain(const std::string& from,const std::string& to);
bool finishReplacement(const std::string& root,const HandoffRecord& next,std::string& error){
    if(!present(fallback(root)))return true;
    auto session=parseWalkSession(next.offer.document,error);if(!session)return false;
    auto prior=reviewPrior(root,*session);
    if(!prior.record||prior.review.decision==HgssReplacement::Blocked){error=prior.review.message;return false;}
    if(prior.review.decision!=HgssReplacement::Clean){
        auto expected=replacementPlan(root,prior,error);
        auto saved=expected?readFrame(folder(root,next.offer.walkId)+"/replacement",expected->size()):std::nullopt;
        if(!expected||saved!=expected){error="The previous reward decision differs. Original files preserved.";return false;}
        if(prior.review.carry){
            auto canonical=encodeHgssCarrySupplement({{},*prior.review.carry});
            if(!canonical||readFrame(folder(root,next.offer.walkId)+"/carried-rewards",canonical->size())!=canonical){
                error="The previous walk rewards could not be verified.";return false;
            }
        }
    }
    return moveChain(fallback(root),folder(root,prior.record->offer.walkId)+"/retired");
}
bool approveIncoming(const std::string& root,const WalkSession& next,bool discard,std::string& error){
    if(!next.transfer())return false;
    const auto prior=reviewPrior(root,next);
    if(prior.review.decision==HgssReplacement::Blocked||(prior.review.decision==HgssReplacement::Discard)!=discard)
        return false;
    if(prior.review.decision==HgssReplacement::Clean)return true;
    auto plan=replacementPlan(root,prior,error);
    const auto dir=folder(root,next.transfer()->walkId);
    if(!plan||!directory(dir)||!persist(dir+"/replacement",*plan))return false;
    if(prior.review.carry){
        auto payload=encodeHgssCarrySupplement({{},*prior.review.carry});
        if(!payload||!persist(dir+"/carried-rewards",*payload))return false;
    }
    return true;
}
std::unique_ptr<HandoffFileStore> currentStore(const std::string& root,std::string& error){
    auto live=std::make_unique<HandoffFileStore>(chain(root),PairSide::Receiver);
    if(!load(*live,error,true))return {};
    if(live->current()&&live->current()->phase!=HandoffPhase::WalkerCancelled){
        if(live->current()->phase==HandoffPhase::WalkerActive&&!finishReplacement(root,*live->current(),error))return {};
        return live;
    }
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
bool suspendNativeRemoteRegistration(const std::string& root,std::string& error,bool reviewPending){
    error.clear();auto store=currentStore(root,error);if(!store)return false;
    const auto s=state(root,*store,error);
    if(s==RemoteWalkerState::Idle)return true;
    if(s!=RemoteWalkerState::Registered||!store->current()){error="Return the current stroll first.";return false;}
    auto profile=openNativeRemoteWalker(root,error);
    if(!profile||profile->profile.walker.walkingPokemon||profile->profile.walker.companion.generated||
       (!reviewPending&&(!cleanEmptyInterval(*profile->session,profile->profile)||
        !host::pendingHgssTrainerCards(profile->profile.walker.peer).empty()))){
        error="Return the empty walk rewards before receiving another Pokemon.";return false;
    }
    if(present(fallback(root)))return true;
    if(!moveChain(chain(root),fallback(root))){error="Cannot preserve the previous registration.";return false;}
    return true;
}
#if PWX_WITH_HGSS_DEMO
NativeLocalTargetReview reviewNativeLocalTarget(const std::string& root,const WalkSaveTag& tag){
    std::string error;auto old=currentStore(root,error);
    if(!old||!old->current()||state(root,*old,error)!=RemoteWalkerState::Registered)
        return {HgssReplacement::Blocked,"Finish the previous transfer first.",{}};
    const auto settled=interval(root,*old->current(),error);
    const auto profile=settled?readProfile(root,*old->current(),settled->sequence,error):nullptr;
    if(!profile)return {HgssReplacement::Blocked,error,{}};
    auto review=reviewHgssReplacement(*profile->session,profile->profile.walker,profile->profile.sessionFingerprint,
        std::optional<WalkSaveTag>(tag));
    NativeLocalTargetReview result{review.decision,review.message,{tag,{},{}}};
    if(review.decision==HgssReplacement::Blocked||review.decision==HgssReplacement::Clean)return result;
    const auto expected=replacementPlan(root,PriorReview{*old->current(),settled,review},error);
    if(!expected)return {HgssReplacement::Blocked,"Could not verify previous wireless rewards.",{}};
    result.origin.decision=*expected;
    if(review.carry){
        auto payload=encodeHgssCarrySupplement({{},*review.carry});
        if(!payload)return {HgssReplacement::Blocked,"The previous rewards cannot be retained.",{}};
        result.origin.carried=std::move(*payload);
    }
    return result;
}
bool retireNativeRemoteForLocal(const std::string& root,const NativeLocal& local,std::string& error){
    if(!present(fallback(root)))return true;
    if(!present(local.remoteOriginPath()))return retireNativeRemoteFallback(root,error);
    auto current=local.session(error);
    if(!current||!current->saveTag())return false;
    auto review=reviewNativeLocalTarget(root,*current->saveTag());
    if(review.origin.decision.empty()||readFrame(local.remoteOriginPath(),review.origin.decision.size())!=review.origin.decision||
        (!review.origin.carried.empty()&&readFrame(local.remoteOriginPath()+".carry",review.origin.carried.size())!=review.origin.carried)){
        error="Previous wireless reward decision differs. Original files preserved.";return false;
    }
    HandoffFileStore old(fallback(root),PairSide::Receiver);
    if(!load(old,error,true)||!old.current()||!moveChain(fallback(root),folder(root,old.current()->offer.walkId)+"/retired")){
        if(error.empty())error="Could not archive the wireless registration.";return false;
    }
    return true;
}
#endif
#if PWX_WITH_HGSS_DEMO
bool retirePriorNativeLocal(const std::string& root,NativeLocal& local,std::string& error){
    if(!local.fallbackRegistration())return true;
    if(local.cleanRegistered())return local.retireFallback(error);
    auto live=currentStore(root,error);
    if(!live||!live->current()||live->current()->phase!=HandoffPhase::WalkerActive)return false;
    const auto& next=*live->current();
    auto session=parseWalkSession(next.offer.document,error);
    if(!session)return false;
    auto prior=reviewPrior(root,*session);
    if(!prior.localWitness||prior.review.decision==HgssReplacement::Blocked||prior.review.decision==HgssReplacement::Clean){
        error="Cannot verify previous local rewards.";return false;
    }
    const auto p=folder(root,next.offer.walkId);
    auto expected=replacementPlan(root,prior,error);
    if(!expected||readFrame(p+"/replacement",expected->size())!=expected){
        error="Previous local reward decision changed.";return false;
    }
    if(prior.review.carry){
        auto carried=encodeHgssCarrySupplement({{},*prior.review.carry});
        if(!carried||readFrame(p+"/carried-rewards",carried->size())!=carried){
            error="Previous local rewards could not be verified.";return false;
        }
    }
    return local.retireFallback(error,true);
}
#endif
bool nativeRemoteFallbackPresent(const std::string& root){return present(fallback(root));}
bool retireNativeRemoteFallback(const std::string& root,std::string& error){
    error.clear();
    if(!present(fallback(root)))return true;
    HandoffFileStore old(fallback(root),PairSide::Receiver);
    if(!load(old,error,true)||!old.current()||state(root,old,error)!=RemoteWalkerState::Registered)return false;
    const auto current=interval(root,*old.current(),error);
    auto profile=current?readProfile(root,*old.current(),current->sequence,error):nullptr;
    if(!profile||!cleanEmptyInterval(*profile->session,profile->profile)||
       !host::pendingHgssTrainerCards(profile->profile.walker.peer).empty()){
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
    Receiver(SecureLink& link,StrollHandoff& h,std::string root):
        exchange_(link,PairSide::Receiver,h),root_(std::move(root)){}
    void tick(std::uint64_t now,std::uint32_t keys) override{
        if(exchange_.state()==DepartureState::ReviewOffer&&(keys&(KEY_A|KEY_X))){
            std::string error;auto next=exchange_.offeredSession(error);
            if(next&&approveIncoming(root_,*next,(keys&KEY_X)!=0,error))exchange_.acceptOffer(now);
        }
        exchange_.tick(now);
        if(exchange_.state()!=DepartureState::ReviewOffer){review_.reset();return;}
        if(review_)return;
        std::string issue;auto next=exchange_.offeredSession(issue);
        if(next)review_=reviewPrior(root_,*next).review;
    }
    std::vector<std::pair<std::string,std::uint32_t>> actions()const override{
        if(exchange_.state()!=DepartureState::ReviewOffer||!review_)return {};
        if(review_->decision==HgssReplacement::Blocked)return {};
        if(review_->decision==HgssReplacement::Discard)return {{"Keep rewards",KEY_B},{"Discard and switch",KEY_X}};
        return {{"Accept Pokemon",KEY_A}};
    }
    std::string lcdExitLabel()const override{
        return exchange_.state()==DepartureState::Complete?"Open walker":"Back";
    }
    std::string display()const override{
        switch(exchange_.state()){
        case DepartureState::ReviewOffer:{
            std::string e;auto s=exchange_.offeredSession(e);
            if(s){
                const auto v=s->view();
                return "Receive "+std::string(v.companion.name)+"?\nTrainer: "+std::string(v.trainerName)+
                    "\nRoute: "+std::string(v.route.name)+(!review_||review_->message.empty()?"":"\n"+review_->message);
            }
            return "Invalid Pokemon offer. Disconnect and retry.";
        }
        case DepartureState::Aborted:return "The game device cancelled the departure.";
        case DepartureState::Complete:return "Pokemon received!\nReady for a stroll.";
        case DepartureState::Error:return "Transfer paused. Reconnect on both devices to resume.";
        default:return "Waiting for the game device to finish departure.";
        }
    }
private:
    DepartureExchange exchange_;
    std::string root_;
    std::optional<HgssReplacementReview> review_;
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
bool receiveNativeRemoteWalk(const std::string& root,const LocalProfile& idle,std::string& error,const TrainerLcdPaint& paint){
    const auto selected=inspectNativeRemoteWalker(root,error);
    if(selected==RemoteWalkerState::Registered&&!suspendNativeRemoteRegistration(root,error,true))return true;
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
        if(r.phase==HandoffPhase::WalkerActive&&!prepareProfile(root,r,idle))return false;
        return store.save(r);
    });
    if(store.current()&&!handoff.restore(*store.current())){
        error="Cannot restore the previous wireless handoff.";return true;
    }
    return runNativeReceiveWireless([&](SecureLink& link){
        return std::make_unique<Receiver>(link,handoff,root);
    },paint);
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
    auto offer=current->offer?current->offer:checkpointOffer(root,r,*current,*saved,error);
    if(!offer){error="Cannot verify return checkpoint. Files preserved.";return true;}
    return runNativeWireless(ReceivePurpose::Return,PairSide::Sender,[&](SecureLink& link){
        return std::make_unique<ReturnSender>(link,root,r,*offer);
    });
}
#endif
}
