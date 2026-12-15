#include "pwx/host/save_file.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace pwx::host {
namespace {
#ifdef _WIN32
using Stat=struct _stat64;
int readOpen(const char* p){return _open(p,_O_RDONLY|_O_BINARY|_O_NOINHERIT);}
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
std::optional<std::string> reserveBackupDirectory(const std::string& parent){
    const auto seconds=std::time(nullptr);
    if(seconds==static_cast<std::time_t>(-1))return std::nullopt;
    const auto* time=std::localtime(&seconds);
    char date[32]{};
    if(!time||!std::strftime(date,sizeof(date),"%Y%m%d-%H%M%S",time))return std::nullopt;
    for(unsigned n=0;n<1000;++n){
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
}
