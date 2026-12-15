#include "wifi_walk_store.hpp"
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>

namespace ow::wifi {
namespace {
bool hexId(const std::string& id){
    return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    });
}
std::string parent(const std::string& p){return p.substr(0,p.find_last_of('/'));}
bool syncDirectory(const std::string& p){
    int fd=open(p.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return false;
    bool ok=fsync(fd)==0;
    return close(fd)==0&&ok;
}
bool secureDir(const std::string& p){
    if(mkdir(p.c_str(),0700)!=0&&errno!=EEXIST)return false;
    struct stat st{};
    return lstat(p.c_str(),&st)==0&&S_ISDIR(st.st_mode)&&syncDirectory(parent(p));
}
bool exists(const std::string& p){
    struct stat st{};
    // Denied/inaccessible is never treated as an absent record.
    return lstat(p.c_str(),&st)==0||errno!=ENOENT;
}
}
std::mutex& storageMutex(){static std::mutex mutex;return mutex;}
std::string live(const std::string& root){return root+"/wifi-live";}
std::string folder(const std::string& root,const std::string& id){
    return hexId(id)?root+"/wifi-walks/"+id:std::string{};
}
bool retired(const std::string& root,const std::string& id){
    return !hexId(id)||(exists(root+"/wifi-retired/"+id)&&
        syncDirectory(root+"/wifi-retired")&&syncDirectory(root));
}
bool setup(const std::string& root){
    return secureDir(root+"/wifi-walks")&&secureDir(root+"/wifi-retired");
}
std::optional<Bytes> read(const std::string& file,std::size_t limit,std::string& error){
    error.clear();
    int fd=open(file.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0){if(errno!=ENOENT)error="Cannot read private wireless state.";return std::nullopt;}
    struct stat st{};
    if(fstat(fd,&st)!=0||!S_ISREG(st.st_mode)||st.st_size<=0||
       static_cast<std::uint64_t>(st.st_size)>limit){
        close(fd);error="Private wireless state is damaged.";return std::nullopt;
    }
    Bytes result(static_cast<std::size_t>(st.st_size));
    std::size_t done=0;
    while(done<result.size()){
        auto n=::read(fd,result.data()+done,result.size()-done);
        if(n<0&&errno==EINTR)continue;
        if(n<=0){close(fd);error="Private wireless state changed during read.";return std::nullopt;}
        done+=static_cast<std::size_t>(n);
    }
    std::uint8_t extra=0;
    ssize_t tail;
    do{tail=::read(fd,&extra,1);}while(tail<0&&errno==EINTR);
    if(close(fd)!=0||tail!=0){error="Private wireless state changed during read.";return std::nullopt;}
    return result;
}
bool writeOnce(const std::string& file,const Bytes& data){
    if(data.empty())return false;
    std::string error;
    const auto existing=read(file,data.size(),error);
    if(!error.empty()||(existing&&*existing!=data))return false;
    if(!existing){
        // A temporary write never freezes a return. Rename is the commit
        // boundary; verify both its exact bytes and parent durability.
        auto temp=file+".tmp";
        int fd=open(temp.c_str(),O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);
        if(fd<0)return false;
        std::size_t done=0;
        while(done<data.size()){
            auto n=::write(fd,data.data()+done,data.size()-done);
            if(n<0&&errno==EINTR)continue;
            if(n<=0){close(fd);return false;}
            done+=static_cast<std::size_t>(n);
        }
        const bool flushed=fsync(fd)==0;
        if(close(fd)!=0||!flushed||rename(temp.c_str(),file.c_str())!=0)return false;
    }
    int fd=open(file.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return false;
    const bool flushed=fsync(fd)==0;
    if(close(fd)!=0||!flushed||!syncDirectory(parent(file)))return false;
    return read(file,data.size(),error)==data;
}
bool persistSession(const std::string& root,const HandoffRecord& record){
    const auto p=folder(root,record.offer.walkId);
    if(p.empty()||exists(root+"/wifi-retired/"+record.offer.walkId)||!setup(root)||!secureDir(p))return false;
    const auto& doc=record.offer.document;
    return writeOnce(p+"/session.json",Bytes(doc.begin(),doc.end()));
}
Saved inspect(const std::string& root,bool recoverTail){
    HandoffFileStore store(live(root),PairSide::Receiver);
    auto status=store.load();
    if(status==HandoffStoreStatus::NeedsRecovery&&recoverTail)status=store.recoverTail();
    if(status==HandoffStoreStatus::Empty){
        if(exists(root+"/wifi-retired")&&(!syncDirectory(root+"/wifi-retired")||!syncDirectory(root)))
            return {State::Error,{},"Cannot verify private wireless retirement."};
        return {};
    }
    if(status==HandoffStoreStatus::NeedsRecovery)return {State::Recovery,{},store.error()};
    if(status!=HandoffStoreStatus::Ready||!store.current())return {State::Error,{},store.error()};
    auto record=store.current();
    if(record->phase==HandoffPhase::WalkerCancelled)return {};
    const auto p=folder(root,record->offer.walkId);
    std::string error;
    auto doc=read(p+"/session.json",pwx::kMaxSessionBytes,error);
    if(p.empty()||!doc||std::string_view(reinterpret_cast<const char*>(doc->data()),doc->size())!=record->offer.document)
        return {State::Error,{},"Wireless session document failed readback."};
    if(record->phase==HandoffPhase::WalkerPrepared)return {State::Prepared,std::move(record),{}};
    if(record->phase!=HandoffPhase::WalkerActive)return {State::Error,{},"Invalid wireless walker phase."};
    bool frozen=exists(p+"/return.offer")||exists(p+"/return.receipt");
    return {frozen?State::Frozen:State::Active,std::move(record),{}};
}
bool retire(const std::string& root,const std::string& id){
    if(!hexId(id)||!setup(root))return false;
    const auto target=root+"/wifi-retired/"+id;
    if(exists(target)||rename(live(root).c_str(),target.c_str())!=0)return false;
    return syncDirectory(root+"/wifi-retired")&&syncDirectory(root);
}
}
