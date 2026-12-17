#include "pwx/transport/handoff_file_store.hpp"
#include "pwx/transport/peer_file_journal.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <set>
#include <map>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <dirent.h>
#include <unistd.h>
#endif

namespace pwx::transport {
namespace {
using Bytes=std::vector<std::uint8_t>;
constexpr std::size_t limit=1024, attempts=4, envelopeHeader=73, envelopeTail=64;
constexpr std::size_t maxEnvelope=kHandoffMaxRecord+envelopeHeader+envelopeTail;
const std::string genesis(64,'0');
constexpr std::size_t chunk=16384;
#ifdef _WIN32
using Stat=struct _stat64;
int statPath(const char* p,Stat* s){return _stat64(p,s);}
int statFd(int fd,Stat* s){return _fstat64(fd,s);}
bool isDir(const Stat& s){return (s.st_mode&_S_IFMT)==_S_IFDIR;}
bool isFile(const Stat& s){return (s.st_mode&_S_IFMT)==_S_IFREG;}
int openRead(const char* p){return _open(p,_O_RDONLY|_O_BINARY|_O_NOINHERIT);}
int openSync(const char* p){return _open(p,_O_RDWR|_O_BINARY|_O_NOINHERIT);}
int openNew(const char* p){return _open(p,_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY|_O_NOINHERIT,_S_IREAD|_S_IWRITE);}
int closeFd(int fd){return _close(fd);}
int syncFd(int fd){return _commit(fd);}
int readFd(int fd,void* p,std::size_t n){return _read(fd,p,static_cast<unsigned>(n));}
int writeFd(int fd,const void* p,std::size_t n){return _write(fd,p,static_cast<unsigned>(n));}
int makeDir(const char* p){return _mkdir(p);}
#else
using Stat=struct stat;
int statPath(const char* p,Stat* s){
#ifdef __3DS__
    return stat(p,s);
#else
    return lstat(p,s);
#endif
}
int statFd(int fd,Stat* s){return fstat(fd,s);}
bool isDir(const Stat& s){return S_ISDIR(s.st_mode);}
bool isFile(const Stat& s){return S_ISREG(s.st_mode);}
int openRead(const char* p){return open(p,O_RDONLY|O_NONBLOCK
#if defined(O_NOFOLLOW) && !defined(__3DS__)
    |O_NOFOLLOW
#endif
);}
int openSync(const char* p){return open(p,O_RDWR|O_NONBLOCK
#if defined(O_NOFOLLOW) && !defined(__3DS__)
    |O_NOFOLLOW
#endif
);}
int openNew(const char* p){return open(p,O_WRONLY|O_CREAT|O_EXCL,0600);}
int closeFd(int fd){return close(fd);}
int syncFd(int fd){return fsync(fd);}
auto readFd(int fd,void* p,std::size_t n){return read(fd,p,n);}
auto writeFd(int fd,const void* p,std::size_t n){return write(fd,p,n);}
int makeDir(const char* p){return mkdir(p,0700);}
#endif
struct Fd{int n;~Fd(){if(n>=0)closeFd(n);}bool close(){auto old=n;n=-1;return closeFd(old)==0;}};
std::string join(const std::string& p,const std::string& name){return p+(p.back()=='/'||p.back()=='\\'?"":"/")+name;}
std::string parent(std::string p){
    while(p.size()>1&&(p.back()=='/'||p.back()=='\\'))p.pop_back();
    auto slash=p.find_last_of("/\\");
    if(slash==std::string::npos)return ".";
    if(slash==0||p[slash-1]==':')return p.substr(0,slash+1);
    return p.substr(0,slash);
}
bool flushDir(const std::string& p){
#if defined(__3DS__) || defined(_WIN32)
    (void)p;return true; // platform file flush, no portable directory fsync
#else
    Fd fd{open(p.c_str(),O_RDONLY|O_DIRECTORY)};
    return fd.n>=0&&syncFd(fd.n)==0&&fd.close();
#endif
}
bool flushFile(const std::string& p){
    Fd fd{openSync(p.c_str())};
    return fd.n>=0&&syncFd(fd.n)==0&&fd.close();
}
std::optional<Bytes> readBounded(const std::string& path,std::size_t max){
    Stat pathInfo{},info{};
    if(statPath(path.c_str(),&pathInfo)!=0||!isFile(pathInfo))return std::nullopt;
    Fd fd{openRead(path.c_str())};
    if(fd.n<0||statFd(fd.n,&info)!=0||!isFile(info)||info.st_size<0||static_cast<std::uint64_t>(info.st_size)>max)return std::nullopt;
    Bytes bytes(static_cast<std::size_t>(info.st_size));std::size_t pos=0;
    while(pos<bytes.size()){
        auto n=readFd(fd.n,bytes.data()+pos,std::min(chunk,bytes.size()-pos));
        if(n<0&&errno==EINTR)continue;
        if(n<=0||static_cast<std::size_t>(n)>bytes.size()-pos)return std::nullopt;
        pos+=static_cast<std::size_t>(n);
    }
    std::uint8_t extra{};decltype(readFd(fd.n,&extra,1)) n;
    do{n=readFd(fd.n,&extra,1);}while(n<0&&errno==EINTR);
    if(n!=0||!fd.close())return std::nullopt;
    return bytes;
}
bool writeExclusive(const std::string& path,const Bytes& bytes){
    Fd fd{openNew(path.c_str())};if(fd.n<0)return false;std::size_t pos=0;
    while(pos<bytes.size()){
        auto n=writeFd(fd.n,bytes.data()+pos,std::min(chunk,bytes.size()-pos));
        if(n<0&&errno==EINTR)continue;
        if(n<=0||static_cast<std::size_t>(n)>bytes.size()-pos)return false;
        pos+=static_cast<std::size_t>(n);
    }
    return syncFd(fd.n)==0&&fd.close()&&readBounded(path,bytes.size())==bytes;
}
bool safePath(const std::string& path){
    return !path.empty()&&path.size()<=4096&&std::all_of(path.begin(),path.end(),[](unsigned char c){return c>=32&&c!=127;});
}
bool zero(const HandoffDigest& d){return std::all_of(d.begin(),d.end(),[](auto x){return x==0;});}
bool sameOffer(const HandoffMessage& a,const HandoffMessage& b){
    return a.kind==b.kind&&a.walkId==b.walkId&&a.departureHash==b.departureHash&&
        a.documentHash==b.documentHash&&a.commitment==b.commitment&&a.cancelCommitment==b.cancelCommitment&&
        a.receiverToken==b.receiverToken&&a.proof==b.proof&&a.document==b.document;
}
bool sameRecord(const HandoffRecord& a,const HandoffRecord& b){
    return a.phase==b.phase&&a.secret==b.secret&&a.cancelSecret==b.cancelSecret&&a.receiverToken==b.receiverToken&&a.hostContextHash==b.hostContextHash&&sameOffer(a.offer,b.offer);
}
bool cancelled(HandoffPhase p){return p==HandoffPhase::HostCancelDone||p==HandoffPhase::WalkerCancelled;}
bool initial(PairSide side,HandoffPhase p){return side==PairSide::Sender?p==HandoffPhase::HostOffered:p==HandoffPhase::WalkerPrepared;}
bool transition(PairSide side,const std::optional<HandoffRecord>& prior,const HandoffRecord& next,const std::set<std::string>& ids){
    if(!prior)return initial(side,next.phase)&&!ids.count(next.offer.walkId);
    const auto& p=*prior;
    if(p.offer.walkId!=next.offer.walkId)return cancelled(p.phase)&&initial(side,next.phase)&&!ids.count(next.offer.walkId);
    if(!sameOffer(p.offer,next.offer)||p.hostContextHash!=next.hostContextHash)return false;
    if(side==PairSide::Sender){
        if(p.secret!=next.secret||p.cancelSecret!=next.cancelSecret||
           (!zero(p.receiverToken)&&p.receiverToken!=next.receiverToken))return false;
        switch(p.phase){
            case HandoffPhase::HostOffered:return next.phase==HandoffPhase::HostPrepared||
                (next.phase==HandoffPhase::HostCancelled&&zero(next.receiverToken));
            case HandoffPhase::HostPrepared:return next.phase==HandoffPhase::HostCommitIntent||next.phase==HandoffPhase::HostCancelled;
            case HandoffPhase::HostCommitIntent:return next.phase==HandoffPhase::HostCommitted;
            case HandoffPhase::HostCommitted:return next.phase==HandoffPhase::HostDone;
            case HandoffPhase::HostCancelled:return (!zero(p.receiverToken)&&next.phase==HandoffPhase::HostCancelDone)||
                (zero(p.receiverToken)&&!zero(next.receiverToken)&&next.phase==HandoffPhase::HostCancelled);
            default:return false;
        }
    }
    return p.receiverToken==next.receiverToken&&p.phase==HandoffPhase::WalkerPrepared&&
        (next.phase==HandoffPhase::WalkerActive||next.phase==HandoffPhase::WalkerCancelled);
}
std::string name(std::size_t i,const std::string& suffix){
    char prefix[10]{};std::snprintf(prefix,sizeof(prefix),"g%04u",static_cast<unsigned>(i));return std::string(prefix)+suffix;
}
struct Files {
    bool data=false;std::array<bool,attempts> commit{},skip{};
    bool any()const{return data||std::any_of(commit.begin(),commit.end(),[](bool b){return b;})||std::any_of(skip.begin(),skip.end(),[](bool b){return b;});}
};
bool registerName(std::vector<Files>& files,std::string n){
#if defined(_WIN32) || defined(__3DS__)
    // FAT short-name listings may normalize case even when the same path
    // was created lowercase. Lookups on these targets are case insensitive.
    for(auto& c:n)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
#endif
    if(n=="."||n=="..")return true;
    if(n.size()!=9&&n.size()!=8)return false;
    if(n[0]!='g'||n[5]!='.')return false;
    std::size_t i=0;for(unsigned k=1;k<=4;++k){if(n[k]<'0'||n[k]>'9')return false;i=i*10+static_cast<unsigned>(n[k]-'0');}
    if(i>=limit)return false;
    if(n.substr(5)==".dat"){if(files[i].data)return false;files[i].data=true;return true;}
    if(n.size()!=8||(n[6]!='c'&&n[6]!='s')||n[7]<'0'||n[7]>='0'+static_cast<int>(attempts))return false;
    auto& flags=n[6]=='c'?files[i].commit:files[i].skip;
    unsigned k=static_cast<unsigned>(n[7]-'0');if(flags[k])return false;flags[k]=true;return true;
}
bool list(const std::string& dir,std::vector<Files>& files){
#ifdef _WIN32
    struct _finddata_t info{};
    const auto handle=_findfirst(join(dir,"*").c_str(),&info);
    if(handle==-1)return errno==ENOENT;
    bool ok=true;do{if(!registerName(files,info.name)){ok=false;break;}}while(_findnext(handle,&info)==0);
    if(ok&&errno!=ENOENT)ok=false;
    return _findclose(handle)==0&&ok;
#else
    DIR* d=opendir(dir.c_str());if(!d)return false;
    bool ok=true;for(;;){errno=0;auto* entry=readdir(d);if(!entry){if(errno)ok=false;break;}
        if(!registerName(files,entry->d_name)){ok=false;break;}}
    return closedir(d)==0&&ok;
#endif
}
void put32(Bytes& bytes,std::uint32_t n){for(int i=3;i>=0;--i)bytes.push_back(static_cast<std::uint8_t>(n>>(i*8)));}
std::uint32_t get32(const std::uint8_t* p){std::uint32_t n=0;for(unsigned i=0;i<4;++i)n=(n<<8)|p[i];return n;}
std::optional<std::string> rawDigest(const Bytes& b){
    // A domain prefix permits hashing a zero-length torn file without
    // ambiguously hashing a different nonempty record.
    Bytes prefixed{'R'};prefixed.insert(prefixed.end(),b.begin(),b.end());
    return handoffSha256(prefixed.data(),prefixed.size());
}
std::optional<Bytes> envelope(PairSide side,std::size_t i,const std::string& chain,const HandoffRecord& r){
    auto record=encodeHandoffRecord(r);if(!record||chain.size()!=64)return std::nullopt;
    Bytes b{'O','W','F','1',static_cast<std::uint8_t>(side==PairSide::Sender?1:2)};
    put32(b,static_cast<std::uint32_t>(i));b.insert(b.end(),chain.begin(),chain.end());
    b.insert(b.end(),record->begin(),record->end());auto digest=handoffSha256(b.data(),b.size());if(!digest)return std::nullopt;
    b.insert(b.end(),digest->begin(),digest->end());return b;
}
enum class EnvelopeStatus{Torn, WrongChain, Valid};
EnvelopeStatus decodeEnvelope(const Bytes& b,PairSide side,std::size_t i,const std::string& chain,std::optional<HandoffRecord>& r){
    if(b.size()<envelopeHeader+envelopeTail)return EnvelopeStatus::Torn;
    const auto digest=handoffSha256(b.data(),b.size()-envelopeTail);
    if(!digest||!std::equal(digest->begin(),digest->end(),b.end()-envelopeTail))return EnvelopeStatus::Torn;
    if(b[0]!='O'||b[1]!='W'||b[2]!='F'||b[3]!='1'||b[4]!=(side==PairSide::Sender?1:2)||
       get32(b.data()+5)!=i||!std::equal(chain.begin(),chain.end(),b.begin()+9))return EnvelopeStatus::WrongChain;
    r=decodeHandoffRecord(b.data()+envelopeHeader,b.size()-envelopeHeader-envelopeTail);
    return r?EnvelopeStatus::Valid:EnvelopeStatus::WrongChain;
}
Bytes marker(bool committed,PairSide side,std::size_t i,const std::string& chain,const std::string& digest){
    Bytes b{'O','W','M','1',static_cast<std::uint8_t>(committed?'C':'S'),static_cast<std::uint8_t>(side==PairSide::Sender?1:2)};
    put32(b,static_cast<std::uint32_t>(i));b.insert(b.end(),chain.begin(),chain.end());b.insert(b.end(),digest.begin(),digest.end());return b;
}
constexpr std::size_t markerSize=138;
struct Scan {
    HandoffStoreStatus status=HandoffStoreStatus::Error;
    std::string error,chain=genesis,lastData,lastMarker;
    std::optional<HandoffRecord> current,tombstone,tail;
    std::set<std::string> ids;
    std::size_t next=0;
    Bytes tailBytes,tailMarker;
    Files tailFiles;
    bool tailCommit=false;
};
Scan scan(const std::string& dir,PairSide side,std::string_view find={}){
    Scan out;
    auto fail=[&](const char* why){out.error=why;out.status=HandoffStoreStatus::Error;return std::move(out);};
    if(!safePath(dir)||(side!=PairSide::Sender&&side!=PairSide::Receiver))return fail("Invalid private handoff storage path or role.");
    Stat st{};
    if(statPath(dir.c_str(),&st)!=0){
        if(errno==ENOENT){out.status=HandoffStoreStatus::Empty;return out;}
        return fail("Cannot inspect handoff storage.");
    }
    if(!isDir(st))return fail("Handoff storage is not a private directory.");
    std::vector<Files> files(limit);
    if(!list(dir,files))return fail("Cannot enumerate the bounded handoff journal.");
    std::size_t end=limit;while(end&&!files[end-1].any())--end;
    for(std::size_t i=0;i<end;++i){
        const auto& f=files[i];
        if(!f.data)return fail("Missing generation or detached handoff receipt.");
        auto raw=readBounded(join(dir,name(i,".dat")),maxEnvelope);
        if(!raw)return fail("Cannot read a handoff generation.");
        auto digest=rawDigest(*raw);if(!digest)return fail("Cannot hash generation.");
        auto cm=marker(true,side,i,out.chain,*digest),sm=marker(false,side,i,out.chain,*digest);
        bool hasC=false,hasS=false,validC=false,validS=false;
        std::string validMarker;
        for(unsigned k=0;k<attempts;++k){
            if(f.commit[k]){
                hasC=true;const auto path=join(dir,name(i,".c"+std::to_string(k)));
                auto m=readBounded(path,markerSize);if(!m)return fail("Unreadable commit marker.");
                if(*m==cm){validC=true;validMarker=path;}
                else if(m->size()>=cm.size()||!std::equal(m->begin(),m->end(),cm.begin()))
                    return fail("Corrupt commit marker (not a torn prefix).");
            }
            if(f.skip[k]){
                hasS=true;const auto path=join(dir,name(i,".s"+std::to_string(k)));
                auto m=readBounded(path,markerSize);if(!m)return fail("Unreadable skip marker.");
                if(*m==sm){validS=true;validMarker=path;}
                else if(m->size()>=sm.size()||!std::equal(m->begin(),m->end(),sm.begin()))
                    return fail("Corrupt skip marker (not a torn prefix).");
            }
        }
        if(hasC&&hasS)return fail("Conflicting commit and skip markers.");
        std::optional<HandoffRecord> candidate;
        const auto parsed=decodeEnvelope(*raw,side,i,out.chain,candidate);
        if(parsed==EnvelopeStatus::WrongChain)return fail("Generation belongs to another role, chain or invalid record.");
        if(parsed==EnvelopeStatus::Valid&&!transition(side,out.current,*candidate,out.ids))
            return fail("Invalid or replayed handoff phase transition.");
        if(validC){
            if(parsed!=EnvelopeStatus::Valid)return fail("Committed handoff generation is damaged.");
            // A later pending record must never hide this committed phase.
            out.current=std::move(candidate);out.ids.insert(out.current->offer.walkId);
            if(out.current->offer.walkId==find)out.tombstone=out.current;
        }else if(validS){
            if(parsed!=EnvelopeStatus::Torn)return fail("A valid generation cannot be skipped.");
        }else{
            // Only the final generation can be unfinished. A torn commit
            // marker must never permit skipping a possibly committed phase.
            if(i+1!=end||(hasC&&parsed!=EnvelopeStatus::Valid)||(hasS&&parsed==EnvelopeStatus::Valid))
                return fail("Damaged or non-terminal uncertain handoff generation.");
            out.status=HandoffStoreStatus::NeedsRecovery;out.error="Private handoff journal has an unfinished generation.";
            out.next=i;out.tail=std::move(candidate);out.tailBytes=std::move(*raw);out.tailFiles=f;
            out.tailCommit=parsed==EnvelopeStatus::Valid;out.tailMarker=out.tailCommit?std::move(cm):std::move(sm);
            return out;
        }
        const auto& sealed=validC?cm:sm;
        auto chain=handoffSha256(sealed.data(),sealed.size());if(!chain)return fail("Cannot hash sealed generation.");
        out.chain=*chain;out.next=i+1;out.lastData=join(dir,name(i,".dat"));out.lastMarker=std::move(validMarker);
    }
    out.status=out.current?HandoffStoreStatus::Ready:HandoffStoreStatus::Empty;return out;
}
bool seal(const std::string& dir,std::size_t i,bool commit,const Files& files,const Bytes& data){
    const auto& flags=commit?files.commit:files.skip;
    for(unsigned k=0;k<attempts;++k)if(!flags[k]){
        return writeExclusive(join(dir,name(i,std::string(commit?".c":".s")+std::to_string(k))),data)&&flushDir(dir)&&flushDir(parent(dir));
    }
    return false;
}
}
HandoffFileStore::HandoffFileStore(std::string directory,PairSide side):directory_(std::move(directory)),side_(side){}
HandoffStoreStatus HandoffFileStore::load(){
    auto s=scan(directory_,side_);
    // Readback after an uncertain prior fsync is not durability. Before
    // handing back any usable state, reflush the latest sealed generation.
    if((s.status==HandoffStoreStatus::Ready||s.status==HandoffStoreStatus::Empty)&&!s.lastData.empty()&&
       (!flushFile(s.lastData)||!flushFile(s.lastMarker)||!flushDir(directory_)||!flushDir(parent(directory_)))){
        s.status=HandoffStoreStatus::Error;s.error="Cannot verify durability of the latest generation.";
    }
    status_=s.status;error_=std::move(s.error);next_=s.next;chain_=std::move(s.chain);
    loaded_=status_==HandoffStoreStatus::Ready||status_==HandoffStoreStatus::Empty;
    current_=loaded_?std::move(s.current):std::nullopt;
    return status_;
}
HandoffStoreStatus HandoffFileStore::recoverTail(){
    auto s=scan(directory_,side_);
    if(s.status!=HandoffStoreStatus::NeedsRecovery)return load();
    // Explicit exclusive recovery: promote the intact candidate (including
    // intent or activation) or seal a torn never-committed tail as skipped.
    // Never mutate existing data or markers.
    if(!flushFile(join(directory_,name(s.next,".dat")))||
       readBounded(join(directory_,name(s.next,".dat")),maxEnvelope)!=s.tailBytes||
       !seal(directory_,s.next,s.tailCommit,s.tailFiles,s.tailMarker)){
        status_=HandoffStoreStatus::Error;error_="Cannot durably recover unfinished handoff generation.";loaded_=false;current_.reset();return status_;
    }
    return load();
}
bool HandoffFileStore::save(const HandoffRecord& record){
    auto fail=[&](const char* why){error_=why;status_=HandoffStoreStatus::Error;loaded_=false;current_.reset();return false;};
    if(!loaded_)return fail("Load or recover handoff storage before persisting.");
    auto s=scan(directory_,side_);
    if((s.status!=HandoffStoreStatus::Ready&&s.status!=HandoffStoreStatus::Empty)||s.next!=next_||s.chain!=chain_||
       s.current.has_value()!=current_.has_value()||(current_&&!sameRecord(*current_,*s.current)))
        return fail("Handoff journal changed or is uncertain; reload before continuing.");
    if(current_&&sameRecord(*current_,record))return true; // exact idempotent replay
    if(!transition(side_,current_,record,s.ids))return fail("Handoff record transition or walk ID is not allowed.");
    if(next_>=limit)return fail("Handoff journal capacity reached; preserve it for recovery.");
    auto bytes=envelope(side_,next_,chain_,record);if(!bytes)return fail("Invalid bounded private handoff record.");
    Stat st{};
    if(makeDir(directory_.c_str())!=0&&(errno!=EEXIST||statPath(directory_.c_str(),&st)!=0||!isDir(st)))
        return fail("Cannot reserve private handoff directory.");
    if(!flushDir(parent(directory_)))return fail("Cannot flush handoff directory creation.");
    const auto path=join(directory_,name(next_,".dat"));
    if(!writeExclusive(path,*bytes)||!flushDir(directory_))return fail("Handoff record write uncertain; recover before continuing.");
    auto digest=rawDigest(*bytes);if(!digest)return fail("Cannot hash private record.");
    const auto m=marker(true,side_,next_,chain_,*digest);
    if(!seal(directory_,next_,true,Files{},m))return fail("Handoff completion marker uncertain.");
    auto checked=scan(directory_,side_);
    if(checked.status!=HandoffStoreStatus::Ready||checked.next!=next_+1||!checked.current||!sameRecord(*checked.current,record))
        return fail("Handoff receipt readback failed.");
    current_=std::move(checked.current);chain_=std::move(checked.chain);next_=checked.next;status_=checked.status;error_.clear();return true;
}
std::optional<HandoffRecord> HandoffFileStore::cancelledTombstone(std::string_view id){
    auto s=scan(directory_,side_,id);
    if(!loaded_||s.next!=next_||s.chain!=chain_||s.status!=HandoffStoreStatus::Ready||!s.tombstone||!cancelled(s.tombstone->phase))return std::nullopt;
    return s.tombstone;
}
namespace {
constexpr std::size_t returnLimit=8192;
struct ReturnFiles {bool offer=false,receipt=false;};
std::string returnName(std::uint32_t sequence,ReturnKind kind){
    char prefix[12]{};std::snprintf(prefix,sizeof(prefix),"r%08x",static_cast<unsigned>(sequence));
    return std::string(prefix)+(kind==ReturnKind::Results?".offer":".receipt");
}
bool registerReturnName(std::map<std::uint32_t,ReturnFiles>& files,std::string n){
    if(n=="."||n=="..")return true;
#if defined(_WIN32) || defined(__3DS__)
    for(auto& c:n)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
#endif
    bool temp=n.size()>=4&&n.substr(n.size()-4)==".tmp";
    if(temp)n.resize(n.size()-4);
    if(n.size()<9||n[0]!='r')return false;
    std::uint32_t seq=0;
    for(unsigned i=1;i<=8;++i){
        const char c=n[i];if(!((c>='a'&&c<='f')||(c>='0'&&c<='9')))return false;
        seq=(seq<<4)|static_cast<unsigned>(c<='9'?c-'0':c-'a'+10);
    }
    bool isOffer=n.substr(9)==".offer",isReceipt=n.substr(9)==".receipt";
    if(!isOffer&&!isReceipt)return false;
    if(seq>=returnLimit)return false;
    if(temp)return true;
    auto& f=files[seq];auto& slot=isOffer?f.offer:f.receipt;
    if(slot)return false;slot=true;return true;
}
bool listReturns(const std::string& dir,std::map<std::uint32_t,ReturnFiles>& files){
#ifdef _WIN32
    struct _finddata_t info{};
    const auto handle=_findfirst(join(dir,"*").c_str(),&info);
    if(handle==-1)return errno==ENOENT;
    bool ok=true;do{if(!registerReturnName(files,info.name)){ok=false;break;}}while(_findnext(handle,&info)==0);
    if(ok&&errno!=ENOENT)ok=false;
    return _findclose(handle)==0&&ok;
#else
    DIR* d=opendir(dir.c_str());if(!d)return false;
    bool ok=true;for(;;){errno=0;auto* entry=readdir(d);if(!entry){if(errno)ok=false;break;}
        if(!registerReturnName(files,entry->d_name)){ok=false;break;}}
    return closedir(d)==0&&ok;
#endif
}
std::optional<ReturnMessage> readReturnFile(const std::string& dir,std::uint32_t seq,ReturnKind kind){
    const auto path=join(dir,returnName(seq,kind));
    auto raw=readBounded(path,kReturnFrameSize);
    if(!raw||!flushFile(path))return {};
    auto msg=decodeReturn(raw->data(),raw->size());
    return msg&&msg->kind==kind&&msg->emptySequence==seq?msg:std::nullopt;
}
bool sameReturn(const ReturnMessage& a,const ReturnMessage& b){
    const auto aa=encodeReturn(a),bb=encodeReturn(b);
    return aa&&bb&&aa==bb;
}
bool offerVerified(PairSide role,const HandoffRecord& root,const ReturnMessage* previous,const ReturnMessage& offer){
    if(role==PairSide::Sender)return previous?verifyEmptyReturnOffer(root,*previous,offer):verifyReturnOffer(root,offer);
    if(role!=PairSide::Receiver||offer.kind!=ReturnKind::Results)return false;
    const auto expected=previous?makeEmptyReturnOffer(root,*previous,offer.results):makeReturnOffer(root,offer.results);
    return expected&&sameReturn(offer,*expected);
}
bool receiptVerified(PairSide role,const HandoffRecord& root,const ReturnMessage* previous,
    const ReturnMessage& offer,const ReturnMessage& receipt){
    if(role==PairSide::Receiver)return previous?verifyEmptyReturnReceipt(root,*previous,offer,receipt):verifyReturnReceipt(root,offer,receipt);
    if(role!=PairSide::Sender)return false;
    // Compute the expected receipt without side effects. The caller has
    // separately checked/committed the durable native/SAF transaction.
    const ReturnCommit check=[](const auto&){return true;};
    const auto expected=previous?makeEmptyReturnReceipt(root,*previous,offer,check):makeReturnReceipt(root,offer,check);
    return expected&&sameReturn(receipt,*expected);
}
bool writeReturnFile(const std::string& path,const Bytes& bytes){
    const auto temp=path+".tmp";
    Stat st{};
    if(statPath(path.c_str(),&st)==0)return isFile(st)&&readBounded(path,bytes.size())==bytes&&
        flushFile(path)&&flushDir(parent(path));
    if(errno!=ENOENT)return false;
    // Temporary files alone are never authority to commit or award rewards.
    // A prior torn temporary can be discarded; exact durable final frames
    // may never be overwritten. Callers serialize this private store.
    if(statPath(temp.c_str(),&st)==0){
        if(!isFile(st)||std::remove(temp.c_str())!=0)return false;
    }else if(errno!=ENOENT)return false;
    if(!writeExclusive(temp,bytes))return false;
    if(statPath(path.c_str(),&st)==0||errno!=ENOENT||std::rename(temp.c_str(),path.c_str())!=0)return false;
    return readBounded(path,bytes.size())==bytes&&flushFile(path)&&flushDir(parent(path))&&flushDir(parent(parent(path)));
}
}
std::optional<std::vector<StoredReturnInterval>> ReturnFileHistory::inspect(const HandoffRecord& root,std::string& error) const{
    error.clear();std::vector<StoredReturnInterval> out;
    const auto fail=[&](const char* why)->std::optional<std::vector<StoredReturnInterval>>{error=why;return {};};
    if(!safePath(directory_)||(role_!=PairSide::Sender&&role_!=PairSide::Receiver))return fail("Invalid return history path or role.");
    Stat st{};
    if(statPath(directory_.c_str(),&st)!=0){
        if(errno==ENOENT)return out;
        return fail("Cannot inspect return history.");
    }
    if(!isDir(st))return fail("Return history is not a private directory.");
    std::map<std::uint32_t,ReturnFiles> files;
    if(!listReturns(directory_,files))return fail("Cannot enumerate return history.");
    for(const auto& [seq,flags]:files){
        if(seq!=out.size()||!flags.offer||(!out.empty()&&!out.back().receipt))
            return fail("Missing or detached registered return interval.");
        auto offer=readReturnFile(directory_,seq,ReturnKind::Results);
        const auto* predecessor=out.empty()?nullptr:&*out.back().receipt;
        if(!offer||!offerVerified(role_,root,predecessor,*offer))return fail("Stored return offer did not authenticate.");
        std::optional<ReturnMessage> receipt;
        if(flags.receipt){
            receipt=readReturnFile(directory_,seq,ReturnKind::Committed);
            if(!receipt||!receiptVerified(role_,root,predecessor,*offer,*receipt))return fail("Stored return receipt did not authenticate.");
        }
        out.push_back({std::move(*offer),std::move(receipt)});
    }
    if(!flushDir(directory_)||!flushDir(parent(directory_)))return fail("Cannot verify durability of return history.");
    return out;
}
bool ReturnFileHistory::remember(const HandoffRecord& root,const ReturnMessage& msg,std::string& error) const{
    auto history=inspect(root,error);if(!history)return false;
    const auto fail=[&](const char* why){error=why;return false;};
    if(msg.emptySequence>=returnLimit||msg.emptySequence>history->size())return fail("Return interval is out of sequence.");
    if(msg.emptySequence<history->size()){
        const auto& interval=(*history)[msg.emptySequence];
        if(msg.kind==ReturnKind::Results)return sameReturn(msg,interval.offer)||fail("Return offer differs from frozen results.");
        if(msg.kind!=ReturnKind::Committed)return fail("Invalid return message type.");
        if(interval.receipt)return sameReturn(msg,*interval.receipt)||fail("Return receipt differs from committed results.");
        // The only possible uncommitted entry is the final interval.
        const auto* previous=msg.emptySequence?&*(*history)[msg.emptySequence-1].receipt:nullptr;
        if(!receiptVerified(role_,root,previous,interval.offer,msg))return fail("Return receipt authentication failed.");
    }else{
        const auto* previous=history->empty()?nullptr:(history->back().receipt?&*history->back().receipt:nullptr);
        if(msg.kind!=ReturnKind::Results||(!history->empty()&&!previous)||
            !offerVerified(role_,root,previous,msg))return fail("Return offer has no matching committed predecessor.");
    }
    if(makeDir(directory_.c_str())!=0&&errno!=EEXIST)return fail("Cannot create return history.");
    Stat st{};if(statPath(directory_.c_str(),&st)!=0||!isDir(st))return fail("Invalid return history directory.");
    const auto raw=encodeReturn(msg);
    if(!raw||!writeReturnFile(join(directory_,returnName(msg.emptySequence,msg.kind)),*raw))return fail("Cannot durably store return frame.");
    return true;
}

namespace {
std::string peerHex(const PeerId& id){
    constexpr char hex[]="0123456789abcdef";std::string text;
    for(auto b:id){text+=hex[b>>4];text+=hex[b&15];}return text;
}
bool peerScope(std::string_view scope){
    return scope.size()==64&&std::all_of(scope.begin(),scope.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
std::string peerKey(std::int64_t day,const PeerId& peer){return "d"+std::to_string(day)+"-"+peerHex(peer);}
bool peerDirectory(const std::string& dir,bool create,std::string& error){
    if(!safePath(dir)){error="Invalid trainer journal path.";return false;}
    Stat st{};
    if(statPath(dir.c_str(),&st)!=0){
        if(errno==ENOENT&&!create)return true;
        if(errno!=ENOENT||makeDir(dir.c_str())!=0||statPath(dir.c_str(),&st)!=0){
            error="Cannot open trainer journal.";return false;
        }
    }
    if(!isDir(st)){error="Trainer journal is not a private directory.";return false;}
    return true;
}
std::optional<Bytes> peerRead(const std::string& path,std::size_t max,std::string& error){
    Stat st{};
    if(statPath(path.c_str(),&st)!=0){if(errno!=ENOENT)error="Cannot inspect trainer journal.";return {};}
    auto b=readBounded(path,max);
    if(!b||!flushFile(path)||!flushDir(parent(path))){error="Cannot verify trainer journal.";return {};}
    return b;
}
std::optional<Bytes> peerPayload(std::string_view scope,const PeerPacket& packet){
    auto wire=encodePeer(packet);
    if(!peerScope(scope)||!wire)return {};
    Bytes data{'O','W','P','J',1};
    data.insert(data.end(),scope.begin(),scope.end());
    data.insert(data.end(),wire->bytes.begin(),wire->bytes.begin()+wire->size);
    auto h=handoffSha256(data.data(),data.size());if(!h)return {};
    data.insert(data.end(),h->begin(),h->end());return data;
}
std::optional<PeerPacket> peerDecode(const Bytes& data,std::string& scope){
    constexpr std::size_t head=69,tail=64;
    if(data.size()<=head+tail||data.size()>head+tail+kPeerWireLimit||
       data[0]!='O'||data[1]!='W'||data[2]!='P'||data[3]!='J'||data[4]!=1)return {};
    scope.assign(data.begin()+5,data.begin()+head);
    if(!peerScope(scope))return {};
    const auto hash=handoffSha256(data.data(),data.size()-tail);
    if(!hash||!std::equal(hash->begin(),hash->end(),data.end()-tail))return {};
    return decodePeer(data.data()+head,data.size()-head-tail);
}
constexpr std::size_t peerMax=5+64+kPeerWireLimit+64;
}
std::optional<PeerId> PeerFileJournal::identity(std::string& error) const{
    error.clear();if(!peerDirectory(directory_,true,error))return {};
    const auto path=join(directory_,"identity");auto b=peerRead(path,80,error);
    if(!error.empty())return {};
    if(!b){
        auto id=newHandoffWalkId();if(!id){error="Unable to generate private walker identity.";return {};}
        Bytes bytes;
        const auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c-'a'+10;};
        for(std::size_t i=0;i<id->size();i+=2)bytes.push_back(std::uint8_t(digit((*id)[i])*16+digit((*id)[i+1])));
        auto hash=handoffSha256(bytes.data(),bytes.size());
        if(!hash){error="Cannot verify walker identity.";return {};}
        bytes.insert(bytes.end(),hash->begin(),hash->end());
        if(!writeReturnFile(path,bytes)){error="Cannot persist walker identity.";return {};}
        b=std::move(bytes);
    }
    PeerId id{};
    if(b->size()!=id.size()+64){error="Invalid saved walker identity.";return {};}
    const auto hash=handoffSha256(b->data(),id.size());
    if(!hash||!std::equal(hash->begin(),hash->end(),b->begin()+id.size())){error="Invalid saved walker identity.";return {};}
    std::copy_n(b->begin(),id.size(),id.begin());
    if(!validPeerId(id)){error="Invalid saved walker identity.";return {};}
    return id;
}
std::optional<PeerJournalEntry> PeerFileJournal::load(std::int64_t day,const PeerId& peer,std::string& error)const{
    error.clear();if(!validPeerId(peer)||!peerDirectory(directory_,false,error)){
        if(error.empty())error="Invalid trainer identity.";return {};
    }
    const auto base=join(directory_,peerKey(day,peer));
    auto offer=peerRead(base+".offer",peerMax,error);if(!error.empty())return {};
    auto approved=peerRead(base+".consent",peerMax,error);if(!error.empty())return {};
    auto receipt=peerRead(base+".committed",32,error);if(!error.empty())return {};
    if(!offer){
        if(approved||receipt)error="Detached trainer consent or receipt.";
        return {};
    }
    PeerJournalEntry entry;
    auto local=peerDecode(*offer,entry.scope);
    if(!local||local->record.trainer.id==peer){error="Invalid frozen local trainer packet.";return {};}
    entry.local=std::move(*local);
    if(approved){
        std::string scope;auto remote=peerDecode(*approved,scope);
        if(!remote||scope!=entry.scope||remote->record.trainer.id!=peer||
           !(entry.approved=makePeerExchangePair(entry.local,*remote))){
            error="Invalid trainer consent record.";return {};
        }
    }else if(receipt){error="Detached trainer receipt.";return {};}
    if(receipt){
        if(receipt->size()!=32||!std::equal(receipt->begin(),receipt->end(),entry.approved->digest.begin())){
            error="Trainer receipt did not match the frozen encounter.";return {};
        }
        entry.committed=true;
    }
    return entry;
}
std::optional<PeerPacket> PeerFileJournal::freeze(std::int64_t day,const PeerId& peer,std::string_view scope,
    const PeerPacket& candidate,std::string& error)const{
    error.clear();
    if(!peerScope(scope)||!candidate.valid()||candidate.record.trainer.id==peer||!validPeerId(peer)){
        error="Invalid trainer offer.";return {};
    }
    auto entry=load(day,peer,error);if(!error.empty())return {};
    if(entry){
        if(entry->local.record.trainer.id!=candidate.record.trainer.id||
            (entry->scope!=scope&&!entry->committed)){error="This encounter belongs to another saved walk.";return {};}
        return entry->local;
    }
    auto bytes=peerPayload(scope,candidate);
    if(!bytes||!peerDirectory(directory_,true,error)||!writeReturnFile(join(directory_,peerKey(day,peer))+".offer",*bytes)){
        if(error.empty())error="Cannot freeze trainer offer.";return {};
    }
    return candidate;
}
bool PeerFileJournal::approve(std::int64_t day,std::string_view scope,const PeerExchangePair& pair,std::string& error)const{
    const auto& peer=pair.remote.record.trainer.id;
    auto entry=load(day,peer,error);
    auto exact=makePeerExchangePair(pair.local,pair.remote);
    if(!entry||!exact||exact->digest!=pair.digest||(entry->scope!=scope&&!entry->committed)||
       peerPayload(entry->scope,entry->local)!=peerPayload(entry->scope,pair.local)){
        if(error.empty())error="Trainer offer was not the exact saved packet.";return false;
    }
    if(entry->approved){
        if(entry->approved->digest==pair.digest)return true;
        error="Trainer encounter differs from previously authorized offer.";return false;
    }
    auto bytes=peerPayload(entry->scope,pair.remote);
    if(!bytes||!writeReturnFile(join(directory_,peerKey(day,peer))+".consent",*bytes)){
        error="Could not store trainer consent.";return false;
    }
    return true;
}
bool PeerFileJournal::committed(std::int64_t day,std::string_view scope,const PeerExchangePair& pair,std::string& error)const{
    const auto& peer=pair.remote.record.trainer.id;
    auto entry=load(day,peer,error);
    if(!entry||!entry->approved||entry->approved->digest!=pair.digest||(entry->scope!=scope&&!entry->committed)){
        if(error.empty())error="Trainer reward did not match saved consent.";return false;
    }
    const Bytes bytes(pair.digest.begin(),pair.digest.end());
    if(!writeReturnFile(join(directory_,peerKey(day,peer))+".committed",bytes)){
        error="Could not store committed trainer receipt.";return false;
    }
    return true;
}

}
