#include "pwx/host/save_file.hpp"
#include "pwx/host/save_transaction.hpp"
#include "pwx/host/save_write_plan.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#include <dirent.h>
#endif

namespace pwx::host {
namespace {
#ifdef _WIN32
using Stat=struct _stat64;
int readOpen(const char* p){return _open(p,_O_RDONLY|_O_BINARY|_O_NOINHERIT);}
int rwOpen(const char* p){return _open(p,_O_RDWR|_O_BINARY|_O_NOINHERIT);}
long long seekFile(int fd,std::size_t n){return _lseeki64(fd,static_cast<long long>(n),SEEK_SET);}
int createOpen(const char* p){return _open(p,_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY|_O_NOINHERIT,_S_IREAD|_S_IWRITE);}
int fileStat(int fd,Stat* s){return _fstat64(fd,s);}
int pathStat(const char* p,Stat* s){return _stat64(p,s);}
bool regular(const Stat& s){return (s.st_mode&_S_IFMT)==_S_IFREG;}
bool directory(const Stat& s){return (s.st_mode&_S_IFMT)==_S_IFDIR;}
int mkDir(const char* p){return _mkdir(p);}
int closeFile(int fd){return _close(fd);}
int syncFile(int fd){return _commit(fd);}
int readFile(int fd,void* p,std::size_t n){return _read(fd,p,static_cast<unsigned>(n));}
int writeFile(int fd,const void* p,std::size_t n){return _write(fd,p,static_cast<unsigned>(n));}
#else
using Stat=struct stat;
int readOpen(const char* p){return ::open(p,O_RDONLY|O_NONBLOCK);}
int rwOpen(const char* p){return ::open(p,O_RDWR|O_NONBLOCK);}
auto seekFile(int fd,std::size_t n){return lseek(fd,static_cast<off_t>(n),SEEK_SET);}
int createOpen(const char* p){return ::open(p,O_WRONLY|O_CREAT|O_EXCL,0600);}
int fileStat(int fd,Stat* s){return fstat(fd,s);}
int pathStat(const char* p,Stat* s){return stat(p,s);}
bool regular(const Stat& s){return S_ISREG(s.st_mode);}
bool directory(const Stat& s){return S_ISDIR(s.st_mode);}
int mkDir(const char* p){return mkdir(p,0700);}
int closeFile(int fd){return ::close(fd);}
int syncFile(int fd){return fsync(fd);}
auto readFile(int fd,void* p,std::size_t n){return ::read(fd,p,n);}
auto writeFile(int fd,const void* p,std::size_t n){return ::write(fd,p,n);}
#endif
constexpr std::size_t kChunk=16*1024;
std::string pathJoin(const std::string& parent,const std::string& child){
    return parent+(parent.back()=='/'||parent.back()=='\\'?"":"/")+child;
}
bool ensureDirectory(const std::string& path){
    if(path.empty())return false;
    if(mkDir(path.c_str())==0)return true;
    if(errno!=EEXIST)return false;
    Stat s{};return pathStat(path.c_str(),&s)==0&&directory(s);
}
bool writeNewFile(const std::string& path,const std::uint8_t* data,std::size_t size){
    const auto fd=createOpen(path.c_str());
    if(fd<0)return false;
    std::size_t offset=0;
    bool ok=true;
    while(offset<size){
        const auto count=writeFile(fd,data+offset,std::min(kChunk,size-offset));
        if(count<0&&errno==EINTR)continue;
        if(count<=0||static_cast<std::size_t>(count)>size-offset){ok=false;break;}
        offset+=static_cast<std::size_t>(count);
    }
    if(ok&&syncFile(fd)!=0)ok=false;
    if(closeFile(fd)!=0)ok=false;
    // Leave an incomplete file in its uniquely reserved directory, with no
    // verified marker, rather than risk deleting or clobbering other data.
    return ok;
}
std::optional<std::vector<std::string>> listEntries(const std::string& dir);
std::optional<std::string> reserveBackupDirectory(const std::string& parent){
    const auto seconds=std::time(nullptr);
    if(seconds==static_cast<std::time_t>(-1))return std::nullopt;
    const auto* time=std::localtime(&seconds);
    char date[32]{};
    if(!time||!std::strftime(date,sizeof(date),"%Y%m%d-%H%M%S",time))return std::nullopt;
    // Do not reuse a lower same-second suffix retired by rotation.
    unsigned first=0;
    const auto names=listEntries(parent);
    if(names){
        const std::string prefix=std::string(date)+"-";
        for(const auto& name:*names){
            if(name.size()!=prefix.size()+3||name.compare(0,prefix.size(),prefix)!=0)continue;
            const auto suffix=name.substr(prefix.size());
            if(!std::all_of(suffix.begin(),suffix.end(),[](char c){return c>='0'&&c<='9';}))continue;
            const auto next=unsigned(suffix[0]-'0')*100+unsigned(suffix[1]-'0')*10+unsigned(suffix[2]-'0')+1;
            first=std::max(first,next);
        }
    }
    for(unsigned n=first;n<1000;++n){
        char suffix[8]{};std::snprintf(suffix,sizeof(suffix),"-%03u",n);
        const auto path=pathJoin(parent,std::string(date)+suffix);
        // No rename-overwrite: both the reservation directory and the
        // file use exclusive creation, compatible with FAT32.
        if(mkDir(path.c_str())==0)return path;
        if(errno!=EEXIST)return std::nullopt;
    }
    return std::nullopt;
}
}
std::optional<std::vector<std::uint8_t>> readHgssSaveFile(const std::string& path,std::string& error){
    error.clear();
    if(path.empty()){error="No local save selected.";return std::nullopt;}
    const auto fd=readOpen(path.c_str());
    if(fd<0){error="Cannot open the local save for reading.";return std::nullopt;}
    Stat s{};
    if(fileStat(fd,&s)!=0||!regular(s)||s.st_size!=static_cast<decltype(s.st_size)>(kHgssSaveSize)){
        closeFile(fd);error="Expected a seekable raw 512 KiB HGSS save.";return std::nullopt;
    }
    std::vector<std::uint8_t> bytes(kHgssSaveSize);
    std::size_t offset=0;
    bool ok=true;
    while(offset<bytes.size()){
        const auto count=readFile(fd,bytes.data()+offset,std::min(kChunk,bytes.size()-offset));
        if(count<0&&errno==EINTR)continue;
        if(count<=0||static_cast<std::size_t>(count)>bytes.size()-offset){ok=false;break;}
        offset+=static_cast<std::size_t>(count);
    }
    std::uint8_t extra{};
    if(ok){
        decltype(readFile(fd,&extra,1)) count;
        do{count=readFile(fd,&extra,1);}while(count<0&&errno==EINTR);
        if(count!=0)ok=false;
        if(fileStat(fd,&s)!=0||s.st_size!=static_cast<decltype(s.st_size)>(kHgssSaveSize))ok=false;
    }
    if(closeFile(fd)!=0)ok=false;
    if(!ok){error="Incomplete or changed save read. Close the game and retry.";return std::nullopt;}
    return bytes;
}
std::optional<std::string> createVerifiedHgssBackup(const std::string& source,
    const std::vector<std::uint8_t>& expected,const std::string& backupDirectory,std::string& error){
    error.clear();
    if(expected.size()!=kHgssSaveSize){error="Invalid backup image size.";return std::nullopt;}
    auto current=readHgssSaveFile(source,error);
    if(!current)return std::nullopt;
    if(*current!=expected){error="The source save changed since preview; no backup or write was started.";return std::nullopt;}
    current.reset();
    if(!ensureDirectory(backupDirectory)){error="Cannot create the backup directory.";return std::nullopt;}
    auto reserved=reserveBackupDirectory(backupDirectory);
    if(!reserved){error="Cannot reserve a unique dated backup folder.";return std::nullopt;}
    const auto backup=pathJoin(*reserved,"original.sav");
    if(!writeNewFile(backup,expected.data(),expected.size())){
        error="Backup could not be fully written and flushed. Original was not modified.";return std::nullopt;
    }
    auto verified=readHgssSaveFile(backup,error);
    if(!verified||*verified!=expected){
        error="Backup readback verification failed. Original was not modified.";return std::nullopt;
    }
    verified.reset();
    // Detect intervening emulator edits before granting the platform a
    // completed-backup result. A later actual commit must still reread.
    current=readHgssSaveFile(source,error);
    if(!current||*current!=expected){
        error="Source changed during backup. Original was not modified.";return std::nullopt;
    }
    // A separate completed marker means an interrupted reservation can't be
    // confused with a verified backup. No file in a previous backup is touched.
    std::string marker="OPENWALKER-HGSS-VERIFIED-1\nsize=524288\nsource=";
    // Locally retained source location helps the owner identify the backup.
    // Encode control characters visibly rather than creating extra records.
    for(unsigned char c:source)marker+=c<32||c==127?'?':static_cast<char>(c);
    marker+='\n';
    if(!writeNewFile(pathJoin(*reserved,"verified.txt"),reinterpret_cast<const std::uint8_t*>(marker.data()),marker.size())){
        error="Could not flush backup completion marker. Original was not modified.";return std::nullopt;
    }
    error.clear();return backup;
}

namespace {
using Bytes=std::vector<std::uint8_t>;
constexpr std::size_t kMetaLimit=16384;
struct Fd {
    int value;
    ~Fd(){if(value>=0)closeFile(value);}
    bool close(){const int old=value;value=-1;return closeFile(old)==0;}
};
bool safePath(const std::string& s){
    return !s.empty()&&s.size()<=4096&&std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=32&&c!=127;});
}
bool validTransaction(const HgssTransaction& t){
    return safePath(t.sourcePath)&&safePath(t.journalRoot)&&t.id.size()>=32&&t.id.size()<=64&&
        std::all_of(t.id.begin(),t.id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
bool flushDirectory(const std::string& path){
#if defined(_WIN32) || defined(__3DS__)
    // FAT archive directory changes use filesystem service operations, and
    // neither target exposes portable directory fsync. File flush/readback is
    // still mandatory; no claim of surviving arbitrary media/controller loss.
    (void)path;return true;
#else
    Fd fd{::open(path.c_str(),O_RDONLY|O_DIRECTORY)};
    return fd.value>=0&&syncFile(fd.value)==0;
#endif
}
std::optional<Bytes> readBounded(const std::string& path,std::size_t limit){
    Fd fd{readOpen(path.c_str())};
    Stat s{};
    if(fd.value<0||fileStat(fd.value,&s)!=0||!regular(s)||s.st_size<0||
       static_cast<std::uint64_t>(s.st_size)>limit)return std::nullopt;
    Bytes bytes(static_cast<std::size_t>(s.st_size));
    std::size_t n=0;
    while(n<bytes.size()){
        const auto got=readFile(fd.value,bytes.data()+n,std::min(kChunk,bytes.size()-n));
        if(got<0&&errno==EINTR)continue;
        if(got<=0||static_cast<std::size_t>(got)>bytes.size()-n)return std::nullopt;
        n+=static_cast<std::size_t>(got);
    }
    std::uint8_t extra{};
    decltype(readFile(fd.value,&extra,1)) got;
    do{got=readFile(fd.value,&extra,1);}while(got<0&&errno==EINTR);
    if(got!=0||!fd.close())return std::nullopt;
    return bytes;
}
bool writeVerified(const std::string& path,const Bytes& data){
    return writeNewFile(path,data.data(),data.size())&&readBounded(path,data.size())==data;
}
void put(Bytes& out,std::uint32_t n){for(unsigned i=0;i<4;++i)out.push_back(static_cast<std::uint8_t>(n>>(8*i)));}
void putString(Bytes& out,std::string_view s){put(out,static_cast<std::uint32_t>(s.size()));out.insert(out.end(),s.begin(),s.end());}
void putVec(Bytes& out,const std::vector<unsigned>& v){put(out,static_cast<std::uint32_t>(v.size()));for(auto n:v)put(out,n);}
void putBinding(Bytes& out,const HgssWalkBinding& b){
    out.insert(out.end(),b.trainerIdentity.begin(),b.trainerIdentity.end());
    out.insert(out.end(),b.originalPk4.begin(),b.originalPk4.end());
    for(auto n:{b.original.box,b.original.slot,b.course,b.priorState,b.priorBox,b.priorCourse})put(out,n);
    put(out,b.departureCounter);
}
struct Reader{
    const Bytes& b;std::size_t pos=0;bool ok=true;
    std::uint32_t number(){
        if(b.size()-pos<4){ok=false;return 0;}
        std::uint32_t n=0;for(unsigned i=0;i<4;++i)n|=std::uint32_t(b[pos++])<<(8*i);return n;
    }
    std::string str(unsigned max=4096){
        auto n=number();if(n>max||n>b.size()-pos){ok=false;return {};}
        std::string v(b.begin()+pos,b.begin()+pos+n);pos+=n;return v;
    }
    template<std::size_t N> void array(std::array<std::uint8_t,N>& a){
        if(N>b.size()-pos){ok=false;return;}
        std::copy_n(b.begin()+pos,N,a.begin());pos+=N;
    }
    std::vector<unsigned> vec(unsigned max){
        auto n=number();if(n>max){ok=false;return {};}
        std::vector<unsigned> out;while(n--)out.push_back(number());return out;
    }
    HgssWalkBinding binding(){
        HgssWalkBinding x{};array(x.trainerIdentity);array(x.originalPk4);
        x.original={static_cast<unsigned>(number()),static_cast<unsigned>(number())};x.course=number();x.priorState=number();
        x.priorBox=number();x.priorCourse=number();x.departureCounter=number();return x;
    }
};
void putRewards(Bytes& data,const HgssRewards& reward){
    put(data,reward.steps);put(data,reward.watts);putVec(data,reward.items);putVec(data,reward.friendGifts);putVec(data,reward.captures);
    put(data,reward.uncappedXp?1:0);put(data,reward.friendshipRolls?1:0);put(data,reward.friendshipRolls.value_or(0));
    put(data,reward.encounterSeed);for(auto n:reward.natureStarts)put(data,n);
    put(data,reward.year);put(data,reward.month);put(data,reward.day);
}
std::optional<HgssRewards> readRewards(Reader& r){
    HgssRewards w{};
    w.steps=r.number();w.watts=r.number();w.items=r.vec(3);w.friendGifts=r.vec(10);w.captures=r.vec(3);
    const auto uncapped=r.number(),hasRolls=r.number(),rolls=r.number();
    if(uncapped>1||hasRolls>1||(!hasRolls&&rolls))return std::nullopt;
    w.uncappedXp=uncapped!=0;if(hasRolls)w.friendshipRolls=rolls;
    w.encounterSeed=r.number();for(auto& n:w.natureStarts)n=r.number();
    w.year=r.number();w.month=r.number();w.day=r.number();
    if(!r.ok)return std::nullopt;
    return w;
}
// Optional suffix: old immutable recipes stay byte-identical.
void putTrainerCards(Bytes& data,const std::vector<HgssTrainerCard>& cards){
    if(cards.empty())return;
    put(data,static_cast<std::uint32_t>(cards.size()));
    for(const auto& card:cards)data.insert(data.end(),card.begin(),card.end());
}
bool readTrainerCards(Reader& r,std::vector<HgssTrainerCard>& cards){
    if(r.pos==r.b.size())return r.ok;
    auto count=r.number();
    if(!count||count>kHgssTrainerHouseLimit)return false;
    cards.resize(count);
    for(auto& card:cards)r.array(card);
    return r.ok;
}
void putCardBlock(Bytes& data,const std::vector<HgssTrainerCard>& cards){
    if(cards.empty())put(data,0);
    else putTrainerCards(data,cards);
}
bool readCardBlock(Reader& r,std::vector<HgssTrainerCard>& cards){
    const auto count=r.number();
    if(count>kHgssTrainerHouseLimit)return false;
    cards.resize(count);
    for(auto& card:cards)r.array(card);
    return r.ok;
}
Bytes encodeMeta(const HgssTransaction& t,const std::string& backup,const HgssRecipe& recipe){
    Bytes data;putString(data,"OPENWALKER-HGSS-TRANSACTION-1");putString(data,t.id);
    putString(data,t.sourcePath);putString(data,t.journalRoot);putString(data,backup);
    put(data,static_cast<std::uint32_t>(recipe.index()));
    if(auto d=std::get_if<HgssDepartureRecipe>(&recipe)){
        put(data,d->slot.box);put(data,d->slot.slot);put(data,d->course);
        if(d->remote){
            const auto& r=*d->remote;
            put(data,1);put(data,r.encounterSeed);
            put(data,(r.noSleep?1u:0u)|(r.uncappedXp?2u:0u)|(r.walkingFriendship?4u:0u));
            putString(data,r.sessionSha256);
        }
    }else if(auto r=std::get_if<HgssRecoveryRecipe>(&recipe))putBinding(data,r->binding);
    else if(auto returned=std::get_if<HgssReturnRecipe>(&recipe)){
        putBinding(data,returned->binding);putRewards(data,returned->rewards);
        putTrainerCards(data,returned->rewards.trainerCards);
    }else if(const auto* portable=std::get_if<HgssPortableReturnRecipe>(&recipe)){
        putBinding(data,portable->occupied.binding);putRewards(data,portable->occupied.rewards);
        putString(data,portable->tag.identity);put(data,portable->tag.departureCounter);
        putString(data,std::string_view(reinterpret_cast<const char*>(portable->supplement.data()),portable->supplement.size()));
    }else if(const auto* carry=std::get_if<HgssCombinedReturnRecipe>(&recipe)){
        putBinding(data,carry->occupied.binding);putRewards(data,carry->occupied.rewards);
        putCardBlock(data,carry->occupied.rewards.trainerCards);
        putBinding(data,carry->carry.priorBinding);putRewards(data,carry->carry.interval.rewards);
        put(data,carry->carry.interval.joined?1:0);
        put(data,carry->carry.interval.joiningNatureStart);put(data,carry->carry.interval.captureSeed);
        putCardBlock(data,carry->carry.interval.rewards.trainerCards);
    }else{
        const auto& empty=std::get<HgssEmptyReturnRecipe>(recipe);
        putBinding(data,empty.priorBinding);putRewards(data,empty.rewards.rewards);
        put(data,empty.rewards.joined?1:0);put(data,empty.rewards.joiningNatureStart);
        put(data,empty.rewards.captureSeed);
        putTrainerCards(data,empty.rewards.rewards.trainerCards);
    }
    return data;
}
std::optional<HgssRecipe> decodeMeta(const Bytes& meta,const HgssTransaction& t,std::string& backup){
    Reader r{meta};
    if(r.str()!="OPENWALKER-HGSS-TRANSACTION-1"||r.str()!=t.id||r.str()!=t.sourcePath||r.str()!=t.journalRoot)return std::nullopt;
    backup=r.str();if(!safePath(backup))return std::nullopt;
    HgssRecipe recipe;
    switch(r.number()){
        case 0:{
            HgssDepartureRecipe d{{static_cast<unsigned>(r.number()),static_cast<unsigned>(r.number())},static_cast<unsigned>(r.number()),{}};
            if(r.pos<meta.size()){
                if(r.number()!=1)return std::nullopt;
                HgssRemoteDepartureContext context;context.encounterSeed=r.number();
                const auto flags=r.number();if(flags>7)return std::nullopt;
                context.noSleep=(flags&1)!=0;context.uncappedXp=(flags&2)!=0;context.walkingFriendship=(flags&4)!=0;
                context.sessionSha256=r.str();d.remote=std::move(context);
            }
            recipe=std::move(d);break;
        }
        case 1:recipe=HgssRecoveryRecipe{r.binding()};break;
        case 2:{
            HgssReturnRecipe x{};x.binding=r.binding();
            auto w=readRewards(r);if(!w)return std::nullopt;
            x.rewards=std::move(*w);
            if(!readTrainerCards(r,x.rewards.trainerCards))return std::nullopt;
            recipe=std::move(x);break;
        }
        case 3:{
            HgssEmptyReturnRecipe x{};x.priorBinding=r.binding();
            auto w=readRewards(r);if(!w)return std::nullopt;
            x.rewards.rewards=std::move(*w);
            const auto joined=r.number();if(joined>1)return std::nullopt;
            x.rewards.joined=joined!=0;x.rewards.joiningNatureStart=r.number();
            x.rewards.captureSeed=r.number();
            if(!readTrainerCards(r,x.rewards.rewards.trainerCards))return std::nullopt;
            recipe=std::move(x);break;
        }
        case 4:{
            HgssCombinedReturnRecipe x{};
            x.occupied.binding=r.binding();
            auto w=readRewards(r);if(!w)return std::nullopt;
            x.occupied.rewards=std::move(*w);
            if(!readCardBlock(r,x.occupied.rewards.trainerCards))return std::nullopt;
            x.carry.priorBinding=r.binding();
            auto old=readRewards(r);if(!old)return std::nullopt;
            x.carry.interval.rewards=std::move(*old);
            const auto joined=r.number();if(joined>1)return std::nullopt;
            x.carry.interval.joined=joined!=0;
            x.carry.interval.joiningNatureStart=r.number();x.carry.interval.captureSeed=r.number();
            if(!readCardBlock(r,x.carry.interval.rewards.trainerCards))return std::nullopt;
            recipe=std::move(x);break;
        }
        case 5:{
            HgssPortableReturnRecipe x{};x.occupied.binding=r.binding();
            auto w=readRewards(r);if(!w)return std::nullopt;
            x.occupied.rewards=std::move(*w);x.tag.identity=r.str();x.tag.departureCounter=r.number();
            const auto payload=r.str(8192);
            x.supplement.assign(payload.begin(),payload.end());
            recipe=std::move(x);break;
        }
        default:return std::nullopt;
    }
    if(!r.ok||r.pos!=meta.size()||encodeMeta(t,backup,recipe)!=meta)return std::nullopt;
    return recipe;
}
bool validRemote(const HgssDepartureRecipe& d){
    if(!d.remote)return true;
    const auto& r=*d.remote;
    return r.encounterSeed<86400&&r.sessionSha256.size()==64&&
        std::all_of(r.sessionSha256.begin(),r.sessionSha256.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');})&&
        r.sessionSha256.find_first_not_of('0')!=std::string::npos;
}
std::optional<Bytes> replay(const Bytes& before,const HgssRecipe& recipe,std::string& error){
    if(auto d=std::get_if<HgssDepartureRecipe>(&recipe)){
        if(!validRemote(*d)){error="Invalid private remote departure context.";return std::nullopt;}
        auto staged=stageHgssDeparture(before.data(),before.size(),d->slot,d->course,error);
        if(staged)return std::move(staged->image);
    }else if(auto r=std::get_if<HgssRecoveryRecipe>(&recipe)){
        auto staged=stageHgssRecovery(before.data(),before.size(),r->binding,error);
        if(staged)return std::move(staged->image);
    }else if(auto returned=std::get_if<HgssReturnRecipe>(&recipe)){
        auto staged=stageHgssReturn(before.data(),before.size(),returned->binding,returned->rewards,error);
        if(staged)return std::move(staged->image);
    }else if(auto portable=std::get_if<HgssPortableReturnRecipe>(&recipe)){
        auto decoded=decodeHgssCarrySupplement(portable->supplement);
        if(!decoded){error="Malformed portable carryover.";return {};}
        auto r=portable->occupied.rewards;r.trainerCards=std::move(decoded->occupiedCards);
        auto staged=stageHgssPortableReturn(before.data(),before.size(),portable->occupied.binding,
            r,decoded->parcel,portable->tag,error);
        if(staged)return std::move(staged->image);
    }else if(auto combined=std::get_if<HgssCombinedReturnRecipe>(&recipe)){
        auto staged=stageHgssCombinedReturn(before.data(),before.size(),combined->occupied.binding,
            combined->occupied.rewards,combined->carry,error);
        if(staged)return std::move(staged->image);
    }else{
        const auto& empty=std::get<HgssEmptyReturnRecipe>(recipe);
        auto staged=stageHgssEmptyReturn(before.data(),before.size(),empty.priorBinding,empty.rewards,error);
        if(staged)return std::move(staged->image);
    }
    return std::nullopt;
}
bool verifiedBackup(const std::string& backup,const std::string& source,const Bytes& before){
    auto slash=backup.find_last_of("/\\");
    if(slash==std::string::npos||backup.substr(slash+1)!="original.sav")return false;
    auto parent=backup.substr(0,slash);
    std::string error;auto raw=readHgssSaveFile(backup,error);
    const std::string marker="OPENWALKER-HGSS-VERIFIED-1\nsize=524288\nsource="+source+"\n";
    return raw&&*raw==before&&readBounded(pathJoin(parent,"verified.txt"),kMetaLimit)==Bytes(marker.begin(),marker.end());
}
std::string parentDirectory(std::string path){
    while(path.size()>1&&(path.back()=='/'||path.back()=='\\'))path.pop_back();
    const auto slash=path.find_last_of("/\\");
    if(slash==std::string::npos)return ".";
    if(slash==0||path[slash-1]==':')return path.substr(0,slash+1);
    return path.substr(0,slash);
}
bool syncBackup(const std::string& backup,const std::string& root){
    auto slash=backup.find_last_of("/\\");
    return slash!=std::string::npos&&flushDirectory(backup.substr(0,slash))&&flushDirectory(root)&&flushDirectory(parentDirectory(root));
}
// Numbered exclusive marker attempts avoid overwriting a torn marker after
// interruption. Any marker containing exact immutable metadata is sufficient;
// malformed marker files are never treated as authorization or a receipt.
bool hasMarker(const std::string& dir,const std::string& name,const Bytes& meta){
    for(unsigned i=0;i<16;++i)
        if(readBounded(pathJoin(dir,name+std::to_string(i)),kMetaLimit)==meta)return true;
    return false;
}
bool markerAttemptExists(const std::string& dir,const std::string& name){
    for(unsigned i=0;i<16;++i){
        Stat s{};
        if(pathStat(pathJoin(dir,name+std::to_string(i)).c_str(),&s)==0||errno!=ENOENT)return true;
    }
    return false;
}
bool durableMarker(const std::string& dir,const std::string& name,const Bytes& meta){
    for(unsigned i=0;i<16;++i){
        const auto path=pathJoin(dir,name+std::to_string(i));
        if(readBounded(path,kMetaLimit)!=meta)continue;
        Fd fd{rwOpen(path.c_str())};
        return fd.value>=0&&syncFile(fd.value)==0&&fd.close()&&flushDirectory(dir);
    }
    for(unsigned i=0;i<16;++i){
        const auto path=pathJoin(dir,name+std::to_string(i));
        Stat s{};if(pathStat(path.c_str(),&s)==0)continue;
        if(errno!=ENOENT)return false;
        if(writeVerified(path,meta))return flushDirectory(dir);
        // An I/O failure is not authorization to proceed.
        return false;
    }
    return false;
}

constexpr std::size_t kRollingBackups=10;

// Only directories this version created for a verified transaction are
// eligible. Exports, legacy copies, links, and unexpected entries are left
// alone. The journals outlive backup rotation and are never pruned here.
bool isOrdinaryPath(const std::string& path,bool wantDirectory){
#ifdef _WIN32
    const auto attrs=GetFileAttributesA(path.c_str());
    if(attrs==INVALID_FILE_ATTRIBUTES||(attrs&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    return bool(attrs&FILE_ATTRIBUTE_DIRECTORY)==wantDirectory;
#else
    Stat s{};
#if defined(__3DS__)
    // sdmc: is FAT and does not support symbolic links.
    if(pathStat(path.c_str(),&s)!=0)return false;
#else
    if(lstat(path.c_str(),&s)!=0)return false;
#endif
    return wantDirectory?directory(s):regular(s);
#endif
}
std::optional<std::vector<std::string>> listEntries(const std::string& dir){
    std::vector<std::string> names;
#ifdef _WIN32
    WIN32_FIND_DATAA entry{};
    const auto handle=FindFirstFileA(pathJoin(dir,"*").c_str(),&entry);
    if(handle==INVALID_HANDLE_VALUE)return std::nullopt;
    do {
        std::string name=entry.cFileName;
        if(name!="."&&name!="..")names.push_back(std::move(name));
    }while(FindNextFileA(handle,&entry));
    const bool ok=GetLastError()==ERROR_NO_MORE_FILES;
    FindClose(handle);
    if(!ok)return std::nullopt;
#else
    auto* handle=opendir(dir.c_str());
    if(!handle)return std::nullopt;
    for(;;){
        errno=0;
        const auto* entry=readdir(handle);
        if(!entry){
            const bool ok=errno==0;
            closedir(handle);
            if(!ok)return std::nullopt;
            break;
        }
        std::string name=entry->d_name;
        if(name!="."&&name!="..")names.push_back(std::move(name));
    }
#endif
    return names;
}
bool datedBackupName(const std::string& name){
    if(name.size()!=19)return false;
    for(std::size_t i=0;i<name.size();++i){
        if(i==8||i==15){if(name[i]!='-')return false;}
        else if(name[i]<'0'||name[i]>'9')return false;
    }
    return true;
}
std::string backupGroup(const std::string& source,const SavePreview& save){
    return source+"\n"+save.game+"\n"+save.trainerName+"\n"+std::to_string(save.tid)+":"+
        std::to_string(save.sid)+":"+std::to_string(save.gender)+":"+std::to_string(save.language);
}
void rotateBackups(const HgssTransaction& current,const std::string& backupRoot,
    const std::string& latest,const Bytes& image){
    if(!isOrdinaryPath(backupRoot,true))return;
    std::string error;const auto save=previewHgss(image.data(),image.size(),error);
    if(!save)return;
    const auto group=backupGroup(current.sourcePath,*save);
    const std::string verifiedText="OPENWALKER-HGSS-VERIFIED-1\nsize=524288\nsource="+current.sourcePath+"\n";
    const Bytes verifiedMarker(verifiedText.begin(),verifiedText.end());
    const auto latestParent=parentDirectory(latest);
    const auto latestName=latestParent.substr(latestParent.find_last_of("/\\")+1);
    Bytes owner;putString(owner,"OPENWALKER-BACKUP-OWNER-1");putString(owner,group);
    putString(owner,current.journalRoot);putString(owner,current.id);
    if(!writeVerified(pathJoin(latestParent,"rotation"),owner)||!flushDirectory(latestParent))return;
    auto names=listEntries(backupRoot);
    if(!names)return;
    std::sort(names->begin(),names->end(),std::greater<std::string>{});
    std::size_t rank=0;
    for(const auto& name:*names){
        if(!datedBackupName(name))continue;
        const auto dir=pathJoin(backupRoot,name);
        const auto backup=pathJoin(dir,"original.sav");
        const auto marker=pathJoin(dir,"verified.txt");
        const auto rotation=pathJoin(dir,"rotation");
        if(!isOrdinaryPath(dir,true)||!isOrdinaryPath(rotation,false)||
           !isOrdinaryPath(marker,false)||!isOrdinaryPath(backup,false))continue;
        const auto ownerRecord=readBounded(rotation,kMetaLimit);
        if(!ownerRecord)continue;
        Reader reader{*ownerRecord};
        if(reader.str()!="OPENWALKER-BACKUP-OWNER-1"||reader.str()!=group)continue;
        const auto journalRoot=reader.str(),id=reader.str();
        HgssTransaction t{id,current.sourcePath,journalRoot};
        if(!reader.ok||reader.pos!=ownerRecord->size()||!validTransaction(t))continue;
        const auto journal=pathJoin(journalRoot,id);
        const auto meta=readBounded(pathJoin(journal,"metadata"),kMetaLimit);
        std::string recordedBackup;
        if(!meta||!decodeMeta(*meta,t,recordedBackup)||recordedBackup!=backup||
           readBounded(pathJoin(journal,"ready"),kMetaLimit)!=meta)continue;
        Stat st{};
        if(pathStat(backup.c_str(),&st)!=0||st.st_size!=static_cast<decltype(st.st_size)>(kHgssSaveSize)||
           readBounded(marker,kMetaLimit)!=verifiedMarker)continue;
        ++rank;
        if(rank<=kRollingBackups||name>=latestName)continue;
        // Keep prepared or interrupted transactions indefinitely, even
        // after they age out of the ordinary rotation window.
        if(!hasMarker(journal,"intent-",*meta)||!hasMarker(journal,"committed-",*meta))continue;
        const auto entries=listEntries(dir);
        if(!entries||entries->size()!=3)continue;
        const auto before=readHgssSaveFile(pathJoin(journal,"before.sav"),error);
        if(!before||!verifiedBackup(backup,t.sourcePath,*before))continue;
        // Record exactly which already-committed evidence was intentionally
        // retired, so an unexpected missing backup is not silently accepted.
        if(!durableMarker(journal,"backup-retired-",*meta))continue;
        if(std::remove(backup.c_str())!=0)continue;
        std::remove(marker.c_str());std::remove(rotation.c_str());
#ifdef _WIN32
        _rmdir(dir.c_str());
#else
        rmdir(dir.c_str());
#endif
    }
    flushDirectory(backupRoot);
}
bool intentionallyRetiredBackup(const std::string& dir,const Bytes& meta){
    return hasMarker(dir,"intent-",meta)&&hasMarker(dir,"committed-",meta)&&
        hasMarker(dir,"backup-retired-",meta);
}
std::optional<Bytes> readDescriptor(int fd){
    Stat s{};
    if(fileStat(fd,&s)!=0||!regular(s)||s.st_size!=static_cast<decltype(s.st_size)>(kHgssSaveSize)||
       seekFile(fd,0)!=0)return std::nullopt;
    Bytes b(kHgssSaveSize);std::size_t n=0;
    while(n<b.size()){
        const auto got=readFile(fd,b.data()+n,std::min(kChunk,b.size()-n));
        if(got<0&&errno==EINTR)continue;
        if(got<=0||static_cast<std::size_t>(got)>b.size()-n)return std::nullopt;
        n+=static_cast<std::size_t>(got);
    }
    std::uint8_t extra{};decltype(readFile(fd,&extra,1)) got;
    do{got=readFile(fd,&extra,1);}while(got<0&&errno==EINTR);
    if(got!=0||fileStat(fd,&s)!=0||s.st_size!=static_cast<decltype(s.st_size)>(kHgssSaveSize))return std::nullopt;
    return b;
}
bool writeRange(int fd,const Bytes& after,std::size_t offset,std::size_t length){
    if(seekFile(fd,offset)!=static_cast<decltype(seekFile(fd,offset))>(offset))return false;
    const auto end=offset+length;
    while(offset<end){
        auto n=writeFile(fd,after.data()+offset,end-offset);
        if(n<0&&errno==EINTR)continue;
        if(n<=0||static_cast<std::size_t>(n)>end-offset)return false;
        offset+=static_cast<std::size_t>(n);
    }
    return true;
}
}
bool prepareHgssTransaction(const HgssTransaction& t,const std::string& backupDirectory,
    const Bytes& expected,const HgssRecipe& recipe,std::string& error){
    error.clear();
    if(!validTransaction(t)||!safePath(backupDirectory)||expected.size()!=kHgssSaveSize){
        error="Invalid local transaction identity or path.";return false;
    }
    auto after=replay(expected,recipe,error);
    if(!after||!makeHgssWritePlan(expected,*after,error))return false;
    auto current=readHgssSaveFile(t.sourcePath,error);
    if(!current||*current!=expected){error="Save changed since review.";return false;}
    current.reset();
    if(!ensureDirectory(t.journalRoot)){error="Cannot create the journal directory.";return false;}
    auto dir=pathJoin(t.journalRoot,t.id);
    if(mkDir(dir.c_str())!=0){error="Transaction already exists or cannot be reserved.";return false;}
    auto backup=createVerifiedHgssBackup(t.sourcePath,expected,backupDirectory,error);
    if(!backup||!verifiedBackup(*backup,t.sourcePath,expected)||!syncBackup(*backup,backupDirectory)){
        error="Independent backup could not be durably verified.";return false;
    }
    auto meta=encodeMeta(t,*backup,recipe);
    if(meta.size()>kMetaLimit||!writeVerified(pathJoin(dir,"before.sav"),expected)||
       !writeVerified(pathJoin(dir,"after.sav"),*after)||!writeVerified(pathJoin(dir,"metadata"),meta)){
        error="Journal snapshots could not be written and verified.";return false;
    }
    current=readHgssSaveFile(t.sourcePath,error);
    if(!current||*current!=expected){error="Save changed during preparation.";return false;}
    if(!writeVerified(pathJoin(dir,"ready"),meta)||!flushDirectory(dir)||!flushDirectory(t.journalRoot)||!flushDirectory(parentDirectory(t.journalRoot))){
        error="Journal preparation did not complete.";return false;
    }
    // Retention is best effort and can never make a verified save write
    // depend on deleting an older copy.
    rotateBackups(t,backupDirectory,*backup,expected);
    error.clear();return true;
}
std::optional<HgssTransaction> readHgssTransactionIdentity(const std::string& journalRoot,const std::string& id,std::string& error){
    HgssTransaction t{id,"placeholder",journalRoot};
    if(!validTransaction(t)){error="Invalid local journal identity.";return std::nullopt;}
    const auto dir=pathJoin(journalRoot,id);
    auto meta=readBounded(pathJoin(dir,"metadata"),kMetaLimit);
    if(!meta||readBounded(pathJoin(dir,"ready"),kMetaLimit)!=meta){error="Incomplete local journal.";return std::nullopt;}
    Reader reader{*meta};
    if(reader.str()!="OPENWALKER-HGSS-TRANSACTION-1"||reader.str()!=id){error="Wrong local journal identity.";return std::nullopt;}
    t.sourcePath=reader.str();std::string backup;
    if(!validTransaction(t)||!decodeMeta(*meta,t,backup)){error="Invalid local journal source identity.";return std::nullopt;}
    error.clear();return t;
}
bool hasHgssCommitReceipt(const HgssTransaction& t){
    if(!validTransaction(t))return false;
    const auto dir=pathJoin(t.journalRoot,t.id);
    auto meta=readBounded(pathJoin(dir,"metadata"),kMetaLimit);
    std::string backup;
    return meta&&decodeMeta(*meta,t,backup)&&readBounded(pathJoin(dir,"ready"),kMetaLimit)==meta
        &&hasMarker(dir,"intent-",*meta)&&hasMarker(dir,"committed-",*meta);
}
std::optional<HgssPreparedDeparture> inspectHgssDepartureJournal(const HgssTransaction& t,std::string& error){
    if(!validTransaction(t)){error="Invalid departure identity.";return std::nullopt;}
    const auto dir=pathJoin(t.journalRoot,t.id);
    auto meta=readBounded(pathJoin(dir,"metadata"),kMetaLimit);
    if(!meta||readBounded(pathJoin(dir,"ready"),kMetaLimit)!=meta){error="Incomplete departure journal.";return std::nullopt;}
    std::string backup;auto recipe=decodeMeta(*meta,t,backup);
    const auto* d=recipe?std::get_if<HgssDepartureRecipe>(&*recipe):nullptr;
    if(!d||!validRemote(*d)){error="Journal is not a valid departure.";return std::nullopt;}
    auto before=readHgssSaveFile(pathJoin(dir,"before.sav"),error),after=readHgssSaveFile(pathJoin(dir,"after.sav"),error);
    if(!before||!after||(!intentionallyRetiredBackup(dir,*meta)&&!verifiedBackup(backup,t.sourcePath,*before))){error="Missing verified departure snapshots or backup.";return std::nullopt;}
    auto staged=stageHgssDeparture(before->data(),before->size(),d->slot,d->course,error);
    if(!staged||staged->image!=*after){error="Departure replay differs from journal.";return std::nullopt;}
    error.clear();return HgssPreparedDeparture{*d,staged->binding,staged->companion};
}
namespace {
std::optional<Bytes> remoteDraftMeta(const HgssTransaction& t){
    if(!validTransaction(t))return {};
    const auto dir=pathJoin(t.journalRoot,t.id);
    auto meta=readBounded(pathJoin(dir,"metadata"),kMetaLimit);
    if(!meta||readBounded(pathJoin(dir,"ready"),kMetaLimit)!=meta)return {};
    std::string backup;
    auto recipe=decodeMeta(*meta,t,backup);
    const auto* dep=recipe?std::get_if<HgssDepartureRecipe>(&*recipe):nullptr;
    if(!dep||!dep->remote||!validRemote(*dep))return {};
    return meta;
}
}
HgssDraftState hgssDraftState(const HgssTransaction& t){
    const auto meta=remoteDraftMeta(t);
    if(!meta)return HgssDraftState::Unknown;
    const auto dir=pathJoin(t.journalRoot,t.id);
    // An uncertain retirement attempt must never permit transmission.
    if(markerAttemptExists(dir,"draft-retired-"))
        return hasMarker(dir,"draft-retired-",*meta)?HgssDraftState::Retired:HgssDraftState::RetirePending;
    if(markerAttemptExists(dir,"draft-exposed-")||markerAttemptExists(dir,"intent-")||
       markerAttemptExists(dir,"committed-"))return HgssDraftState::Exposed;
    return hasMarker(dir,"draft-fresh-",*meta)?HgssDraftState::Fresh:HgssDraftState::Unknown;
}
bool markHgssDraftFresh(const HgssTransaction& t){
    const auto meta=remoteDraftMeta(t);
    if(!meta)return false;
    const auto dir=pathJoin(t.journalRoot,t.id);
    if(markerAttemptExists(dir,"draft-exposed-")||markerAttemptExists(dir,"draft-retired-")||
       markerAttemptExists(dir,"intent-")||markerAttemptExists(dir,"committed-"))return false;
    return durableMarker(dir,"draft-fresh-",*meta);
}
bool markHgssDraftExposed(const HgssTransaction& t){
    const auto meta=remoteDraftMeta(t);
    if(!meta)return false;
    const auto dir=pathJoin(t.journalRoot,t.id);
    if(markerAttemptExists(dir,"draft-retired-"))return false;
    // Even a legacy draft gets the marker before any further offer. A torn
    // marker already prevents local abandonment; retry the durable write.
    return durableMarker(dir,"draft-exposed-",*meta);
}
bool retireHgssDraft(const HgssTransaction& t,std::string& error){
    const auto meta=remoteDraftMeta(t);
    if(!meta){error="Cannot verify the prepared wireless draft.";return false;}
    const auto dir=pathJoin(t.journalRoot,t.id);
    if(!hasMarker(dir,"draft-fresh-",*meta)||markerAttemptExists(dir,"draft-exposed-")||
       markerAttemptExists(dir,"intent-")||markerAttemptExists(dir,"committed-")){
        error="This draft may have reached another walker. Resume it instead.";return false;
    }
    if(hasMarker(dir,"draft-retired-",*meta)){
        if(!durableMarker(dir,"draft-retired-",*meta)){error="Could not flush retirement.";return false;}
        error.clear();return true;
    }
    if(!inspectHgssDepartureJournal(t,error))return false;
    auto before=readHgssSaveFile(pathJoin(dir,"before.sav"),error);
    auto current=readHgssSaveFile(t.sourcePath,error);
    if(!before||!current||*before!=*current){error="The original save changed. Resume the wireless transfer.";return false;}
    if(!durableMarker(dir,"draft-retired-",*meta)){error="Could not verify retirement. Retry starting over.";return false;}
    error.clear();return true;
}
HgssPublication publishHgssTransaction(const HgssTransaction& t,std::string& error,const HgssWriteObserver& observe,const HgssPublishGuard& guard){
    auto reject=[&](const char* why){error=why;return HgssPublication::Rejected;};
    auto pending=[&](const char* why){error=why;return HgssPublication::Pending;};
    auto boundary=[&](HgssWriteBoundary b){return !observe||observe(b);};
    error.clear();
    if(!validTransaction(t))return reject("Invalid transaction identity.");
    const auto dir=pathJoin(t.journalRoot,t.id);
    auto meta=readBounded(pathJoin(dir,"metadata"),kMetaLimit);
    if(!meta||readBounded(pathJoin(dir,"ready"),kMetaLimit)!=meta)return reject("Incomplete transaction preparation.");
    std::string backup;
    auto recipe=decodeMeta(*meta,t,backup);
    if(!recipe)return reject("Transaction identity or recipe does not match.");
    if(markerAttemptExists(dir,"draft-retired-"))return reject("The unused wireless draft was retired.");
    auto before=readHgssSaveFile(pathJoin(dir,"before.sav"),error);
    auto after=readHgssSaveFile(pathJoin(dir,"after.sav"),error);
    const bool backupRetired=intentionallyRetiredBackup(dir,*meta);
    if(!before||!after||(!backupRetired&&!verifiedBackup(backup,t.sourcePath,*before)))
        return reject("Transaction backup or snapshots are missing or changed.");
    auto calculated=replay(*before,*recipe,error);
    if(!calculated||*calculated!=*after)return reject("Journal snapshots do not match the native transaction.");
    calculated.reset();
    const auto* departure=std::get_if<HgssDepartureRecipe>(&*recipe);
    if(((departure&&departure->remote)||std::holds_alternative<HgssEmptyReturnRecipe>(*recipe)||
        std::holds_alternative<HgssCombinedReturnRecipe>(*recipe)||std::holds_alternative<HgssPortableReturnRecipe>(*recipe))&&!guard)
        return reject("Missing authenticated handoff or registration guard.");
    if(guard&&!guard(*recipe,*before,*after))
        return reject("Prepared native transaction does not match the authorized handoff.");
    auto plan=makeHgssWritePlan(*before,*after,error);
    if(!plan)return reject("Invalid journal publication ranges.");
    // A full readback after restart is not itself proof an earlier flush
    // succeeded. Flush private journal and backup files again before intent.
    auto flushExisting=[](const std::string& path){
        Fd fd{rwOpen(path.c_str())};return fd.value>=0&&syncFile(fd.value)==0&&fd.close();
    };
    const auto backupParent=backup.substr(0,backup.find_last_of("/\\"));
    if(!flushExisting(pathJoin(dir,"before.sav"))||!flushExisting(pathJoin(dir,"after.sav"))||
       !flushExisting(pathJoin(dir,"metadata"))||!flushExisting(pathJoin(dir,"ready"))||
       (!backupRetired&&(!flushExisting(backup)||!flushExisting(pathJoin(backupParent,"verified.txt"))||
       !flushDirectory(backupParent)||!flushDirectory(parentDirectory(backupParent))||
       !flushDirectory(parentDirectory(parentDirectory(backupParent)))))||!flushDirectory(dir)||
       !flushDirectory(t.journalRoot)||!flushDirectory(parentDirectory(t.journalRoot)))
        return reject("Journal or backup flush failed.");
    const bool intent=hasMarker(dir,"intent-",*meta);
    if(hasMarker(dir,"committed-",*meta)){
        if(!intent)return reject("Commit receipt lacks matching intent.");
        if(!durableMarker(dir,"intent-",*meta)||!durableMarker(dir,"committed-",*meta))return pending("Receipt could not be flushed.");
        error.clear();return HgssPublication::AlreadyCommitted;
    }
    // A torn receipt can only be created after full verified publication.
    // If the game was rolled back afterwards, never reapply that transaction.
    const bool receiptAttempt=markerAttemptExists(dir,"committed-");
    Fd fd{rwOpen(t.sourcePath.c_str())};
    if(fd.value<0)return reject("Cannot open the existing save for writing.");
    auto current=readDescriptor(fd.value);
    if(!current||(receiptAttempt&&*current!=*after)||(!intent&&*current!=*before)||
       (intent&&!compatibleHgssPartialWrite(*before,*after,*current)))return reject("Save conflicts with the prepared transaction; no write performed.");
    if(!durableMarker(dir,"intent-",*meta))return pending("Cannot durably record commit intent.");
    if(!boundary(HgssWriteBoundary::Intent))return pending("Interrupted after recording commit intent.");
    // Re-read after durable intent. Never compare only the file previously
    // opened by path: the descriptor being written must still match.
    current=readDescriptor(fd.value);
    if(!current||(receiptAttempt&&*current!=*after)||(!intent&&*current!=*before)||!compatibleHgssPartialWrite(*before,*after,*current))return reject("Save changed before writing.");
    if(*current!=*after){
        current.reset();
        for(unsigned i=0;i<2;++i){
            const auto& range=plan->ranges[i];
            for(std::size_t n=0;n<range.length;n+=kChunk){
                if(!writeRange(fd.value,*after,range.offset+n,std::min(kChunk,range.length-n)))
                    return pending("Inactive save body write incomplete.");
                if(!boundary(HgssWriteBoundary::BodyChunk))return pending("Interrupted during inactive save body write.");
            }
        }
        if(syncFile(fd.value)!=0)return pending("Inactive save bodies could not be flushed.");
        if(!boundary(HgssWriteBoundary::BodiesFlushed))return pending("Interrupted before save footers.");
        current=readDescriptor(fd.value);
        if(!current||!compatibleHgssPartialWrite(*before,*after,*current))
            return reject("Save conflict detected before footers; preserve journal and backup.");
        for(unsigned i=0;i<2;++i){
            const auto& r=plan->ranges[i];
            if(!std::equal(after->begin()+r.offset,after->begin()+r.offset+r.length,current->begin()+r.offset))
                return pending("Inactive body readback failed; no footers written.");
        }
        current.reset();
        for(unsigned i=2;i<4;++i){
            const auto& r=plan->ranges[i];
            if(!writeRange(fd.value,*after,r.offset,r.length))return pending("Inactive save footer write incomplete.");
            if(!boundary(HgssWriteBoundary::Footer))return pending("Interrupted during save footer write.");
        }
    }
    if(syncFile(fd.value)!=0)return pending("Save image could not be flushed.");
    current=readDescriptor(fd.value);
    if(!current||*current!=*after||!fd.close())return pending("Save readback or close failed.");
    // Reopen path after closing descriptor, detecting path replacement.
    current=readHgssSaveFile(t.sourcePath,error);
    if(!current||*current!=*after)return pending("Save path no longer matches the committed image.");
    if(!boundary(HgssWriteBoundary::ImageFlushed))return pending("Interrupted before completion receipt.");
    if(!durableMarker(dir,"committed-",*meta))return pending("Save verified but receipt not yet durable; retry same transaction.");
    error.clear();return HgssPublication::Committed;
}
}
