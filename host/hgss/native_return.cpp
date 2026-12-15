#include "pwx/host/native_return.hpp"

namespace pwx::host {
namespace {
using transport::HandoffRecord;
using transport::ReturnMessage;
struct Context {
    std::string id;
    HgssReturnRecipe recipe;
};
std::optional<Context> context(const HandoffRecord& host,const ReturnMessage& offer,
                               const std::string& root,std::string& error){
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
    auto resultId=std::string("OpenWalker/Return/v1/")+offer.walkId;
    auto id=transport::handoffSha256(reinterpret_cast<const std::uint8_t*>(resultId.data()),resultId.size());
    if(!id||*id==offer.walkId){error="Return transaction identity failed.";return {};}
    Context c{*id,{departure->binding,{}}};
    auto& r=c.recipe.rewards;
    r.steps=offer.results.steps;r.watts=offer.results.watts;r.items=offer.results.items;
    r.friendGifts=offer.results.friendGifts;r.captures=offer.results.captures;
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
bool sameBinding(const HgssWalkBinding& a,const HgssWalkBinding& b){
    return a.trainerIdentity==b.trainerIdentity&&a.originalPk4==b.originalPk4&&
        a.original.box==b.original.box&&a.original.slot==b.original.slot&&a.course==b.course&&
        a.priorState==b.priorState&&a.priorBox==b.priorBox&&a.priorCourse==b.priorCourse&&
        a.departureCounter==b.departureCounter;
}
bool sameRewards(const HgssRewards& a,const HgssRewards& b){
    return a.steps==b.steps&&a.watts==b.watts&&a.items==b.items&&a.friendGifts==b.friendGifts&&
        a.captures==b.captures&&a.uncappedXp==b.uncappedXp&&a.friendshipRolls==b.friendshipRolls&&
        a.encounterSeed==b.encounterSeed&&a.natureStarts==b.natureStarts;
}
}
std::optional<NativeReturnReview> reviewNativeReturn(const HandoffRecord& host,
    const ReturnMessage& offer,const std::string& root,const std::string& path,
    const std::vector<std::uint8_t>& bytes,NativeReturnDate date,std::string& error){
    auto c=context(host,offer,root,error);if(!c)return {};
    auto& r=c->recipe.rewards;r.year=date.year;r.month=date.month;r.day=date.day;
    auto result=stageHgssReturn(bytes.data(),bytes.size(),c->recipe.binding,r,error);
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
            auto exact=stageHgssReturn(review->reviewedBytes.data(),review->reviewedBytes.size(),c->recipe.binding,r,error);
            if(!exact||exact->image!=review->summary.image){error="Return review differs from authenticated rewards.";return false;}
            HgssTransaction created{c->id,review->sourcePath,root};
            if(!prepareHgssTransaction(created,backup,review->reviewedBytes,c->recipe,error))return false;
            t=std::move(created);
        }
        const auto published=publishHgssTransaction(*t,error,observe,[&](const HgssRecipe& recipe,const auto&,const auto&){
            const auto* returned=std::get_if<HgssReturnRecipe>(&recipe);
            return returned&&sameBinding(returned->binding,c->recipe.binding)&&sameRewards(returned->rewards,c->recipe.rewards);
        });
        return published==HgssPublication::Committed||published==HgssPublication::AlreadyCommitted;
    });
}
}
