#include "asset_music.hpp"
#include <cstring>
namespace pwx::platform {
namespace {
unsigned le16(const unsigned char* b){return b[0]|unsigned(b[1])<<8;}
std::uint32_t le32(const unsigned char* b){return le16(b)|std::uint32_t(le16(b+2))<<16;}
bool valid(const std::string& path){
    auto* f=std::fopen(path.c_str(),"rb");
    if(!f)return false;
    WaveInfo info;
    const auto ok=inspectPickerWave(f,info);
    std::fclose(f);
    return ok;
}
}
bool inspectPickerWave(std::FILE* f,WaveInfo& out){
    out={};
    if(!f||std::fseek(f,0,SEEK_END))return false;
    const auto size=std::ftell(f);
    if(size<44||size>64*1024*1024||std::fseek(f,0,SEEK_SET))return false;
    const auto limit=static_cast<std::uint32_t>(size);
    unsigned char b[36]{};
    if(std::fread(b,1,12,f)!=12||std::memcmp(b,"RIFF",4)||std::memcmp(b+8,"WAVE",4)||le32(b+4)!=limit-8)return false;
    unsigned count=0,align=0;
    std::uint32_t dataBytes=0,offset=0,begin=0,end=0;
    WaveInfo w;
    for(std::uint32_t p=12;p<limit;){
        if(++count>1024||limit-p<8||std::fseek(f,p,SEEK_SET)||std::fread(b,1,8,f)!=8)return false;
        const auto n=le32(b+4);p+=8;
        if(n>limit-p||(n&1u)>limit-p-n)return false;
        if(!std::memcmp(b,"fmt ",4)){
            if(w.rate||n<16||std::fread(b,1,16,f)!=16||le16(b)!=1||le16(b+14)!=16)return false;
            w.channels=le16(b+2);w.rate=le32(b+4);align=le16(b+12);
            if((w.channels!=1&&w.channels!=2)||w.rate<8000||w.rate>96000||
               align!=w.channels*2||le32(b+8)!=w.rate*align)return false;
        }else if(!std::memcmp(b,"data",4)){
            if(offset||!n)return false;
            offset=p;dataBytes=n;
        }else if(!std::memcmp(b,"smpl",4)){
            if(n<36||std::fread(b,1,36,f)!=36)return false;
            const auto loops=le32(b+28);
            if(loops>64||loops>(n-36)/24)return false;
            for(unsigned i=0;i<loops;++i){
                if(std::fread(b,1,24,f)!=24)return false;
                if(!end&&!le32(b+4)&&!le32(b+16)){
                    begin=le32(b+8);end=le32(b+12)+1;
                    if(!end||begin>=end)return false;
                }
            }
        }
        p+=n+(n&1u);
    }
    if(!align||!offset||dataBytes%align)return false;
    w.offset=offset;w.frames=dataBytes/align;w.begin=begin;w.end=end?end:w.frames;
    if(w.end>w.frames||w.end-w.begin<256)return false;
    out=w;
    return true;
}
bool installPickerWave(const std::string& staged,const std::string& target){
    if(!valid(staged))return false;
    const auto backup=target+".previous";
    if(valid(target)){
        std::remove(backup.c_str());
        if(std::rename(target.c_str(),backup.c_str()))return false;
    }else std::remove(target.c_str());
    if(std::rename(staged.c_str(),target.c_str())){
        // A backup remains available even if the restore fails.
        std::rename(backup.c_str(),target.c_str());return false;
    }
    return true;
}
}
