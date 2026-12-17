#include "native_save_name.hpp"
#include "native_local.hpp"
#include "pwx/hgss/routes.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pwx::platform {
namespace {
bool ensureDir(const std::string& path){
    if(mkdir(path.c_str(),0700)==0)return true;
    struct stat info{};
    return errno==EEXIST&&stat(path.c_str(),&info)==0&&S_ISDIR(info.st_mode);
}
bool writeNew(const std::string& path,std::string_view bytes){
    int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0)return false;
    std::size_t at=0;
    while(at<bytes.size()){
        const auto n=write(fd,bytes.data()+at,bytes.size()-at);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)break;
        at+=static_cast<std::size_t>(n);
    }
    const bool complete=at==bytes.size()&&fsync(fd)==0;
    return close(fd)==0&&complete;
}
std::optional<std::string> readPrivate(const std::string& path){
    auto* stream=std::fopen(path.c_str(),"rb");
    if(!stream)return std::nullopt;
    std::string bytes;
    char chunk[4096];
    std::size_t n=0;
    while((n=std::fread(chunk,1,sizeof(chunk),stream))&&bytes.size()+n<=kMaxSessionBytes)bytes.append(chunk,n);
    const bool ok=!n&&std::feof(stream)&&!std::ferror(stream);
    std::fclose(stream);if(!ok)return std::nullopt;
    return bytes;
}
bool committed(host::HgssPublication p){return p==host::HgssPublication::Committed||p==host::HgssPublication::AlreadyCommitted;}
host::HgssRewards rewards(const WalkerCheckpoint& c,host::HgssRewards r,LocalWalkRules rules){
    r.steps=c.walk.totalSteps;r.watts=c.walk.watts;
    r.uncappedXp=rules.uncappedXp;
    r.friendshipRolls.reset();
    if(rules.walkingFriendship){
        // Fixed per-walk seeds keep preview, commit and retries identical.
        // Mix each trial index independently so longer walks retain earlier rolls.
        unsigned rolls=0;
        for(unsigned i=0;i<r.steps/128;++i){
            auto mixed=r.encounterSeed+0x9e3779b9u*(i+1);
            mixed=(mixed^(mixed>>16))*0x85ebca6bu;
            mixed=(mixed^(mixed>>13))*0xc2b2ae35u;
            rolls+=(mixed^(mixed>>16))&1u;
        }
        r.friendshipRolls=rolls;
    }
    for(auto item:c.items)if(item)r.items.push_back(item);
    r.trainerCards=host::pendingHgssTrainerCards(c.peer);
    for(auto item:c.peer.gifts)if(item)r.friendGifts.push_back(item);
    for(auto slot:c.captures)if(slot!=kEmptyCapture)r.captures.push_back(slot);
    auto rng=c.rng;
    for(auto& nature:r.natureStarts){
        rng=rng*1664525u+1013904223u;
        nature=(rng>>16)%24;
    }
    return r;
}
host::HgssEmptyRewards emptyRewards(const WalkerCheckpoint& c,host::HgssRewards details,std::uint32_t seq){
    host::HgssEmptyRewards r{};
    r.rewards=rewards(c,std::move(details),{});
    r.joined=c.companion.generated;
    const auto mix=c.rng^((seq+1u)*0x9e3779b9u);
    r.joiningNatureStart=(mix>>16)%24;
    r.captureSeed=(mix*1664525u+1013904223u)%86400;
    return r;
}
bool sameBinding(const host::HgssWalkBinding& a,const host::HgssWalkBinding& b){
    return a.trainerIdentity==b.trainerIdentity&&a.originalPk4==b.originalPk4&&
        a.original.box==b.original.box&&a.original.slot==b.original.slot&&a.course==b.course&&
        a.priorState==b.priorState&&a.priorBox==b.priorBox&&a.priorCourse==b.priorCourse&&
        a.departureCounter==b.departureCounter;
}
bool sameEmpty(const host::HgssEmptyRewards& a,const host::HgssEmptyRewards& b){
    const auto& x=a.rewards;const auto& y=b.rewards;
    return a.joined==b.joined&&a.joiningNatureStart==b.joiningNatureStart&&a.captureSeed==b.captureSeed&&
        x.steps==y.steps&&x.watts==y.watts&&x.items==y.items&&x.friendGifts==y.friendGifts&&
        x.captures==y.captures&&x.uncappedXp==y.uncappedXp&&x.friendshipRolls==y.friendshipRolls&&
        x.encounterSeed==y.encounterSeed&&x.natureStarts==y.natureStarts&&x.trainerCards==y.trainerCards;
}
bool sameMove(const std::string& from,const std::string& to){
    return !profileFilePresent(to)&&std::rename(from.c_str(),to.c_str())==0;
}
}
std::string NativeLocal::returnId(std::uint32_t seq) const{
    if(!seq)return departure_->id+"01";
    char suffix[10]{};std::snprintf(suffix,sizeof(suffix),"e%08x",static_cast<unsigned>(seq));
    return departure_->id+suffix;
}
std::string NativeLocal::profilePath(std::uint32_t seq) const{
    return journal()+"/"+departure_->id+(seq?"/empty-"+std::to_string(seq):"/profile");
}
bool NativeLocal::loadFrom(const std::string& path,std::string& error){
    departure_.reset();sequence_=0;fallbackSelected_=path==fallback();
    if(!profileFilePresent(path))return true;
    auto id=readPrivate(path);
    if(!id||id->size()!=32){error="Local walk control unreadable; saves preserved.";return false;}
    departure_=host::readHgssTransactionIdentity(journal(),*id,error);
    if(!departure_)return false;
    if(!active())return true;
    // Advance only through verified committed transaction receipts; if a
    // power loss occurred before the successor was created, reconstruct it
    // from the exact previously frozen checkpoint, never the live save.
    while(returning()){
        const auto tx=host::readHgssTransactionIdentity(journal(),returnId(),error);
        if(!tx)return false;
        if(!host::hasHgssCommitReceipt(*tx))break;
        if(!advance(error))return false;
    }
    return true;
}
bool NativeLocal::read(std::string& error){
    error.clear();
    if(!loadFrom(profileFilePresent(control())?control():fallback(),error))return false;
    if(departure_&&!fallbackSelected_&&active()&&profileFilePresent(fallback()))
        return retireFallback(error);
    return true;
}
bool NativeLocal::active() const{return departure_&&host::hasHgssCommitReceipt(*departure_);}
bool NativeLocal::returning() const{return departure_&&profileFilePresent(returnDir()+"/ready");}
std::string NativeLocal::profilePath() const{return profilePath(sequence_);}
std::unique_ptr<WalkSession> NativeLocal::session(std::string& error) const{
    auto doc=readPrivate(profilePath()+".session.json");
    if(!doc){error="Local walk package unreadable; saves preserved.";return {};}
    auto result=parseWalkSession(*doc,error,true);
    if(!result||result->view().walkingPokemon==registered()||result->transfer())return {};
    LocalProfile profile;
    ProfileStore profileStore(profilePath());
    if(profileStore.load(profile)!=LoadProfile::Loaded||profile.sessionFingerprint!=result->fingerprint()){
        error="Local walk package differs from its checkpoint; saves preserved.";return {};
    }
    return result;
}
bool NativeLocal::advance(std::string& error){
    if(sequence_==UINT32_MAX){error="Empty interval count exhausted.";return false;}
    auto package=session(error);LocalProfile previous;
    ProfileStore old(profilePath());
    if(!package||old.load(previous)!=LoadProfile::Loaded)return false;
    if(!retainEmptySuccessor(profilePath(),*package,previous,profilePath(sequence_+1),error))return false;
    ++sequence_;
    return true;
}
bool NativeLocal::cleanRegistered() const{
    if(!registered()||!active()||returning())return false;
    std::string error;auto package=session(error);LocalProfile current;
    ProfileStore store(profilePath());
    return package&&store.load(current)==LoadProfile::Loaded&&cleanEmptyInterval(*package,current);
}
bool NativeLocal::suspendRegistration(std::string& error){
    if(!busy())return true;
    if(!cleanRegistered()){error="Return the current walk rewards before selecting another Pokemon.";return false;}
    if(fallbackSelected_)return true;
    if(!sameMove(control(),fallback())){error="Cannot preserve the last local registration.";return false;}
    fallbackSelected_=true;return true;
}
bool NativeLocal::retireFallback(std::string& error){
    if(!profileFilePresent(fallback()))return true;
    NativeLocal prior(root_);
    if(!prior.loadFrom(fallback(),error)||!prior.cleanRegistered()){
        if(error.empty())error="Previous local registration still has rewards.";return false;
    }
    const auto target=journal()+"/"+prior.departure_->id+"/superseded";
    if(!sameMove(fallback(),target)){error="Cannot archive prior local registration.";return false;}
    if(fallbackSelected_){departure_.reset();sequence_=0;fallbackSelected_=false;}
    return true;
}
bool NativeLocal::depart(const std::string& path,const std::vector<std::uint8_t>& bytes,host::BoxSlot selected,
    unsigned courseId,std::uint32_t seed,std::uint64_t nonce,const LocalProfile& previous,
    const std::function<void(const Encounter&,const SessionEncounters&,unsigned,SelectedSessionArt&,SpriteView&)>& loadArt,
    std::string& error,const LocalWalkRules& rules){
    if(busy()&&!cleanRegistered()){error="A local walk is already pending.";return false;}
    if(!nativeSaveSlot(path)){error="Choose a .sav or numbered .sav file.";return false;}
    auto preview=host::previewHgss(bytes.data(),bytes.size(),error);
    if(!preview)return false;
    if(preview->language!=2){error="Only English HGSS saves are supported.";return false;}
    auto stage=host::stageHgssDeparture(bytes.data(),bytes.size(),selected,courseId,error);
    const auto* course=hgss::course(courseId);
    if(!stage||!course)return false;
    const auto& c=stage->companion;
    Encounter mon{static_cast<std::uint16_t>(c.display.species),c.display.name,
        static_cast<std::uint16_t>(c.display.level),static_cast<std::uint16_t>(c.heldItem),
        static_cast<std::uint8_t>(c.display.form),static_cast<std::uint8_t>(c.display.gender)};
    mon.shiny=c.display.shiny;
    for(unsigned i=0;i<4;++i)mon.moves[i]=static_cast<std::uint16_t>(c.moves[i]);
    const auto picks=hgss::selectEncounters(*course,seed,c.type1,c.type2);
    SelectedSessionArt sprites{};
    SpriteView route=placeholderBackground(course->backgroundId);
    if(loadArt)loadArt(mon,picks,course->backgroundId,sprites,route);
    auto doc=makeSelectedSessionJson("hgss",std::to_string(courseId),preview->trainerName,mon,
        static_cast<std::uint8_t>(c.friendship),course->route(),picks,route,&sprites);
    if(doc.empty()||!appendSessionTrainerRecords(doc,host::snapshotHgssTrainerRecords(bytes.data(),bytes.size()))){error="Invalid local trainer snapshot.";return false;}
    if(rules.noSleep||rules.uncappedXp||rules.walkingFriendship){
        const auto jsonBool=[](bool flag){return flag?"true":"false";};
        doc.insert(doc.size()-1,std::string(",\"local_walk_rules\":{\"schema\":1,\"no_sleep\":")+
            jsonBool(rules.noSleep)+",\"uncapped_xp\":"+jsonBool(rules.uncappedXp)+
            ",\"walking_friendship\":"+jsonBool(rules.walkingFriendship)+"}");
    }
    auto parsed=parseWalkSession(doc,error,true);
    if(!parsed)return false;
    if(!ensureDir(journal())){error="Cannot create local transaction folder.";return false;}
    char id[33]{};
    std::snprintf(id,sizeof(id),"%016llx%016llx",static_cast<unsigned long long>(std::time(nullptr)),
        static_cast<unsigned long long>(nonce));
    host::HgssTransaction tx{id,path,journal()};
    if(!host::prepareHgssTransaction(tx,root_+"/backup",bytes,host::HgssDepartureRecipe{selected,courseId},error))
        return false;
    const auto profile=journal()+"/"+id+"/profile";
    if(!writeNew(profile+".session.json",doc)||readPrivate(profile+".session.json")!=doc){
        error="Cannot retain the walk package.";return false;
    }
    LocalProfile starting;
    starting.sessionFingerprint=parsed->fingerprint();starting.seed=seed;
    starting.courseId=static_cast<std::uint8_t>(courseId);
    starting.walker.settings=previous.walker.settings;starting.systemSteps=previous.systemSteps;
    starting.walker.rng=previous.walker.rng;
    starting.walker.walkingPokemon=true;
    ProfileStore store(profile);
    if(store.load(starting)!=LoadProfile::Missing||!store.save(starting)){
        error="Cannot save the initial checkpoint.";return false;
    }
    if(!suspendRegistration(error))return false;
    if(!writeNew(control(),id)||readPrivate(control())!=id){
        error="Cannot safely record the pending walk.";return false;
    }
    departure_=std::move(tx);sequence_=0;fallbackSelected_=false;
    return resume(error);
}
bool NativeLocal::resume(std::string& error,const host::HgssWriteObserver& observer){
    if(!departure_){error="No local transfer to resume.";return false;}
    if(returning()){
        auto tx=host::readHgssTransactionIdentity(journal(),returnId(),error);
        if(!tx)return false;
        host::HgssPublishGuard guard;
        if(registered()){
            auto d=host::inspectHgssDepartureJournal(*departure_,error);
            LocalProfile saved;ProfileStore store(profilePath());
            auto package=session(error);
            if(!d||!package||store.load(saved)!=LoadProfile::Loaded||
               !emptyWalkReturnData(*package,saved.walker,saved.sessionFingerprint,error))return false;
            host::HgssRewards details;details.encounterSeed=saved.seed;
            const auto expected=emptyRewards(saved.walker,details,sequence_);
            guard=[binding=d->binding,expected](const auto& recipe,const auto&,const auto&){
                const auto* returned=std::get_if<host::HgssEmptyReturnRecipe>(&recipe);
                return returned&&sameBinding(returned->priorBinding,binding)&&sameEmpty(returned->rewards,expected);
            };
        }
        if(!committed(host::publishHgssTransaction(*tx,error,observer,guard)))return false;
        return advance(error);
    }
    if(!session(error))return false;
    if(!active()&&!committed(host::publishHgssTransaction(*departure_,error,observer)))return false;
    return fallbackSelected_||retireFallback(error);
}
std::optional<host::HgssReturn> NativeLocal::previewReturn(const std::vector<std::uint8_t>& bytes,
    const WalkerCheckpoint& checkpoint,const host::HgssRewards& details,std::string& error) const{
    if(!active()||returning()){error="No eligible active local walk.";return std::nullopt;}
    auto d=host::inspectHgssDepartureJournal(*departure_,error);
    if(!d)return std::nullopt;
    auto package=session(error);if(!package)return std::nullopt;
    if(registered()){
        if(!emptyWalkReturnData(*package,checkpoint,package->fingerprint(),error))return {};
        return host::stageHgssEmptyReturn(bytes.data(),bytes.size(),d->binding,
            emptyRewards(checkpoint,details,sequence_),error);
    }
    return host::stageHgssReturn(bytes.data(),bytes.size(),d->binding,rewards(checkpoint,details,package->localRules()),error);
}
bool NativeLocal::finish(const std::string& path,const std::vector<std::uint8_t>& bytes,
    const WalkerCheckpoint& checkpoint,const host::HgssRewards& details,std::string& error,const host::HgssWriteObserver& observer){
    if(!active()||returning()||!nativeSaveSlot(path)){error="Select the matching .sav or numbered .sav file.";return false;}
    auto d=host::inspectHgssDepartureJournal(*departure_,error);
    if(!d)return false;
    auto package=session(error);if(!package)return false;
    // Freeze the exact reviewed checkpoint before creating the return
    // transaction. A restart must not continue walking while it is pending.
    LocalProfile frozen;ProfileStore store(profilePath());
    if(store.load(frozen)!=LoadProfile::Loaded||details.encounterSeed!=frozen.seed){
        error="Local reward seed or checkpoint differs.";return false;
    }
    auto verifier=std::make_unique<WalkerGame>(package->view());
    if(!verifier->restore(checkpoint)||(registered()&&!emptyWalkReturnData(*package,checkpoint,frozen.sessionFingerprint,error)))return false;
    frozen.walker=checkpoint;
    if(!store.save(frozen)){error="Cannot freeze local return checkpoint.";return false;}
    host::HgssTransaction tx{returnId(),path,journal()};
    const host::HgssRecipe recipe=registered()?host::HgssRecipe{host::HgssEmptyReturnRecipe{
        d->binding,emptyRewards(checkpoint,details,sequence_)}}:host::HgssRecipe{
        host::HgssReturnRecipe{d->binding,rewards(checkpoint,details,package->localRules())}};
    if(!host::prepareHgssTransaction(tx,root_+"/backup",bytes,recipe,error))return false;
    return resume(error,observer);
}

}
