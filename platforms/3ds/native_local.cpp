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
bool testSlot(const std::string& path){
    if(path.size()<5||path.back()<'1'||path.back()>'9')return false;
    auto ext=path.substr(path.size()-5,4);
    for(auto& c:ext)if(c>='A'&&c<='Z')c+=32;
    return ext==".sav";
}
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
    for(auto item:c.peer.gifts)if(item)r.friendGifts.push_back(item);
    for(auto slot:c.captures)if(slot!=kEmptyCapture)r.captures.push_back(slot);
    auto rng=c.rng;
    for(auto& nature:r.natureStarts){
        rng=rng*1664525u+1013904223u;
        nature=(rng>>16)%24;
    }
    return r;
}
}
bool NativeLocal::read(std::string& error){
    departure_.reset();error.clear();
    if(!profileFilePresent(control()))return true;
    auto id=readPrivate(control());
    if(!id||id->size()!=32){error="Local walk control unreadable; saves preserved.";return false;}
    departure_=host::readHgssTransactionIdentity(journal(),*id,error);
    return departure_.has_value();
}
bool NativeLocal::active() const{return departure_&&host::hasHgssCommitReceipt(*departure_);}
bool NativeLocal::returning() const{return departure_&&profileFilePresent(returnDir()+"/ready");}
std::string NativeLocal::profilePath() const{return journal()+"/"+departure_->id+"/profile";}
std::unique_ptr<WalkSession> NativeLocal::session(std::string& error) const{
    auto doc=readPrivate(profilePath()+".session.json");
    if(!doc){error="Local walk package unreadable; saves preserved.";return {};}
    auto result=parseWalkSession(*doc,error,true);
    if(!result)return {};
    LocalProfile profile;
    ProfileStore profileStore(profilePath());
    if(profileStore.load(profile)!=LoadProfile::Loaded||profile.sessionFingerprint!=result->fingerprint()){
        error="Local walk package differs from its checkpoint; saves preserved.";return {};
    }
    return result;
}
bool NativeLocal::depart(const std::string& path,const std::vector<std::uint8_t>& bytes,host::BoxSlot selected,
    unsigned courseId,std::uint32_t seed,std::uint64_t nonce,const LocalProfile& previous,
    const std::function<void(const Encounter&,const SessionEncounters&,unsigned,SelectedSessionArt&,SpriteView&)>& loadArt,
    std::string& error,const LocalWalkRules& rules){
    if(busy()||profileFilePresent(control())){error="A local walk is already pending.";return false;}
    if(!testSlot(path)){error="Use a disposable .sav1-.sav9 copy.";return false;}
    auto preview=host::previewHgss(bytes.data(),bytes.size(),error);
    if(!preview)return false;
    if(preview->language!=2){error="Local tests require an English save.";return false;}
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
    if(!writeNew(control(),id)||readPrivate(control())!=id){
        error="Cannot safely record the pending walk.";return false;
    }
    departure_=std::move(tx);
    return resume(error);
}
bool NativeLocal::resume(std::string& error){
    if(!departure_){error="No local transfer to resume.";return false;}
    if(returning()){
        auto tx=host::readHgssTransactionIdentity(journal(),returnId(),error);
        if(!tx||!committed(host::publishHgssTransaction(*tx,error)))return false;
        if(std::rename(control().c_str(),(returnDir()+"/retired-walk").c_str())!=0){
            error="Return committed. Retry to retire the walk.";return false;
        }
        departure_.reset();
        return true;
    }
    if(!session(error))return false;
    return committed(host::publishHgssTransaction(*departure_,error));
}
std::optional<host::HgssReturn> NativeLocal::previewReturn(const std::vector<std::uint8_t>& bytes,
    const WalkerCheckpoint& checkpoint,const host::HgssRewards& details,std::string& error) const{
    if(!active()||returning()){error="No eligible active local walk.";return std::nullopt;}
    auto d=host::inspectHgssDepartureJournal(*departure_,error);
    if(!d)return std::nullopt;
    auto package=session(error);if(!package)return std::nullopt;
    return host::stageHgssReturn(bytes.data(),bytes.size(),d->binding,rewards(checkpoint,details,package->localRules()),error);
}
bool NativeLocal::finish(const std::string& path,const std::vector<std::uint8_t>& bytes,
    const WalkerCheckpoint& checkpoint,const host::HgssRewards& details,std::string& error){
    if(!active()||returning()||!testSlot(path)){error="Select a disposable matching .sav1-.sav9 file.";return false;}
    auto d=host::inspectHgssDepartureJournal(*departure_,error);
    if(!d)return false;
    auto package=session(error);if(!package)return false;
    host::HgssTransaction tx{returnId(),path,journal()};
    if(!host::prepareHgssTransaction(tx,root_+"/backup",bytes,
        host::HgssReturnRecipe{d->binding,rewards(checkpoint,details,package->localRules())},error))return false;
    return resume(error);
}
}
