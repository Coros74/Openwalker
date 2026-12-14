#include "pwx/host/save_preview.hpp"
#include "pwx/hgss/routes.hpp"
#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace pwx::host {
namespace {
constexpr std::size_t sectorSize=0x40000, generalSize=0xf628, storageOffset=0xf700,
    storageSize=0x12310, footerSize=16, pk4Size=136, boxStride=0x1000, walker=0xe5dc;
constexpr unsigned boxes=18, slots=30;
constexpr std::array<unsigned,494> growth{
#include "growth.inc"
};
constexpr std::array<const char*,24> payloadOrder{
    "ABCD","ABDC","ACBD","ADBC","ACDB","ADCB","BACD","BADC","CABD","DABC","CADB","DACB",
    "BCAD","BDAC","CBAD","DBAC","CDAB","DCAB","BCDA","BDCA","CBDA","DBCA","CDBA","DCBA"
};
static_assert(storageOffset+storageSize<=sectorSize && sectorSize*2==kHgssSaveSize);
static_assert((boxes-1)*boxStride+slots*pk4Size<=storageSize-footerSize);
unsigned u16(const std::uint8_t* p) noexcept {return unsigned(p[0]) | (unsigned(p[1])<<8);}
std::uint32_t u32(const std::uint8_t* p) noexcept {return u16(p)|(std::uint32_t(u16(p+2))<<16);}
unsigned crc(const std::uint8_t* bytes,std::size_t len) noexcept {
    unsigned c=0xffff;
    for(std::size_t i=0;i<len;++i) {
        c^=unsigned(bytes[i])<<8;
        for(unsigned bit=0;bit<8;++bit)c=((c<<1)^((c&0x8000)?0x1021:0))&0xffff;
    }
    return c;
}
struct Chunk { std::uint32_t counter,magic; };
std::optional<Chunk> validateChunk(const std::uint8_t* b,std::size_t size,unsigned index) noexcept {
    const auto* end=b+size-footerSize;
    const auto magic=u32(end+8);
    if(u32(end+4)!=size || (magic!=0x20060623 && magic!=0x20070903) ||
       u16(end+12)!=index || u16(end+14)!=crc(b,size-footerSize))return std::nullopt;
    return Chunk{u32(end),magic};
}
bool newer(std::uint32_t a,std::uint32_t b) noexcept {
    if(a==0 && b==0xffffffff)return true;
    if(a==0xffffffff && b==0)return false;
    return a>b;
}
char lcdGlyph(unsigned n) noexcept {
    constexpr unsigned starts[]{0x121,0x12b,0x145,0xa2,0xac,0xc6};
    constexpr char bases[]{'0','A','a','0','A','a'};
    constexpr unsigned counts[]{10,26,26,10,26,26};
    for(unsigned i=0;i<6;++i)if(n>=starts[i] && n-starts[i]<counts[i])
        return static_cast<char>(bases[i]+n-starts[i]);
    switch(n) {
    case 0x1: case 0x1de:return ' ';
    case 0x1ab:return '!'; case 0x1ac:return '?'; case 0x1ad:return ',';
    case 0x1ae:return '.'; case 0x1b1:return '/'; case 0x1b3:return '\'';
    case 0x1b9:return '('; case 0x1ba:return ')'; case 0x1bb:return 'M'; case 0x1bc:return 'F';
    case 0x1bd:return '+'; case 0x1be:return '-'; case 0x1c0:return '#';
    case 0x1c2:return '&'; case 0x1d0:return '@'; case 0x1e9:return '_';
    default:return '?';
    }
}
std::string lcdName(const std::uint8_t* p,unsigned size,std::string fallback) {
    std::string name;
    for(unsigned i=0;i<size;i+=2) {
        const auto c=u16(p+i);
        if(c==0 || c==0xffff)break;
        name+=lcdGlyph(c);
    }
    const auto start=name.find_first_not_of(' ');
    if(start==std::string::npos)return fallback;
    return name.substr(start,name.find_last_not_of(' ')-start+1);
}
unsigned experience(unsigned curve,unsigned n) noexcept {
    if(n<=1)return 0;
    const auto cube=n*n*n;
    switch(curve) {
    case 0:return cube;
    case 1:return 4*cube/5;
    case 2:return 5*cube/4;
    case 3:return 6*cube/5+100*n-15*n*n-140;
    case 4:
        if(n<=50)return cube*(100-n)/50;
        if(n<=68)return cube*(150-n)/100;
        if(n<=98)return cube*((1911-10*n)/3)/500;
        return cube*(160-n)/100;
    default:
        if(n<=15)return cube*((n+1)/3+24)/50;
        if(n<=36)return cube*(n+14)/50;
        return cube*(n/2+32)/50;
    }
}
enum class Record { Empty,Valid,Invalid };
Record boxed(const std::uint8_t* raw,BoxedPokemon& out,const char*& error) {
    if(std::all_of(raw,raw+pk4Size,[](auto p){return p==0;}))return Record::Empty;
    if(u16(raw+4)!=0){error="PK4 has an invalid or decrypted on-disk header";return Record::Invalid;}
    std::array<std::uint8_t,pk4Size> bytes{};
    std::array<std::uint8_t,pk4Size-8> shuffled{};
    const auto expected=u16(raw+6);
    std::uint32_t seed=expected;
    unsigned sum=0;
    for(unsigned i=0;i<shuffled.size();i+=2) {
        seed=seed*0x41c64e6du+0x6073u;
        const auto word=u16(raw+8+i)^(seed>>16);
        shuffled[i]=static_cast<std::uint8_t>(word);
        shuffled[i+1]=static_cast<std::uint8_t>(word>>8);
        sum+=word;
    }
    if((sum&0xffff)!=expected){error="PK4 checksum mismatch";return Record::Invalid;}
    const auto order=payloadOrder[((u32(raw)>>13)&31)%24];
    for(unsigned i=0;i<4;++i)std::copy_n(shuffled.data()+32*(order[i]-'A'),32,bytes.data()+8+32*i);
    const auto* d=bytes.data();
    const auto species=u16(d+8);
    if(species==0){
        if(std::all_of(shuffled.begin(),shuffled.end(),[](auto p){return p==0;}))return Record::Empty;
        error="empty PK4 contains unexpected data";return Record::Invalid;
    }
    if(species>=growth.size()){error="PK4 species outside HGSS range";return Record::Invalid;}
    const auto exp=u32(d+0x10);
    const auto curve=growth[species];
    if(exp>experience(curve,100)){error="PK4 experience exceeds species maximum";return Record::Invalid;}
    const unsigned gender=(d[0x40]>>1)&3;
    if(gender==3){error="PK4 gender is invalid";return Record::Invalid;}
    unsigned level=100;
    while(level>1 && exp<experience(curve,level))--level;
    unsigned form=d[0x40]>>3;
    if(species==493 && d[0x15]==121) {
        constexpr unsigned plateTypes[]{10,11,13,12,15,1,3,4,2,14,6,5,7,16,17,8};
        const auto item=u16(d+0xa);
        form=item>=298 && item<=313?plateTypes[item-298]:0;
    }
    out.species=species;out.level=level;out.form=form;out.gender=gender;
    out.shiny=(u16(raw)^u16(raw+2)^u16(d+0xc)^u16(d+0xe))<8;
    out.egg=(u32(d+0x38)&(std::uint32_t(1)<<30))!=0;
    out.name=lcdName(d+0x48,22,"SPECIES "+std::to_string(species));
    return Record::Valid;
}
void quote(std::string& out,std::string_view value) {
    out+='"';
    for(const auto ch:value) {
        if(ch=='"' || ch=='\\')out+='\\';
        if(static_cast<unsigned char>(ch)<32)out+='?';
        else out+=ch;
    }
    out+='"';
}
bool comma(std::string& out,bool first) { if(!first)out+=',';return false; }
void flag(std::string& out,bool v) {out+=v?"true":"false";}
void num(std::string& out,std::uint32_t v) {out+=std::to_string(v);}
void position(std::string& out,BoxSlot p){out+="\"box\":";num(out,p.box);out+=",\"slot\":";num(out,p.slot);}
}

std::optional<SavePreview> previewHgss(const std::uint8_t* data,std::size_t size,std::string& error) {
    error.clear();
    if(!data || size!=kHgssSaveSize) {
        error="Expected a raw 512 KiB HeartGold or SoulSilver save (.sav), not a save state.";
        return std::nullopt;
    }
    SavePreview result;
    const std::uint8_t* general=nullptr;
    for(unsigned s=0;s<2;++s) {
        const auto* base=data+s*sectorSize;
        const auto g=validateChunk(base,generalSize,0);
        const auto b=validateChunk(base+storageOffset,storageSize,1);
        if(g && b && g->counter==b->counter && g->magic==b->magic &&
           (!general || newer(g->counter,result.counter))){
            general=base;result.sector=s;result.counter=g->counter;
        }
    }
    if(!general){error="No coherent HGSS save sector has valid general and storage checksums.";return std::nullopt;}
    if(general[0x80]!=7 && general[0x80]!=8){error="The trainer's game code is not HeartGold or SoulSilver.";return std::nullopt;}
    result.trainerName=lcdName(general+0x64,16,"TRAINER");
    result.game=general[0x80]==7?"HeartGold":"SoulSilver";
    result.tid=u16(general+0x74);result.sid=u16(general+0x76);
    result.gender=general[0x7c];result.language=general[0x7d];
    result.nativeState=u16(general+walker);result.originalBox=u16(general+walker+2);
    result.nativeCompanionPresent=std::any_of(general+walker+4,general+walker+4+pk4Size,
                                             [](auto p){return p!=0;});
    result.nativeCourse=u16(general+0xe6d4);
    result.steps=u32(general+0xe704);result.watts=u32(general+0xe708);
    const auto unlocks=u32(general+0xe70c);
    for(const auto& route:hgss::courses()) {
        result.routes.push_back({route.id,route.backgroundId,std::string(route.name)});
        if(unlocks&(std::uint32_t(1)<<route.id))result.unlockedRoutes.push_back(route.id);
    }
    const auto* storage=general+storageOffset;
    for(unsigned b=0;b<boxes;++b)for(unsigned s=0;s<slots;++s){
        BoxedPokemon mon{};
        mon.position={b+1,s+1};
        const char* why=nullptr;
        const auto kind=boxed(storage+b*boxStride+s*pk4Size,mon,why);
        if(kind==Record::Valid)result.pokemon.push_back(std::move(mon));
        else if(kind==Record::Invalid)result.invalidSlots.push_back({mon.position,why});
    }
    return result;
}

std::string previewHgssJson(const std::uint8_t* data,std::size_t size) {
    std::string err;
    const auto save=previewHgss(data,size,err);
    if(!save){std::string out="{\"ok\":false,\"error\":";quote(out,err);return out+'}';}
    const auto& s=*save;
    std::string out="{\"ok\":true,\"trainer\":{\"name\":";
    quote(out,s.trainerName);out+=",\"game\":";quote(out,s.game);
    out+=",\"tid\":";num(out,s.tid);out+=",\"sid\":";num(out,s.sid);
    out+=",\"gender\":";num(out,s.gender);out+=",\"language\":";num(out,s.language);
    out+="},\"walker\":{\"state\":";num(out,s.nativeState);
    out+=",\"native_companion_present\":";flag(out,s.nativeCompanionPresent);
    out+=",\"course\":";num(out,s.nativeCourse);out+=",\"original_box\":";num(out,s.originalBox);
    out+=",\"steps\":";num(out,s.steps);out+=",\"watts\":";num(out,s.watts);
    out+=",\"unlocked_routes\":[";
    bool first=true;
    for(auto id:s.unlockedRoutes){first=comma(out,first);num(out,id);}
    out+="]},\"sector\":";num(out,s.sector);out+=",\"counter\":";num(out,s.counter);
    out+=",\"pokemon\":[";first=true;
    for(const auto& m:s.pokemon){
        first=comma(out,first);out+='{';position(out,m.position);
        out+=",\"species\":";num(out,m.species);out+=",\"name\":";quote(out,m.name);
        out+=",\"level\":";num(out,m.level);out+=",\"form\":";num(out,m.form);
        out+=",\"gender\":";num(out,m.gender);out+=",\"shiny\":";flag(out,m.shiny);
        out+=",\"egg\":";flag(out,m.egg);out+='}';
    }
    out+="],\"invalid_slots\":[";first=true;
    for(const auto& i:s.invalidSlots){
        first=comma(out,first);out+='{';position(out,i.position);
        out+=",\"error\":";quote(out,i.error);out+='}';
    }
    out+="],\"routes\":[";first=true;
    for(const auto& r:s.routes){
        first=comma(out,first);out+="{\"id\":";num(out,r.id);out+=",\"name\":";quote(out,r.name);
        out+=",\"background_id\":";num(out,r.backgroundId);out+='}';
    }
    return out+"]}";
}
}
