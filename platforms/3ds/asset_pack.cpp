#include "asset_pack.hpp"
#include "asset_art.hpp"
#include "asset_music.hpp"
#include <minizip/unzip.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <sys/stat.h>
#include <vector>

namespace pwx::platform {
namespace {
constexpr unsigned maxMembers=20000,maxPath=240;
constexpr std::uint64_t maxArchive=128ull*1024*1024,maxMember=2ull*1024*1024,
    maxMusic=64ull*1024*1024;
constexpr std::string_view iconsName="walker.theme.json",soundName="native-sound-scores.json";
struct File {
    std::FILE* stream;
    ~File(){if(stream)std::fclose(stream);}
};
struct Zip {
    unzFile handle;
    ~Zip(){if(handle)unzClose(handle);}
};
struct EntryPath {std::string name;bool directory;bool explicitMember;};

std::string folded(std::string value) {
    for(auto& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    return value;
}
bool safePath(std::string_view name) {
    if(name.empty()||name.size()>maxPath)return false;
    for(const unsigned char c:name)
        if(c<32||c>126||std::string_view("\\:<>|?*\"").find(c)!=std::string_view::npos)return false;
    while(true) {
        const auto slash=name.find('/');
        auto part=name.substr(0,slash);
        if(part.empty()||part.back()=='.'||part.back()==' ')return false;
        const auto base=folded(std::string(part.substr(0,part.find('.'))));
        if(base=="con"||base=="prn"||base=="aux"||base=="nul"||
           (base.size()==4&&(base.compare(0,3,"com")==0||base.compare(0,3,"lpt")==0)&&
            base.back()>='1'&&base.back()<='9'))return false;
        if(slash==std::string_view::npos)return true;
        name.remove_prefix(slash+1);
    }
}
bool musicFile(std::string_view path) {
    auto p=path.substr(path.rfind('/')==std::string_view::npos?0:path.rfind('/')+1);
    return p=="pokewalker-menu.wav"||p=="pokewalker-menu.mp3";
}
bool readDoc(unzFile zip,std::uint64_t size,std::size_t limit,std::string& doc) {
    if(!size||size>limit||unzOpenCurrentFile(zip)!=UNZ_OK)return false;
    doc.resize(static_cast<std::size_t>(size));
    std::size_t n=0;
    while(n<doc.size()){
        const auto got=unzReadCurrentFile(zip,&doc[n],static_cast<unsigned>(doc.size()-n));
        if(got<=0)break;
        n+=static_cast<unsigned>(got);
    }
    char extra{};
    const auto tail=unzReadCurrentFile(zip,&extra,1);
    const auto closed=unzCloseCurrentFile(zip);
    return n==size&&tail==0&&closed==UNZ_OK;
}
bool validDoc(const NativeAssetPack& pack,std::string& error) {
    if(pack.icons.empty()&&pack.sounds.empty()&&pack.sprites.empty()&&pack.routes.empty()&&pack.boxes.empty()){
        error="No supported walker assets in this ZIP.";return false;
    }
    if(!validateNativeCatalogs(pack.sprites,pack.routes,pack.boxes)){error="Invalid walker art catalog.";return false;}
    if(!pack.icons.empty()&&!parseUiTheme(pack.icons,error)){
        error="Invalid icon theme: "+error;return false;
    }
    if(!pack.sounds.empty()&&!parseSoundTheme(pack.sounds,error)){
        error="Invalid sound theme: "+error;return false;
    }
    return true;
}
struct Position {unz_file_pos position{};std::uint64_t size=0;};
struct Components {
    bool music=false;
};
constexpr std::size_t legacyHeader=20,oldHeader=28,headerSize=32,maxStored=headerSize+kMaxUiThemeBytes+
    kMaxSoundThemeBytes+kNativeSpriteCatalogLimit+kNativeRouteCatalogLimit+kNativeBoxCatalogLimit;
void appendU32(std::string& value,std::uint32_t field){
    for(unsigned i=0;i<4;++i)value+=static_cast<char>((field>>(i*8))&255);
}
std::uint32_t getU32(const std::string& value,std::size_t off) {
    std::uint32_t result=0;
    for(unsigned i=0;i<4;++i)result|=static_cast<std::uint32_t>(
        static_cast<unsigned char>(value[off+i]))<<(i*8);
    return result;
}
std::uint32_t checksum(std::string_view value,std::uint32_t seed=0) {
    return crc32(seed,reinterpret_cast<const Bytef*>(value.data()),static_cast<uInt>(value.size()));
}
using Documents=std::array<std::string_view,5>;
std::string encodeHeader(const Documents& documents,std::uint32_t generation){
    std::string bytes="OWA3";
    appendU32(bytes,generation);
    for(const auto doc:documents)appendU32(bytes,static_cast<std::uint32_t>(doc.size()));
    auto crc=checksum(bytes);
    for(const auto doc:documents)crc=checksum(doc,crc);
    appendU32(bytes,crc);
    return bytes;
}
bool readSlot(const std::string& path,NativeAssetPack& pack,std::uint32_t& generation) {
    struct stat info{};
    if(stat(path.c_str(),&info)!=0||!S_ISREG(info.st_mode)||
       info.st_size<static_cast<long>(legacyHeader)||info.st_size>static_cast<long>(maxStored))return false;
    File file{std::fopen(path.c_str(),"rb")};
    if(!file.stream)return false;
    std::string header(legacyHeader,'\0');
    if(std::fread(header.data(),1,legacyHeader,file.stream)!=legacyHeader)return false;
    const bool colorFormat=header.compare(0,4,"OWA3")==0;
    const bool artFormat=colorFormat||header.compare(0,4,"OWA2")==0;
    if(!artFormat&&header.compare(0,4,"OWA1"))return false;
    if(artFormat){
        const auto extra=(colorFormat?headerSize:oldHeader)-legacyHeader;
        header.resize(legacyHeader+extra);
        if(std::fread(header.data()+legacyHeader,1,extra,file.stream)!=extra)return false;
    }
    const auto gen=getU32(header,4);
    const std::array<std::size_t,5> sizes{{getU32(header,8),getU32(header,12),
        artFormat?getU32(header,16):0,artFormat?getU32(header,20):0,colorFormat?getU32(header,24):0}};
    if(!gen||sizes[0]>kMaxUiThemeBytes||sizes[1]>kMaxSoundThemeBytes||
       sizes[2]>kNativeSpriteCatalogLimit||sizes[3]>kNativeRouteCatalogLimit||sizes[4]>kNativeBoxCatalogLimit||
       header.size()+sizes[0]+sizes[1]+sizes[2]+sizes[3]+sizes[4]!=static_cast<std::size_t>(info.st_size))return false;
    auto crc=checksum(std::string_view(header).substr(0,header.size()-4));
    NativeAssetPack result{};
    std::array<std::string*,5> doc{{&result.icons,&result.sounds,&result.sprites,&result.routes,&result.boxes}};
    for(unsigned i=0;i<doc.size();++i){
        doc[i]->resize(sizes[i]);
        if(sizes[i]&&std::fread(doc[i]->data(),1,sizes[i],file.stream)!=sizes[i])return false;
        crc=checksum(*doc[i],crc);
    }
    if(std::fgetc(file.stream)!=EOF||std::ferror(file.stream)||crc!=getU32(header,header.size()-4))return false;
    std::string error;
    if(!validDoc(result,error))return false;
    generation=gen;
    pack=std::move(result);
    return true;
}
}
bool readNativeAssetZip(const std::string& path,NativeAssetPack& pack,std::string& error,const std::string& waveStage) {
    const auto fail=[&](const char* message){error=message;return false;};
    error.clear();
    NativeAssetPack result{};
    struct stat info{};
    if(stat(path.c_str(),&info)!=0||!S_ISREG(info.st_mode)||info.st_size<22||
       static_cast<std::uint64_t>(info.st_size)>maxArchive)return fail("ZIP missing or larger than 128 MB.");
    Zip zip{unzOpen(path.c_str())};
    if(!zip.handle)return fail("Cannot open this ZIP.");
    unz_global_info global{};
    if(unzGetGlobalInfo(zip.handle,&global)!=UNZ_OK||!global.number_entry||global.number_entry>maxMembers)
        return fail("ZIP has no files or too many members.");
    if(unzGoToFirstFile(zip.handle)!=UNZ_OK)return fail("Cannot read ZIP file list.");
    std::map<std::string,EntryPath> paths;
    std::map<std::string,Components> roots;
    std::map<std::string,Position> files;
    std::uint64_t total=0;
    for(unsigned long i=0;i<global.number_entry;++i) {
        unz_file_info meta{};
        std::array<char,maxPath+2> nameBytes{};
        if(unzGetCurrentFileInfo(zip.handle,&meta,nameBytes.data(),nameBytes.size(),nullptr,0,nullptr,0)!=UNZ_OK||
           !meta.size_filename||meta.size_filename>=nameBytes.size())return fail("Invalid ZIP member name.");
        std::string name(nameBytes.data(),meta.size_filename);
        const bool directory=name.back()=='/';
        if(directory)name.pop_back();
        if(!safePath(name))return fail("ZIP contains an unsafe path.");
        const auto unixMode=(meta.external_fa>>16)&0170000u;
        if((unixMode&&unixMode!=(directory?0040000u:0100000u))||
           (meta.flag&0x2041u)||(meta.compression_method!=0&&meta.compression_method!=Z_DEFLATED)||
           (directory&&meta.uncompressed_size))return fail("Unsupported ZIP member type or compression.");
        if(meta.compressed_size>maxArchive||meta.uncompressed_size>(musicFile(name)?maxMusic:maxMember)||
           meta.uncompressed_size>maxArchive-total)return fail("ZIP exceeds expanded size limits.");
        total+=meta.uncompressed_size;

        // Include implied directories, so differently cased parents and
        // file-versus-directory collisions cannot alias on the FAT SD card.
        unsigned depth=0;
        for(std::size_t end=0;;) {
            const auto slash=name.find('/',end);
            const bool leaf=slash==std::string::npos;
            if(++depth>16||paths.size()>24000)return fail("ZIP directory structure is too large.");
            auto prefix=name.substr(0,slash);
            const bool dir=!leaf||directory;
            auto [where,inserted]=paths.emplace(folded(prefix),EntryPath{prefix,dir,leaf});
            if(!inserted) {
                auto& saved=where->second;
                if(saved.name!=prefix||saved.directory!=dir||(leaf&&saved.explicitMember))
                    return fail("ZIP contains duplicate or conflicting paths.");
                saved.explicitMember|=leaf;
            }
            if(leaf)break;
            end=slash+1;
        }

        if(!directory) {
            const auto p=name.find('/');
            const auto base=p==std::string::npos?std::string_view(name):std::string_view(name).substr(p+1);
            const auto scope=p==std::string::npos?std::string{}:name.substr(0,p);
            // Either root or exactly one wrapping folder. A root music
            // subfolder is part of the root, not a second pack.
            Position position;
            position.size=meta.uncompressed_size;
            if(unzGetFilePos(zip.handle,&position.position)!=UNZ_OK)return fail("Invalid ZIP index.");
            files.emplace(name,position);
            if(base==iconsName||base==soundName||base=="manifest.json"||
               base=="route-backgrounds.json")roots.try_emplace(scope);
            else if(base=="pokewalker-menu.wav"||base=="pokewalker-menu.mp3")
                roots[scope=="music"?std::string{}:scope].music=true;
            else if(base=="music/pokewalker-menu.wav"||base=="music/pokewalker-menu.mp3")
                roots[scope].music=true;
        }
        const auto next=unzGoToNextFile(zip.handle);
        if(next!=(i+1==global.number_entry?UNZ_END_OF_LIST_OF_FILE:UNZ_OK))
            return fail("Invalid ZIP file list.");
    }
    if(roots.empty())return fail("No OpenWalker components found in ZIP.");
    if(roots.size()!=1)return fail("ZIP contains multiple OpenWalker packs.");
    const auto& parts=roots.begin()->second;
    const auto root=roots.begin()->first;
    const auto prefix=root.empty()?std::string{}:root+"/";
    const auto present=[&](std::string_view key){
        return files.find(prefix+std::string(key))!=files.end();
    };
    const auto read=[&](std::string_view key,std::size_t limit,std::string& out) {
        if(!safePath(key))return false;
        const auto it=files.find(prefix+std::string(key));
        if(it==files.end())return false;
        auto member=it->second;
        return unzGoToFilePos(zip.handle,&member.position)==UNZ_OK &&
               readDoc(zip.handle,member.size,limit,out);
    };
    if(present(iconsName)&&!read(iconsName,kMaxUiThemeBytes,result.icons))return fail("Icon theme is corrupt or too large.");
    if(present(soundName)&&!read(soundName,kMaxSoundThemeBytes,result.sounds))return fail("Sound theme is corrupt or too large.");
    std::string manifest;
    if(present("manifest.json")){
        if(!read("manifest.json",1024*1024,manifest))return fail("Sprite manifest is corrupt or too large.");
        if(!compileNativeSprites(manifest,read,result.sprites,error)||
           !compileNativeBoxes(manifest,read,result.boxes,error))return false;
        if(result.sprites.empty()&&result.boxes.empty())result.ignoredArt=true;
    }
    if(present("route-backgrounds.json")){
        if(!read("route-backgrounds.json",1024*1024,manifest))return fail("Route manifest is corrupt or too large.");
        if(!compileNativeRoutes(manifest,read,result.routes,error))return false;
        if(result.routes.empty())result.ignoredArt=true;
    }
    result.ignoredMusic=parts.music;
    const bool rootWave=present("pokewalker-menu.wav");
    const bool nestedWave=present("music/pokewalker-menu.wav");
    if(!waveStage.empty()&&(rootWave||nestedWave)){
        if(rootWave&&nestedWave)return fail("ZIP contains multiple picker WAV tracks.");
        auto position=files.at(prefix+(rootWave?"pokewalker-menu.wav":"music/pokewalker-menu.wav"));
        if(unzGoToFilePos(zip.handle,&position.position)!=UNZ_OK||unzOpenCurrentFile(zip.handle)!=UNZ_OK)
            return fail("Cannot read picker WAV.");
        auto* wave=std::fopen(waveStage.c_str(),"wb");
        bool ok=wave!=nullptr;
        std::array<char,16384> buffer{};
        auto left=position.size;
        while(ok&&left){
            const auto n=unzReadCurrentFile(zip.handle,buffer.data(),static_cast<unsigned>(std::min<std::uint64_t>(left,buffer.size())));
            if(n<=0||static_cast<std::uint64_t>(n)>left){ok=false;break;}
            ok=std::fwrite(buffer.data(),1,n,wave)==static_cast<std::size_t>(n);
            left-=n;
        }
        char extra{};
        if(ok&&unzReadCurrentFile(zip.handle,&extra,1)!=0)ok=false;
        if(unzCloseCurrentFile(zip.handle)!=UNZ_OK)ok=false;
        if(wave&&std::fclose(wave)!=0)ok=false;
        wave=ok?std::fopen(waveStage.c_str(),"rb"):nullptr;
        WaveInfo info;
        result.stagedMusic=wave&&inspectPickerWave(wave,info);
        if(wave)std::fclose(wave);
        if(!result.stagedMusic)std::remove(waveStage.c_str());
        result.ignoredMusic=!result.stagedMusic;
    }
    if((!result.stagedMusic||!result.icons.empty()||!result.sounds.empty()||
        !result.sprites.empty()||!result.routes.empty()||!result.boxes.empty())&&!validDoc(result,error)){
        if(parts.music)error="Picker music needs a 16-bit PCM WAV.";
        std::remove(waveStage.c_str());return false;
    }
    pack=std::move(result);
    return true;
}
bool NativeAssetStore::load() {
    active_={};generation_=0;slot_=0;
    bool found=false;
    for(unsigned slot=0;slot<2;++slot){
        std::uint32_t generation=0;
        NativeAssetPack value;
        if(readSlot(base_+"."+std::to_string(slot),value,generation)&&generation>generation_){
            active_=std::move(value);generation_=generation;slot_=slot;found=true;
        }
    }
    return found;
}
bool NativeAssetStore::install(const NativeAssetPack& pack,std::string& error) {
    error.clear();
    if(!validDoc(pack,error))return false;
    if(generation_==std::numeric_limits<std::uint32_t>::max()){error="Asset storage counter full.";return false;}
    const auto prefer=[](const std::string& newer,const std::string& older)->std::string_view{
        return newer.empty()?older:newer;
    };
    const Documents docs{{prefer(pack.icons,active_.icons),prefer(pack.sounds,active_.sounds),
        prefer(pack.sprites,active_.sprites),prefer(pack.routes,active_.routes),prefer(pack.boxes,active_.boxes)}};
    const auto target=1-slot_;
    const auto next=generation_+1;
    const auto header=encodeHeader(docs,next);
    const auto path=base_+"."+std::to_string(target);
    auto* file=std::fopen(path.c_str(),"wb");
    if(!file){error="Cannot write asset settings to SD.";return false;}
    bool ok=std::fwrite(header.data(),1,header.size(),file)==header.size();
    for(const auto doc:docs)
        if(ok&&!doc.empty())ok=std::fwrite(doc.data(),1,doc.size(),file)==doc.size();
    if(std::fflush(file)!=0)ok=false;
    if(std::fclose(file)!=0)ok=false;
    NativeAssetPack verified;
    std::uint32_t generation=0;
    if(!ok||!readSlot(path,verified,generation)||generation!=next||
       verified.icons!=docs[0]||verified.sounds!=docs[1]||verified.sprites!=docs[2]||verified.routes!=docs[3]||verified.boxes!=docs[4]){
        error="Could not verify asset settings on SD.";return false;
    }
    active_=std::move(verified);slot_=target;generation_=next;
    return true;
}
}
