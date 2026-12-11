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
std::uint32_t crc(const ProfileBytes& data) noexcept {
    std::uint32_t v=0xffffffffu;
    for(std::size_t i=0;i<kCrcOffset;++i) {
        v^=data[i];
        for(int j=0;j<8;++j) v=(v>>1)^((v&1)?0xedb88320u:0u);
    }
    return ~v;
}
bool valid(const LocalProfile& p) noexcept {
    const auto* course=hgss::course(p.courseId);
    if(!course || p.seed>=86400 || !validWalkState(p.walker.walk)) return false;
    WalkerGame game(demoSprites(),{},course->route(),nullptr,
        hgss::selectEncounters(*course,p.seed,p.type1,p.type2));
    return game.restore(p.walker);
}
}
ProfileBytes encodeProfile(const LocalProfile& p) noexcept {
    Writer w;
    w.put(0x31585750u); // PWX1 little endian
    w.put(2,2); w.put(p.generation,8); w.put(p.courseId,1);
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
    w.i=kCrcOffset; w.put(crc(w.data));
    return w.data;
}
std::optional<LocalProfile> decodeProfile(const ProfileBytes& bytes) noexcept {
    Reader check{bytes,kCrcOffset};
    if(check.get()!=crc(bytes)) return std::nullopt;
    Reader r{bytes};
    if(r.get()!=0x31585750u) return std::nullopt;
    const auto version=r.get(2);
    if(version!=1 && version!=2) return std::nullopt;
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
    if(!valid(p)) return std::nullopt;
    return p;
}
LoadProfile ProfileStore::load(LocalProfile& out) {
    active_=-1; ready_=false; last_.reset();
    bool damaged=false;
    for(int i=0;i<2;++i) {
        auto* f=std::fopen(path(i).c_str(),"rb");
        if(!f) { if(errno!=ENOENT) damaged=true; continue; }
        ProfileBytes bytes{};
        const bool length=std::fread(bytes.data(),1,bytes.size(),f)==bytes.size() &&
            std::fgetc(f)==EOF && !std::ferror(f);
        std::fclose(f);
        const auto parsed=length?decodeProfile(bytes):std::nullopt;
        if(!parsed) { damaged=true; continue; }
        if(active_==-1 || parsed->generation>out.generation) {
            active_=i; out=*parsed; last_=bytes;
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
    if(last_ && encodeProfile(profile)==*last_) return true;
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
    active_=destination; profile=next; last_=data;
    return true;
}
}
