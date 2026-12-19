#include "pwx/host/native_return.hpp"
#include "pwx/host/native_departure.hpp"

namespace pwx::host {
namespace {
using transport::HandoffRecord;
using transport::ReturnMessage;
struct Context {
    std::string id;
    HgssReturnRecipe recipe;
    std::optional<HgssCarryParcel> carry{};
    std::optional<WalkSaveTag> tag{};
    std::vector<std::uint8_t> wire{};
    HgssRecipe operation() const{
        return carry?HgssRecipe{HgssPortableReturnRecipe{recipe,*tag,wire}}:HgssRecipe{recipe};
    }
    std::optional<HgssReturn> stage(const std::vector<std::uint8_t>& bytes,std::string& error) const{
        if(carry){
            auto r=recipe.rewards;
            r.trainerCards=decodeHgssCarrySupplement(wire)->occupiedCards;
            return stageHgssPortableReturn(bytes.data(),bytes.size(),recipe.binding,r,*carry,*tag,error);
        }
        return stageHgssReturn(bytes.data(),bytes.size(),recipe.binding,recipe.rewards,error);
    }
};
std::optional<Context> context(const HandoffRecord& host,const ReturnMessage& offer,
                               const std::string& root,std::string& error){
    if(nativeRecoveryState(root,offer.walkId)!=NativeRecoveryState::None){
        error="This walk was retired for Pokémon recovery.";return {};
    }
    if(!transport::verifyReturnOffer(host,offer)||host.hostContextHash.empty()){
        error="Wrong return identity or authentication.";return {};
    }
    const auto t=readHgssTransactionIdentity(root,offer.walkId,error);
    if(!t)return {};
    const auto departure=inspectHgssDepartureJournal(*t,error);
    if(!departure||!departure->recipe.remote){error="Missing original remote departure.";return {};}
    auto& options=*departure->recipe.remote;
    const auto sessionHash=transport::handoffSha256(
        reinterpret_cast<const std::uint8_t*>(host.offer.document.data()),host.offer.document.size());
    if(!sessionHash||*sessionHash!=options.sessionSha256){error="Departure session differs.";return {};}
    auto id=transport::returnTransactionId(offer.walkId);
    if(!id||*id==offer.walkId){error="Return transaction identity failed.";return {};}
    Context c{*id,{departure->binding,{}}};
    auto& r=c.recipe.rewards;
    r.steps=offer.results.steps;r.watts=offer.results.watts;r.items=offer.results.items;
    r.friendGifts=offer.results.friendGifts;r.captures=offer.results.captures;
    if(isHgssCarrySupplement(offer.results.supplement)){
        auto payload=decodeHgssCarrySupplement(offer.results.supplement);
        auto session=parseWalkSession(host.offer.document,error);
        auto key=makeHgssSaveTag(departure->binding);
        if(!payload||!session||!session->saveTag()||!key||
            session->saveTag()->identity!=key->identity||session->saveTag()->departureCounter!=key->departureCounter||
            payload->parcel.previous.identity!=key->identity){
            error="Unclaimed rewards do not belong to this save.";return {};
        }
        c.carry=std::move(payload->parcel);c.tag=std::move(key);c.wire=offer.results.supplement;
    }else r.trainerCards=decodeHgssTrainerCards(offer.results.supplement);
    r.uncappedXp=options.uncappedXp;r.encounterSeed=options.encounterSeed;
    for(std::size_t i=0;i<r.captures.size();++i)
        r.natureStarts[i]=(unsigned(offer.proof[2*i])*256+offer.proof[2*i+1])%24;
    if(options.walkingFriendship){
        // Stable per-walk stream, so retries and increased step totals keep
        // earlier rolls. Entropy is fixed before the walker begins walking.
        unsigned rolls=0;
        std::vector<std::uint8_t> seed(host.secret.begin(),host.secret.end());
        seed.push_back(0);seed.push_back(0);
        const unsigned trials=r.steps/128;
        for(unsigned block=0;block<(trials+255)/256;++block){
            seed[32]=static_cast<std::uint8_t>(block>>8);
            seed[33]=static_cast<std::uint8_t>(block);
            auto digest=transport::handoffSha256(seed.data(),seed.size());
            if(!digest){error="Could not derive walking friendship.";return {};}
            constexpr std::string_view alphabet="0123456789abcdef";
            for(unsigned j=0;j<256&&block*256+j<trials;++j)
                rolls+=((alphabet.find((*digest)[j/4])>>(j%4))&1)==0;
        }
        r.friendshipRolls=rolls;
    }
    return c;
}
struct EmptyContext {
    std::string id;
    HgssEmptyReturnRecipe recipe;
};
std::optional<EmptyContext> emptyContext(const HandoffRecord& host,const ReturnMessage& previous,
    const ReturnMessage& offer,const std::string& root,std::string& error){
    if(nativeRecoveryState(root,offer.walkId)!=NativeRecoveryState::None){
        error="This walk was retired for Pokémon recovery.";return {};
    }
    if(!transport::verifyEmptyReturnOffer(host,previous,offer)||host.hostContextHash.empty()){
        error="Wrong empty return registration or authentication.";return {};
    }
    const auto priorId=transport::returnTransactionId(offer.walkId,previous.emptySequence);
    if(!priorId){error="Invalid predecessor identity.";return {};}
    const auto prior=readHgssTransactionIdentity(root,*priorId,error);
    if(!prior||!hasHgssCommitReceipt(*prior)){error="Preceding return has not committed.";return {};}
    const auto t=readHgssTransactionIdentity(root,offer.walkId,error);
    if(!t)return {};
    const auto departure=inspectHgssDepartureJournal(*t,error);
    if(!departure||!departure->recipe.remote){error="Missing original registered departure.";return {};}
    const auto& options=*departure->recipe.remote;
    const auto sessionHash=transport::handoffSha256(
        reinterpret_cast<const std::uint8_t*>(host.offer.document.data()),host.offer.document.size());
    if(!sessionHash||*sessionHash!=options.sessionSha256){error="Registration session differs.";return {};}
    auto id=transport::returnTransactionId(offer.walkId,offer.emptySequence);
    if(!id||*id==offer.walkId||*id==*priorId){error="Empty return transaction identity failed.";return {};}
    EmptyContext c{*id,{departure->binding,{}}};
    auto& e=c.recipe.rewards;auto& r=e.rewards;
    r.steps=offer.results.steps;r.watts=offer.results.watts;r.items=offer.results.items;
    r.friendGifts=offer.results.friendGifts;r.captures=offer.results.captures;
    r.trainerCards=decodeHgssTrainerCards(offer.results.supplement);
    r.encounterSeed=options.encounterSeed;
    e.joined=offer.results.joined;
    for(std::size_t i=0;i<r.captures.size();++i)
        r.natureStarts[i]=(unsigned(offer.proof[2*i])*256+offer.proof[2*i+1])%24;
    e.joiningNatureStart=(unsigned(offer.proof[6])*256+offer.proof[7])%24;
    std::uint32_t seed=0;for(std::size_t i=8;i<12;++i)seed=(seed<<8)|offer.proof[i];
    e.captureSeed=seed%86400;
    return c;
}
bool sameBinding(const HgssWalkBinding& a,const HgssWalkBinding& b){
    return a.trainerIdentity==b.trainerIdentity&&a.originalPk4==b.originalPk4&&
        a.original.box==b.original.box&&a.original.slot==b.original.slot&&a.course==b.course&&
        a.priorState==b.priorState&&a.priorBox==b.priorBox&&a.priorCourse==b.priorCourse&&
        a.departureCounter==b.departureCounter;
}
bool sameRewards(const HgssRewards& a,const HgssRewards& b){
    return a.steps==b.steps&&a.watts==b.watts&&a.items==b.items&&a.friendGifts==b.friendGifts&&
        a.captures==b.captures&&a.uncappedXp==b.uncappedXp&&a.friendshipRolls==b.friendshipRolls&&
        a.encounterSeed==b.encounterSeed&&a.natureStarts==b.natureStarts&&a.trainerCards==b.trainerCards;
}
}
std::optional<NativeReturnReview> reviewNativeReturn(const HandoffRecord& host,
    const ReturnMessage& offer,const std::string& root,const std::string& path,
    const std::vector<std::uint8_t>& bytes,NativeReturnDate date,std::string& error){
    auto c=context(host,offer,root,error);if(!c)return {};
    auto& r=c->recipe.rewards;r.year=date.year;r.month=date.month;r.day=date.day;
    auto result=c->stage(bytes,error);
    if(!result)return {};
    return NativeReturnReview{path,bytes,std::move(*result),date};
}
std::optional<ReturnMessage> commitNativeReturn(const HandoffRecord& host,
    const ReturnMessage& offer,const std::string& root,const std::string& backup,
    const NativeReturnReview* review,std::string& error,const HgssWriteObserver& observe){
    auto c=context(host,offer,root,error);if(!c)return {};
    return transport::makeReturnReceipt(host,offer,[&](const ReturnMessage&){
        auto t=readHgssTransactionIdentity(root,c->id,error);
        if(!t){
            if(!review)return false;
            auto& r=c->recipe.rewards;
            r.year=review->date.year;r.month=review->date.month;r.day=review->date.day;
            auto exact=c->stage(review->reviewedBytes,error);
            if(!exact||exact->image!=review->summary.image){error="Return review differs from authenticated rewards.";return false;}
            HgssTransaction created{c->id,review->sourcePath,root};
            if(!prepareHgssTransaction(created,backup,review->reviewedBytes,c->operation(),error))return false;
            t=std::move(created);
        }
        const auto published=publishHgssTransaction(*t,error,observe,[&](const HgssRecipe& recipe,const auto&,const auto&){
            const auto* returned=std::get_if<HgssReturnRecipe>(&recipe);
            if(c->carry){
                const auto* p=std::get_if<HgssPortableReturnRecipe>(&recipe);
                if(!p||p->supplement!=c->wire||p->tag.identity!=c->tag->identity||
                   p->tag.departureCounter!=c->tag->departureCounter)return false;
                returned=&p->occupied;
            }
            return returned&&sameBinding(returned->binding,c->recipe.binding)&&sameRewards(returned->rewards,c->recipe.rewards);
        });
        return published==HgssPublication::Committed||published==HgssPublication::AlreadyCommitted;
    });
}
std::optional<NativeReturnReview> reviewNativeEmptyReturn(const HandoffRecord& host,
    const ReturnMessage& previous,const ReturnMessage& offer,const std::string& root,const std::string& path,
    const std::vector<std::uint8_t>& bytes,NativeReturnDate date,std::string& error){
    auto c=emptyContext(host,previous,offer,root,error);if(!c)return {};
    auto& r=c->recipe.rewards.rewards;r.year=date.year;r.month=date.month;r.day=date.day;
    auto result=stageHgssEmptyReturn(bytes.data(),bytes.size(),c->recipe.priorBinding,c->recipe.rewards,error);
    if(!result)return {};
    return NativeReturnReview{path,bytes,std::move(*result),date};
}
std::optional<ReturnMessage> commitNativeEmptyReturn(const HandoffRecord& host,
    const ReturnMessage& previous,const ReturnMessage& offer,const std::string& root,
    const std::string& backup,const NativeReturnReview* review,std::string& error,const HgssWriteObserver& observe){
    auto c=emptyContext(host,previous,offer,root,error);if(!c)return {};
    return transport::makeEmptyReturnReceipt(host,previous,offer,[&](const ReturnMessage&){
        auto t=readHgssTransactionIdentity(root,c->id,error);
        if(!t){
            if(!review)return false;
            auto& r=c->recipe.rewards.rewards;r.year=review->date.year;r.month=review->date.month;r.day=review->date.day;
            auto exact=stageHgssEmptyReturn(review->reviewedBytes.data(),review->reviewedBytes.size(),
                c->recipe.priorBinding,c->recipe.rewards,error);
            if(!exact||exact->image!=review->summary.image){error="Empty return review differs from authenticated rewards.";return false;}
            HgssTransaction created{c->id,review->sourcePath,root};
            if(!prepareHgssTransaction(created,backup,review->reviewedBytes,c->recipe,error))return false;
            t=std::move(created);
        }
        const auto published=publishHgssTransaction(*t,error,observe,[&](const HgssRecipe& recipe,const auto&,const auto&){
            const auto* accepted=std::get_if<HgssEmptyReturnRecipe>(&recipe);
            const auto& expected=c->recipe.rewards;
            return accepted&&sameBinding(accepted->priorBinding,c->recipe.priorBinding)&&
                sameRewards(accepted->rewards.rewards,expected.rewards)&&accepted->rewards.joined==expected.joined&&
                accepted->rewards.joiningNatureStart==expected.joiningNatureStart&&accepted->rewards.captureSeed==expected.captureSeed;
        });
        return published==HgssPublication::Committed||published==HgssPublication::AlreadyCommitted;
    });
}

}
