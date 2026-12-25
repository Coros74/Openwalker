#include "pwx/host/native_departure.hpp"
#include "pwx/host/save_file.hpp"
#include "pwx/hgss/routes.hpp"
#include "pwx/transport/stroll_return.hpp"
#include <cerrno>
#include <sys/stat.h>

namespace pwx::host {
namespace {
using Bytes=std::vector<std::uint8_t>;
using namespace pwx::transport;
Encounter encounter(const HgssCompanion& c){
    Encounter e{static_cast<std::uint16_t>(c.display.species),c.display.name,
        static_cast<std::uint16_t>(c.display.level),static_cast<std::uint16_t>(c.heldItem),
        static_cast<std::uint8_t>(c.display.form),static_cast<std::uint8_t>(c.display.gender)};
    for(unsigned i=0;i<4;++i)e.moves[i]=static_cast<std::uint16_t>(c.moves[i]);
    e.shiny=c.display.shiny;return e;
}
bool sameRoute(RouteData a,RouteData b){
    if(a.name!=b.name||a.itemCount!=b.itemCount)return false;
    for(std::size_t i=0;i<a.itemCount;++i){
        const auto& x=a.items[i];const auto& y=b.items[i];
        if(x.id!=y.id||x.name!=y.name||x.minimumSteps!=y.minimumSteps||x.chance!=y.chance)return false;
    }
    return true;
}
bool sameCreature(const Encounter& a,const Encounter& b){return a.name==b.name&&sameEncounter(a,b);}
bool knownEnglish(const SavePreview& p){return p.language==2&&p.gender<=1;}
std::optional<std::string> privateContextHash(const HgssTransaction& t,const HgssDepartureRecipe& d,std::string_view afterHash){
    if(!d.remote)return std::nullopt;
    const auto& r=*d.remote;
    std::string bytes="OpenWalker HGSS native departure local context v1";
    const auto add=[&](std::string_view s){bytes+=std::to_string(s.size());bytes+=':';bytes.append(s);};
    add(t.id);add(t.sourcePath);add(t.journalRoot);add(afterHash);add(r.sessionSha256);
    add(std::to_string(d.slot.box));add(std::to_string(d.slot.slot));add(std::to_string(d.course));
    add(std::to_string(r.encounterSeed));add(r.noSleep?"1":"0");add(r.uncappedXp?"1":"0");add(r.walkingFriendship?"1":"0");
    return handoffSha256(reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size());
}
bool sameSelection(const WalkSession& session,const SavePreview& preview,const HgssDeparture& staged,
    const HgssDepartureRecipe& recipe){
    if(!recipe.remote||!knownEnglish(preview))return false;
    const auto* route=hgss::course(recipe.course);if(!route)return false;
    auto view=session.view();const auto& c=staged.companion;
    const auto entries=hgss::selectEncounters(*route,recipe.remote->encounterSeed,
        static_cast<std::uint8_t>(c.type1),static_cast<std::uint8_t>(c.type2));
    if(session.catalog()!="hgss"||session.routeId()!=std::to_string(recipe.course)||
       view.trainerName!=preview.trainerName||!view.walkingPokemon||!sameCreature(view.companion,encounter(c))||
       view.friendship!=c.friendship||view.noSleep!=recipe.remote->noSleep||!sameRoute(view.route,route->route()))return false;
    if(session.saveTag()){
        auto tag=makeHgssSaveTag(staged.binding);
        if(!tag||tag->identity!=session.saveTag()->identity||
           tag->departureCounter!=session.saveTag()->departureCounter)return false;
    }
    for(unsigned i=0;i<3;++i)if(!sameCreature(view.encounters[i],entries[i]))return false;
    return true;
}
}
std::optional<WalkSaveTag> makeHgssSaveTag(const HgssWalkBinding& binding){
    constexpr std::string_view domain="OpenWalker HGSS registration v1";
    std::vector<std::uint8_t> bytes(domain.begin(),domain.end());
    bytes.insert(bytes.end(),binding.trainerIdentity.begin(),binding.trainerIdentity.end());
    auto digest=transport::handoffSha256(bytes.data(),bytes.size());
    if(!digest)return {};
    return WalkSaveTag{std::move(*digest),binding.departureCounter};
}
std::optional<NativeDeparture> prepareNativeDeparture(const std::string& sourcePath,const std::string& journalRoot,
    const std::string& backupDirectory,const Bytes& reviewed,const NativeDepartureOptions& options,std::string& error){
    error.clear();
    if(reviewed.size()!=kHgssSaveSize||options.encounterSeed>=86400){error="Invalid reviewed save or encounter seed.";return std::nullopt;}
    auto fresh=readHgssSaveFile(sourcePath,error);
    if(!fresh||*fresh!=reviewed){error="Source changed since review; reopen the game save.";return std::nullopt;}
    fresh.reset();
    auto preview=previewHgss(reviewed.data(),reviewed.size(),error);
    if(!preview||!knownEnglish(*preview)){error="Native remote walks currently support English HGSS saves only.";return std::nullopt;}
    auto staged=stageHgssDeparture(reviewed.data(),reviewed.size(),options.selected,options.course,error);
    if(!staged)return std::nullopt;
    const auto* course=hgss::course(options.course);
    if(!course){error="Invalid selected route.";return std::nullopt;}
    auto id=newHandoffWalkId(),hash=handoffSha256(staged->image.data(),staged->image.size());
    if(!id||!hash){error="Cannot generate the secure departure identity.";return std::nullopt;}
    const auto& c=staged->companion;
    auto entries=hgss::selectEncounters(*course,options.encounterSeed,static_cast<std::uint8_t>(c.type1),static_cast<std::uint8_t>(c.type2));
    auto routeArt=options.routeArt;
    if(!routeArt.pixels&&!routeArt.width&&!routeArt.height&&!routeArt.count)routeArt=placeholderBackground(course->backgroundId);
    auto document=makeSelectedSessionJson("hgss",std::to_string(options.course),preview->trainerName,encounter(c),
        static_cast<std::uint8_t>(c.friendship),course->route(),entries,routeArt,&options.creatureArt);
    if(document.empty()||!appendSessionTrainerRecords(document,snapshotHgssTrainerRecords(reviewed.data(),reviewed.size()))){error="Invalid selected session, trainer records or supplied artwork.";return std::nullopt;}
    document.insert(document.size()-1,",\"transfer\":{\"schema\":1,\"walk_id\":\""+*id+"\",\"departure_sha256\":\""+*hash+"\"}");
    auto tag=makeHgssSaveTag(staged->binding);
    if(!tag||!appendWalkSaveTag(document,*tag)){error="Could not set save registration tag.";return {};}
    if(options.noSleep)document.insert(document.size()-1,",\"walk_rules\":{\"schema\":1,\"no_sleep\":true}");
    auto session=parseWalkSession(document,error);
    auto documentHash=handoffSha256(reinterpret_cast<const std::uint8_t*>(document.data()),document.size());
    HgssDepartureRecipe recipe{options.selected,options.course,HgssRemoteDepartureContext{
        options.encounterSeed,options.noSleep,options.uncappedXp,options.walkingFriendship,documentHash.value_or("")}};
    if(!session||!documentHash||!sameSelection(*session,*preview,*staged,recipe)){
        error="Portable session does not match the native selection.";return std::nullopt;
    }
    HgssTransaction tx{*id,sourcePath,journalRoot};
    auto contextHash=privateContextHash(tx,recipe,*hash);
    if(!contextHash){error="Cannot bind private native departure context.";return std::nullopt;}
    if(!prepareHgssTransaction(tx,backupDirectory,reviewed,recipe,error))return std::nullopt;
    error.clear();
    return NativeDeparture{std::move(tx),std::move(document),*hash,*contextHash,staged->binding,*recipe.remote};
}
namespace {
std::string recoveryId(const std::string& id){
    if(id.size()!=32||id.find_first_not_of("0123456789abcdef")!=std::string::npos||
       id.find_first_not_of('0')==std::string::npos)return {};
    return id+"7265636f76657279"; // distinct from walk and return IDs
}
bool possiblyExists(const std::string& path){
    struct stat info{};
    return stat(path.c_str(),&info)==0||errno!=ENOENT;
}
std::optional<HgssWalkBinding> recoveryBinding(const HandoffRecord& walk,const std::string& root,
    const std::string& history,std::string& error){
    const auto& id=walk.offer.walkId;
    if(recoveryId(id).empty()||walk.hostContextHash.empty()||
       (walk.phase!=HandoffPhase::HostCommitIntent&&walk.phase!=HandoffPhase::HostCommitted&&
        walk.phase!=HandoffPhase::HostDone)){
        error="No committed departure can be recovered.";return {};
    }
    const auto original=readHgssTransactionIdentity(root,id,error);
    if(!original||!hasHgssCommitReceipt(*original)){error="The departure was not verified as committed.";return {};}
    const auto prepared=inspectHgssDepartureJournal(*original,error);
    const auto doc=transport::handoffSha256(reinterpret_cast<const std::uint8_t*>(walk.offer.document.data()),
        walk.offer.document.size());
    if(!prepared||!prepared->recipe.remote||!doc||*doc!=prepared->recipe.remote->sessionSha256||
        privateContextHash(*original,prepared->recipe,walk.offer.departureHash)!=walk.hostContextHash){
        error="The departure does not match its verified save journal.";return {};
    }
    const auto intervals=ReturnFileHistory(history,PairSide::Sender).inspect(walk,error);
    const auto returned=returnTransactionId(id);
    if(!intervals||!intervals->empty()||!returned||possiblyExists(root+"/"+*returned+"/ready")){
        error="A return was already authorized. Resume that return instead.";return {};
    }
    return prepared->binding;
}
bool sameRecoveryBinding(const HgssWalkBinding& a,const HgssWalkBinding& b){
    return a.trainerIdentity==b.trainerIdentity&&a.originalPk4==b.originalPk4&&
        a.original.box==b.original.box&&a.original.slot==b.original.slot&&a.course==b.course&&
        a.priorState==b.priorState&&a.priorBox==b.priorBox&&a.priorCourse==b.priorCourse&&
        a.departureCounter==b.departureCounter;
}
}
NativeRecoveryState nativeRecoveryState(const std::string& root,const std::string& walkId){
    const auto id=recoveryId(walkId);
    if(id.empty()||!possiblyExists(root+"/"+id+"/ready"))return NativeRecoveryState::None;
    std::string error;
    auto tx=readHgssTransactionIdentity(root,id,error);
    return tx&&hasHgssCommitReceipt(*tx)?NativeRecoveryState::Complete:NativeRecoveryState::Pending;
}
bool mayRecoverNativeWalk(const HandoffRecord& walk,const std::string& root,const std::string& history,std::string& error){
    return nativeRecoveryState(root,walk.offer.walkId)!=NativeRecoveryState::Complete&&
        recoveryBinding(walk,root,history,error).has_value();
}
HgssPublication recoverNativeWalk(const HandoffRecord& walk,const std::string& root,const std::string& history,
    const std::string& backups,const std::string& selected,const Bytes* review,
    std::string& error,const HgssWriteObserver& observe){
    auto binding=recoveryBinding(walk,root,history,error);
    if(!binding)return HgssPublication::Rejected;
    const auto id=recoveryId(walk.offer.walkId);
    const auto state=nativeRecoveryState(root,walk.offer.walkId);
    std::optional<HgssTransaction> tx;
    if(state==NativeRecoveryState::None){
        if(!review||selected.empty()){error="Choose a matching game save before recovery.";return HgssPublication::Rejected;}
        HgssTransaction newTx{id,selected,root};
        if(!prepareHgssTransaction(newTx,backups,*review,HgssRecoveryRecipe{*binding},error))
            return HgssPublication::Rejected;
        tx=std::move(newTx);
    }else{
        tx=readHgssTransactionIdentity(root,id,error);
        if(!tx)return HgssPublication::Rejected;
        if(review&&tx->sourcePath!=selected){error="Resume against the original recovery save.";return HgssPublication::Rejected;}
    }
    return publishHgssTransaction(*tx,error,observe,[&](const HgssRecipe& recipe,const Bytes&,const Bytes&){
        const auto* recall=std::get_if<HgssRecoveryRecipe>(&recipe);
        return recall&&sameRecoveryBinding(recall->binding,*binding);
    });
}
bool retireNativeDraft(const HandoffRecord& walk,const std::string& journalRoot,std::string& error){
    if(walk.phase!=HandoffPhase::HostOffered||walk.hostContextHash.empty()){
        error="This departure may already have been accepted. Resume it.";return false;
    }
    const auto tx=readHgssTransactionIdentity(journalRoot,walk.offer.walkId,error);
    if(!tx)return false;
    const auto prepared=inspectHgssDepartureJournal(*tx,error);
    const auto doc=handoffSha256(reinterpret_cast<const std::uint8_t*>(walk.offer.document.data()),walk.offer.document.size());
    if(!prepared||!prepared->recipe.remote||!doc||*doc!=prepared->recipe.remote->sessionSha256||
        privateContextHash(*tx,prepared->recipe,walk.offer.departureHash)!=walk.hostContextHash){
        error="The draft does not match its verified source journal.";return false;
    }
    return retireHgssDraft(*tx,error);
}
HgssPublication commitNativeDeparture(HandoffFileStore& store,const std::string& journalRoot,
    const std::string& walkId,const std::string& departureHash,std::string& error,const HgssWriteObserver& observer){
    error.clear();
    if(nativeRecoveryState(journalRoot,walkId)!=NativeRecoveryState::None){
        error="This walk was retired for Pokémon recovery.";return HgssPublication::Rejected;
    }
    if(store.load()!=HandoffStoreStatus::Ready||!store.current()||
       store.current()->phase!=HandoffPhase::HostCommitIntent||
       store.current()->offer.walkId!=walkId||store.current()->offer.departureHash!=departureHash||store.current()->hostContextHash.empty()){
        error="No matching durable host commit intent.";return HgssPublication::Rejected;
    }
    const auto& offer=store.current()->offer;
    auto session=parseWalkSession(offer.document,error);
    auto sessionHash=handoffSha256(reinterpret_cast<const std::uint8_t*>(offer.document.data()),offer.document.size());
    if(!session||!sessionHash||!session->transfer()||session->transfer()->walkId!=walkId||
       session->transfer()->departureHash!=departureHash){error="Invalid durable session binding.";return HgssPublication::Rejected;}
    const auto tx=readHgssTransactionIdentity(journalRoot,walkId,error);
    if(!tx)return HgssPublication::Rejected;
    const HgssPublishGuard guard=[&](const HgssRecipe& recipe,const Bytes& before,const Bytes& after){
        const auto* d=std::get_if<HgssDepartureRecipe>(&recipe);
        if(!d||!d->remote||d->remote->sessionSha256!=*sessionHash||
           handoffSha256(after.data(),after.size())!=departureHash||
           privateContextHash(*tx,*d,departureHash)!=store.current()->hostContextHash)return false;
        std::string why;
        auto preview=previewHgss(before.data(),before.size(),why);
        auto staged=stageHgssDeparture(before.data(),before.size(),d->slot,d->course,why);
        return preview&&staged&&staged->image==after&&sameSelection(*session,*preview,*staged,*d);
    };
    return publishHgssTransaction(*tx,error,observer,guard);
}
}
