#include "local_profile.hpp"
#include <cstdio>
#include <cerrno>
#include <limits>
#if defined(_WIN32)
#include <io.h>
#elif !defined(__3DS__)
#include <unistd.h>
#endif

namespace pwx::platform {
namespace {
constexpr std::size_t kCrcOffset=kProfileBytes-4;
constexpr std::size_t kPeerMetadataBytes=16+22+22+80+2+1+1+1+4+4;
constexpr std::size_t kLegacyTeamBytes=1024;
constexpr std::size_t kV6UsedBytes=800+16+2*kFriendSlots+1+16*kDailyPeers+
    kRecentPeers*(kPeerMetadataBytes+80+2+kLegacyTeamBytes)+kDiarySlots*kPeerMetadataBytes;
static_assert(kV6UsedBytes<=kV6ProfileBytes-4,"legacy peer fields must fit");
constexpr std::size_t kV7UsedBytes=800+16+2*kFriendSlots+1+16*kDailyPeers+
    kRecentPeers*(kPeerMetadataBytes+1+kPeerRecordLimit*(80+2+2)+kPeerPayloadLimit)+
    kDiarySlots*kPeerMetadataBytes;
static_assert(kV7UsedBytes<=kCrcOffset,"peer profile fields must fit before CRC");
struct Writer {
    ProfileBytes data{};
    std::size_t i=0;
    void put(std::uint64_t v,unsigned n=4) noexcept {
        for(unsigned j=0;j<n;++j) { data[i++]=static_cast<std::uint8_t>(v); v>>=8; }
    }
};
struct Reader {
    const ProfileBytes& data;
    std::size_t i=0;
    std::uint64_t get(unsigned n=4) noexcept {
        std::uint64_t v=0;
        for(unsigned j=0;j<n;++j) v|=static_cast<std::uint64_t>(data[i++])<<(8*j);
        return v;
    }
};
std::int64_t signed64(std::uint64_t v) noexcept {
    return v<=INT64_MAX ? static_cast<std::int64_t>(v) : -1-static_cast<std::int64_t>(~v);
}
std::int32_t signed32(std::uint32_t v) noexcept {
    return v<=INT32_MAX ? static_cast<std::int32_t>(v) : -1-static_cast<std::int32_t>(~v);
}
std::uint32_t crc(const ProfileBytes& data,std::size_t offset=kCrcOffset) noexcept {
    std::uint32_t v=0xffffffffu;
    for(std::size_t i=0;i<offset;++i) {
        v^=data[i];
        for(int j=0;j<8;++j) v=(v>>1)^((v&1)?0xedb88320u:0u);
    }
    return ~v;
}
template<std::size_t N> void writeLabel(Writer& w,const PeerLabel<N>& label) noexcept {
    for(unsigned char c:label.bytes) w.put(c,1);
}
template<std::size_t N> void readLabel(Reader& r,PeerLabel<N>& label) noexcept {
    for(auto& c:label.bytes) c=static_cast<char>(r.get(1));
}
void writeId(Writer& w,const PeerId& id) noexcept {for(auto b:id)w.put(b,1);}
void readId(Reader& r,PeerId& id) noexcept {for(auto& b:id)b=static_cast<std::uint8_t>(r.get(1));}
void writePeer(Writer& w,const PeerTrainer& t) noexcept {
    writeId(w,t.id);writeLabel(w,t.trainer);writeLabel(w,t.nickname);writeLabel(w,t.speciesNamespace);
    w.put(t.species,2);w.put(t.form,1);w.put(t.gender,1);
    w.put((t.shiny?1:0)|(t.fixedFacing?2:0),1);w.put(t.daySteps);w.put(t.hourSteps);
}
bool readPeer(Reader& r,PeerTrainer& t) noexcept {
    readId(r,t.id);readLabel(r,t.trainer);readLabel(r,t.nickname);readLabel(r,t.speciesNamespace);
    t.species=r.get(2);t.form=r.get(1);t.gender=r.get(1);
    const auto flags=r.get(1);if(flags>3)return false;
    t.shiny=(flags&1)!=0;t.fixedFacing=(flags&2)!=0;
    t.daySteps=r.get();t.hourSteps=r.get();return true;
}
bool valid(const LocalProfile& p) noexcept {
    // Only old prototype profiles use the HGSS demo route number/RTC seed.
    if(!p.sessionFingerprint && (p.courseId>=27 || p.seed>=86400)) return false;
    if(!validWalkState(p.walker.walk) || !p.walker.settings.valid() || !p.walker.companion.valid(p.walker.walkingPokemon) ||
       !p.walker.peer.valid() || (p.walker.peer.metCount && !p.walker.walk.lastActivityDay) ||
       !p.walker.diary.valid(p.walker.walk.limits) || (p.walker.stepCapRewardUnlocked && p.walker.walk.totalSteps<kLifetimeStepCap)) return false;
    bool gap=false;
    for(auto id:p.walker.items) { if(!id) gap=true; else if(gap) return false; }
    gap=false;
    for(auto id:p.walker.captures) {
        if(id==kEmptyCapture) gap=true; else if(gap || id>=3) return false;
    }
    // Membership in the route and encounter records is checked transactionally
    // by WalkerGame::restore after the matching session file has been loaded.
    return true;
}
}
ProfileBytes encodeProfile(const LocalProfile& p) noexcept {
    Writer w;
    w.put(0x31585750u); // PWX1 little endian
    w.put(7,2); w.put(p.generation,8); w.put(p.courseId,1);
    w.put(p.seed); w.put(p.type1,1); w.put(p.type2,1);
    w.put(p.systemSteps.has_value(),1); w.put(p.systemSteps.value_or(0));
    w.put(p.walker.rng); w.put(p.walker.walkingPokemon,1);
    const auto& s=p.walker.walk;
    w.put(s.steps); w.put(s.watts); w.put(s.stepRemainder); w.put(s.totalSteps);
    w.put(s.hourlySteps); w.put(s.days);
    for(auto h:s.history) w.put(h);
    const auto& l=s.limits;
    w.put(l.dailySteps); w.put(l.hourlySteps); w.put(l.totalSteps);
    w.put(l.watts); w.put(l.days); w.put(l.stepsPerWatt);
    w.put(s.rolloverHour,1); w.put(s.latestTime.has_value(),1);
    const auto t=s.latestTime.value_or(ActivityTime{});
    w.put(static_cast<std::uint32_t>(t.day)); w.put(t.hour,1); w.put(t.minute,1);
    w.put(static_cast<std::uint64_t>(s.lastHour.value_or(0)),8);
    w.put(static_cast<std::uint64_t>(s.lastActivityDay.value_or(0)),8);
    for(auto id:p.walker.items) w.put(id,2);
    for(auto id:p.walker.captures) w.put(id,1);
    w.put(p.walker.settings.volume,1); w.put(p.walker.settings.contrast,1);
    w.put(p.sessionFingerprint,8);
    w.put(t.second,1);
    w.put(p.walker.companion.generated,1);
    w.put(p.walker.companion.socialSeconds,4);
    w.put(p.walker.companion.companionSeconds,4);
    w.put(p.walker.companion.lastSecond.has_value(),1);
    w.put(static_cast<std::uint64_t>(p.walker.companion.lastSecond.value_or(0)),8);
    w.put(s.elapsedHours);
    w.put(p.walker.stepCapRewardUnlocked,1);
    w.put(p.walker.diary.initialized,1);
    w.put(p.walker.diary.cursor,1);
    for(const auto& e:p.walker.diary.entries) {
        w.put(static_cast<std::uint8_t>(e.action),1);
        w.put((e.time?1u:0u)|(e.shiny?2u:0u)|(e.generated?4u:0u),1);
        w.put(static_cast<std::uint64_t>(e.time.value_or(0)),8);
        w.put(e.hourSteps); w.put(e.daySteps); w.put(e.species,2); w.put(e.item,2);
        w.put(e.form,1); w.put(e.gender,1); w.put(e.friendship,1); w.put(e.encounter,1);
    }
    // v7 retains the pre-history fields and encodes a bounded,
    // independently versioned extension list rather than a single team.
    const auto& peer=p.walker.peer;
    writeId(w,peer.identity);
    for(auto id:peer.gifts) w.put(id,2);
    w.put(peer.metCount,1);
    for(const auto& id:peer.met) writeId(w,id);
    for(const auto& record:peer.history) {
        writePeer(w,record.trainer);
        w.put(record.extensions.count,1);
        for(const auto& extension:record.extensions.records) {
            writeLabel(w,extension.type);w.put(extension.version,2);w.put(extension.size,2);
        }
        for(auto b:record.extensions.payload) w.put(b,1);
    }
    for(const auto& entry:p.walker.diary.entries) writePeer(w,entry.peer);
    w.i=kCrcOffset; w.put(crc(w.data));
    return w.data;
}
std::optional<LocalProfile> decodeProfile(const ProfileBytes& bytes,std::size_t length) noexcept {
    if(length!=kProfileBytes && length!=kV6ProfileBytes && length!=kV5ProfileBytes && length!=kV4ProfileBytes && length!=kLegacyProfileBytes) return std::nullopt;
    const auto offset=length-4;
    Reader check{bytes,offset};
    if(check.get()!=crc(bytes,offset)) return std::nullopt;
    Reader r{bytes};
    if(r.get()!=0x31585750u) return std::nullopt;
    const auto version=r.get(2);
    if(version<1 || version>7 || (version==7 && length!=kProfileBytes) || (version==6 && length!=kV6ProfileBytes) || (version==5 && length!=kV5ProfileBytes) ||
        (version==4 && length!=kV4ProfileBytes) || (version<4 && length!=kLegacyProfileBytes)) return std::nullopt;
    LocalProfile p;
    p.generation=r.get(8); p.courseId=static_cast<std::uint8_t>(r.get(1)); p.seed=static_cast<std::uint32_t>(r.get());
    p.type1=static_cast<std::uint8_t>(r.get(1)); p.type2=static_cast<std::uint8_t>(r.get(1));
    const auto counter=r.get(1); const auto baseline=static_cast<std::uint32_t>(r.get());
    if(counter>1) return std::nullopt;
    if(counter) p.systemSteps=baseline;
    p.walker.rng=static_cast<std::uint32_t>(r.get());
    const auto walking=r.get(1); if(walking>1) return std::nullopt; p.walker.walkingPokemon=walking!=0;
    auto& s=p.walker.walk;
    s.steps=r.get(); s.watts=r.get(); s.stepRemainder=r.get(); s.totalSteps=r.get();
    s.hourlySteps=r.get(); s.days=r.get();
    for(auto& h:s.history) h=r.get();
    auto& l=s.limits;
    l.dailySteps=r.get(); l.hourlySteps=r.get(); l.totalSteps=r.get();
    l.watts=r.get(); l.days=r.get(); l.stepsPerWatt=r.get();
    s.rolloverHour=r.get(1);
    const auto hasTime=r.get(1);
    ActivityTime time{signed32(static_cast<std::uint32_t>(r.get())),static_cast<std::uint8_t>(r.get(1)),static_cast<std::uint8_t>(r.get(1))};
    const auto hour=signed64(r.get(8)); const auto day=signed64(r.get(8));
    if(hasTime>1) return std::nullopt;
    if(hasTime) { s.latestTime=time; s.lastHour=hour; s.lastActivityDay=day; }
    for(auto& id:p.walker.items) id=r.get(2);
    for(auto& id:p.walker.captures) id=r.get(1);
    if(version>=2) { p.walker.settings.volume=r.get(1); p.walker.settings.contrast=r.get(1); }
    if(version>=3) p.sessionFingerprint=r.get(8);
    if(version>=4) {
        const auto second=r.get(1), generated=r.get(1);
        if(second>59 || generated>1) return std::nullopt;
        if(s.latestTime) s.latestTime->second=static_cast<std::uint8_t>(second);
        auto& companion=p.walker.companion;
        companion.generated=generated!=0;
        companion.socialSeconds=static_cast<std::uint32_t>(r.get());
        companion.companionSeconds=static_cast<std::uint32_t>(r.get());
        const auto hasSecond=r.get(1);
        const auto last=signed64(r.get(8));
        if(hasSecond>1) return std::nullopt;
        if(hasSecond) companion.lastSecond=last;
    }
    if(version>=5) {
        s.elapsedHours=static_cast<std::uint32_t>(r.get());
        const auto reward=r.get(1), initialized=r.get(1);
        if(reward>1 || initialized>1) return std::nullopt;
        p.walker.stepCapRewardUnlocked=reward!=0;
        auto& diary=p.walker.diary; diary.initialized=initialized!=0; diary.cursor=r.get(1);
        for(auto& e:diary.entries) {
            e.action=static_cast<DiaryAction>(r.get(1));
            const auto flags=r.get(1);
            if(flags>7) return std::nullopt;
            const auto time=signed64(r.get(8));
            if(flags&1) e.time=time;
            e.shiny=(flags&2)!=0; e.generated=(flags&4)!=0;
            e.hourSteps=r.get(); e.daySteps=r.get(); e.species=r.get(2); e.item=r.get(2);
            e.form=r.get(1); e.gender=r.get(1); e.friendship=r.get(1); e.encounter=r.get(1);
        }
    } else if(s.latestTime) {
        // Prior versions did not record diary or elapsed-hours data. Do not
        // invent a walk-start marker or historical hours during migration.
        p.walker.diary.initialized=true;
    }
    if(version>=6) {
        auto& peer=p.walker.peer;
        readId(r,peer.identity);
        for(auto& id:peer.gifts) id=r.get(2);
        peer.metCount=r.get(1);
        for(auto& id:peer.met) readId(r,id);
        for(auto& record:peer.history) {
            if(!readPeer(r,record.trainer)) return std::nullopt;
            if(version==6) {
                PeerLabel<80> format;readLabel(r,format);
                const auto size=r.get(2);
                std::array<std::uint8_t,kLegacyTeamBytes> legacy{};
                for(auto& b:legacy) b=static_cast<std::uint8_t>(r.get(1));
                if(!format.valid() || size>legacy.size() ||
                   ((size!=0)!=!format.view().empty()) ||
                   !std::all_of(legacy.begin()+size,legacy.end(),[](auto b){return b==0;})) return std::nullopt;
                if(size && !record.extensions.append(format.view(),1,legacy.data(),size)) return std::nullopt;
            } else {
                record.extensions.count=r.get(1);
                for(auto& extension:record.extensions.records) {
                    readLabel(r,extension.type);extension.version=r.get(2);extension.size=r.get(2);
                }
                for(auto& b:record.extensions.payload) b=static_cast<std::uint8_t>(r.get(1));
            }
        }
        for(auto& entry:p.walker.diary.entries) if(!readPeer(r,entry.peer)) return std::nullopt;
    }
    if(!valid(p)) return std::nullopt;
    return p;
}
bool profileFilePresent(const std::string& path) {
    if(auto* f=std::fopen(path.c_str(),"rb")) {std::fclose(f);return true;}
    return errno!=ENOENT;
}
bool profileDataPresent(const std::string& base) {
    if(base.empty()) return false;
    return profileFilePresent(base+".a") || profileFilePresent(base+".b") ||
           profileFilePresent(base+".session.json");
}
std::string selectProfileBase(std::string current,std::string legacy) {
    if(profileDataPresent(current)) return current;
    if(profileDataPresent(legacy)) return legacy;
    return current;
}
LoadProfile ProfileStore::load(LocalProfile& out) {
    active_=-1; ready_=false; last_.reset(); legacy_=false;
    bool damaged=false;
    for(int i=0;i<2;++i) {
        auto* f=std::fopen(path(i).c_str(),"rb");
        if(!f) { if(errno!=ENOENT) damaged=true; continue; }
        ProfileBytes bytes{};
        const auto length=std::fread(bytes.data(),1,bytes.size(),f);
        const bool complete=std::fgetc(f)==EOF && !std::ferror(f);
        std::fclose(f);
        const auto parsed=complete?decodeProfile(bytes,length):std::nullopt;
        if(!parsed) { damaged=true; continue; }
        if(active_==-1 || parsed->generation>out.generation) {
            active_=i; out=*parsed; last_=encodeProfile(*parsed); legacy_=length!=kProfileBytes;
        }
    }
    ready_=active_!=-1 || !damaged;
    return active_!=-1?LoadProfile::Loaded:damaged?LoadProfile::Invalid:LoadProfile::Missing;
}
bool ProfileStore::save(LocalProfile& profile) {
    if(!ready_ || !valid(profile)) return false;
    // Refuse a record from a different/stale generation rather than letting
    // an older caller replace the active checkpoint.
    if(last_) {
        const auto last=decodeProfile(*last_);
        if(!last || last->generation!=profile.generation) return false;
    } else if(profile.generation!=0) return false;
    if(last_ && !legacy_ && encodeProfile(profile)==*last_) return true;
    if(profile.generation==UINT64_MAX) return false;
    LocalProfile next=profile; ++next.generation;
    const auto data=encodeProfile(next);
    const auto destination=active_==0?1:0;
    auto* f=std::fopen(path(destination).c_str(),"wb");
    if(!f) return false;
    bool ok=std::fwrite(data.data(),1,data.size(),f)==data.size() && std::fflush(f)==0;
#if defined(_WIN32)
    if(ok) ok=_commit(_fileno(f))==0;
#elif !defined(__3DS__)
    if(ok) ok=fsync(fileno(f))==0;
#endif
    if(std::fclose(f)!=0) ok=false;
    if(!ok) return false;
    active_=destination; profile=next; last_=data; legacy_=false;
    return true;
}
namespace {
enum class ReadStatus { Missing,Read,Invalid };
ReadStatus readDocument(const std::string& path,std::string& data) {
    auto* file=std::fopen(path.c_str(),"rb");
    if(!file) return errno==ENOENT?ReadStatus::Missing:ReadStatus::Invalid;
    data.clear();
    char block[4096];
    bool ok=true;
    while(true) {
        const auto n=std::fread(block,1,sizeof(block),file);
        if(data.size()+n>kMaxSessionBytes) { ok=false;break; }
        data.append(block,n);
        if(n<sizeof(block)) { if(std::ferror(file)) ok=false; break; }
    }
    std::fclose(file);
    return ok?ReadStatus::Read:ReadStatus::Invalid;
}
bool retainDocument(const std::string& path,std::string_view document) {
    const auto temp=path+".tmp";
    auto* file=std::fopen(temp.c_str(),"wb");
    if(!file) return false;
    bool ok=std::fwrite(document.data(),1,document.size(),file)==document.size() && std::fflush(file)==0;
#if defined(_WIN32)
    if(ok) ok=_commit(_fileno(file))==0;
#elif !defined(__3DS__)
    if(ok) ok=fsync(fileno(file))==0;
#endif
    if(std::fclose(file)!=0) ok=false;
    std::string existing;
    // Single profile writer is supported; never replace an existing cache.
    if(ok && readDocument(path,existing)==ReadStatus::Missing) ok=std::rename(temp.c_str(),path.c_str())==0;
    else ok=false;
    if(!ok) std::remove(temp.c_str());
    return ok;
}
}
std::unique_ptr<SoundTheme> loadSoundTheme(const std::string& path,std::string& error) {
    error.clear();
    std::string document;
    const auto status=readDocument(path,document);
    if(status==ReadStatus::Missing)return {};
    if(status==ReadStatus::Invalid){error="sound theme file unreadable or too large";return {};}
    return parseSoundTheme(document,error);
}
std::unique_ptr<UiTheme> loadUiTheme(const std::string& path,std::string& error) {
    error.clear();
    std::string document;
    const auto status=readDocument(path,document);
    if(status==ReadStatus::Missing)return {};
    if(status==ReadStatus::Invalid){error="theme file unreadable or too large";return {};}
    return parseUiTheme(document,error);
}
std::unique_ptr<WalkSession> prepareSession(LocalProfile& profile,bool loaded,
    const char* base,const char* incoming,bool incomingOptional,
    std::string_view demo,std::string& error) {
    error.clear();
    const auto fail=[&](const char* why)->std::unique_ptr<WalkSession>{error=why;return {};};
    std::string cached,provided;
    std::string cachePath;
    ReadStatus cache=ReadStatus::Missing;
    if(base) {cachePath=std::string(base)+".session.json"; cache=readDocument(cachePath,cached);}
    if(cache==ReadStatus::Invalid) return fail("cached walk session is unreadable");
    ReadStatus input=ReadStatus::Missing;
    if(incoming) {
        input=readDocument(incoming,provided);
        if(input==ReadStatus::Invalid || (input==ReadStatus::Missing && !incomingOptional))
            return fail("incoming session missing or unreadable");
    }
    if(profile.sessionFingerprint && cache!=ReadStatus::Read)
        return fail("retained session file is missing; checkpoint preserved");
    if(cache==ReadStatus::Read) {
        auto session=parseWalkSession(cached,error);
        if(!session) return {};
        if(profile.sessionFingerprint && profile.sessionFingerprint!=session->fingerprint())
            return fail("cached session does not match checkpoint; files preserved");
        if(loaded && !profile.sessionFingerprint && cached!=demo)
            return fail("legacy checkpoint and cached session differ; files preserved");
        if(input==ReadStatus::Read && provided!=cached)
            return fail("profile already belongs to a different session");
        profile.sessionFingerprint=session->fingerprint();
        if(!loaded) profile.walker.walkingPokemon=session->view().walkingPokemon;
        return session;
    }
    if(loaded && input==ReadStatus::Read) return fail("existing profile cannot change session");
    const std::string_view source=input==ReadStatus::Read?std::string_view(provided):demo;
    auto session=parseWalkSession(source,error);
    if(!session) return {};
    if(base && !retainDocument(cachePath,session->document()))
        return fail("unable to retain session; checkpoint preserved");
    profile.sessionFingerprint=session->fingerprint();
    if(!loaded) profile.walker.walkingPokemon=session->view().walkingPokemon;
    return session;
}
bool retainEmptySuccessor(const std::string& previousBase,const WalkSession& previousSession,
    const LocalProfile& previous,const std::string& successorBase,std::string& error){
    error.clear();
    if(previousBase.empty()||successorBase.empty()||previousBase==successorBase){
        error="Successor must use a distinct private profile.";return false;
    }
    auto next=startEmptyWalk(previousSession,previous.walker,previous.sessionFingerprint,error);
    if(!next)return false;
    const auto document=next->session->document();
    const auto cache=successorBase+".session.json";
    std::string existing;
    const auto status=readDocument(cache,existing);
    if(status==ReadStatus::Invalid||(status==ReadStatus::Read&&existing!=document)){
        error="Retained successor package differs.";return false;
    }
    ProfileStore store(successorBase);
    LocalProfile stored{};
    const auto loaded=store.load(stored);
    if(loaded==LoadProfile::Invalid||(loaded==LoadProfile::Loaded&&status!=ReadStatus::Read)){
        error="Retained successor checkpoint is damaged.";return false;
    }
    if(loaded==LoadProfile::Loaded){
        if(stored.sessionFingerprint!=next->session->fingerprint()){
            error="Retained successor fingerprint differs.";return false;
        }
        auto verify=std::make_unique<WalkerGame>(next->session->view());
        if(!verify->restore(stored.walker)){
            error="Retained successor checkpoint is invalid.";return false;
        }
        // Never clear an already initialized or subsequently played profile.
        return true;
    }
    if(status==ReadStatus::Missing&&!retainDocument(cache,document)){
        error="Could not retain empty successor package.";return false;
    }
    if(readDocument(cache,existing)!=ReadStatus::Read||existing!=document){
        error="Empty successor package readback failed.";return false;
    }
    LocalProfile init=previous;
    init.generation=0;init.sessionFingerprint=next->session->fingerprint();
    init.walker=std::move(next->checkpoint);
    if(!store.save(init)){error="Could not save empty successor checkpoint.";return false;}
    ProfileStore reopened(successorBase);
    if(reopened.load(stored)!=LoadProfile::Loaded||encodeProfile(stored)!=encodeProfile(init)){
        error="Empty successor checkpoint readback failed.";return false;
    }
    return true;
}
bool cleanEmptyInterval(const WalkSession& session,const LocalProfile& profile) noexcept{
    const auto& checkpoint=profile.walker;
    return !session.transfer()&&!session.view().walkingPokemon&&
        profile.sessionFingerprint==session.fingerprint()&&!checkpoint.walkingPokemon&&
        !checkpoint.companion.generated&&!checkpoint.walk.totalSteps&&!checkpoint.walk.watts&&
        std::all_of(checkpoint.items.begin(),checkpoint.items.end(),[](auto v){return v==0;})&&
        std::all_of(checkpoint.captures.begin(),checkpoint.captures.end(),[](auto v){return v==kEmptyCapture;})&&
        !checkpoint.peer.giftCount();
}

}
