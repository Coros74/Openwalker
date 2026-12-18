#include "pwx/host/hgss_species.hpp"
#include "pwx/host/save_preview.hpp"
#include "pwx/hgss/routes.hpp"
#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <stdexcept>
#include <map>
#include <set>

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
bool safeTrainerGlyph(unsigned c) noexcept {
    return c==0x1ac||lcdGlyph(c)!='?';
}
unsigned stockAvatar(unsigned avatar,bool female) noexcept {
    constexpr unsigned classes[2][8]{{3,5,11,31,50,51,62,70},{6,7,13,14,35,37,42,63}};
    const auto& row=classes[female];
    return std::find(std::begin(row),std::end(row),avatar)!=std::end(row)?avatar:row[0];
}
unsigned stockFormLimit(unsigned species) noexcept {
    switch(species) {
    case 201:return 28; // Unown
    case 351:case 386:return 4;
    case 412:case 413:return 3;
    case 479:return 6;
    case 172:case 421:case 422:case 423:case 487:return 2;
    default:return 1;
    }
}
bool stockLanguage(unsigned lang) noexcept {
    return lang>=1&&lang<=8&&lang!=6;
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
using Pk4=std::array<std::uint8_t,pk4Size>;
void put16(std::uint8_t* p,unsigned v) noexcept {
    p[0]=static_cast<std::uint8_t>(v);p[1]=static_cast<std::uint8_t>(v>>8);
}
void put32(std::uint8_t* p,std::uint32_t v) noexcept {
    put16(p,v);put16(p+2,v>>16);
}
constexpr std::array<std::array<unsigned,2>,494> types{{
#include "types.inc"
}};
Record decodeRecord(const std::uint8_t* raw,Pk4& bytes,const char*& error) {
    if(std::all_of(raw,raw+pk4Size,[](auto p){return p==0;}))return Record::Empty;
    if(u16(raw+4)!=0){error="PK4 has an invalid or decrypted on-disk header";return Record::Invalid;}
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
    std::copy_n(raw,8,bytes.data());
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
    return Record::Valid;
}
Record boxed(const std::uint8_t* raw,BoxedPokemon& out,const char*& error) {
    Pk4 bytes{};
    auto result=decodeRecord(raw,bytes,error);
    if(result!=Record::Valid)return result;
    const auto* d=bytes.data();
    const auto species=u16(d+8);
    const auto exp=u32(d+0x10);
    const auto curve=growth[species];
    const unsigned gender=(d[0x40]>>1)&3;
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
    out.heldItem=u16(d+0xa);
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
        result.routes.push_back({route.id,route.backgroundId,std::string(route.name),std::string(route.description)});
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

PeerExtensions snapshotHgssTrainerRecords(const std::uint8_t* data,std::size_t size){
    PeerExtensions records;
    std::string error;
    auto save=previewHgss(data,size,error);
    if(!save||save->language!=2||save->gender>1)return records;
    const auto* g=data+save->sector*sectorSize;
    const auto party=u32(g+0x9c);
    if(!party||party>6)return records;
    std::array<std::uint8_t,0x180> record{};
    put32(record.data(),u32(g+0x74));
    record[4]=static_cast<std::uint8_t>(stockAvatar(g[0x7f],g[0x7c]!=0));record[5]=g[0x7d];record[6]=g[0x80];record[7]=g[0x7c];
    const auto nativeName=[](std::uint8_t* dst,const std::uint8_t* src,unsigned count,unsigned maxChars){
        bool end=false;
        for(unsigned i=0;i<count;++i){
            auto value=i<maxChars?u16(src+2*i):0xffff;
            if(!value||value==0xffff)end=true;
            put16(dst+2*i,end?0xffff:safeTrainerGlyph(value)?value:0x1ac);
        }
    };
    nativeName(record.data()+8,g+0x64,8,7);
    // Stock, field-free defaults (bank 0295, entry 5). Do not publish
    // external mail template identifiers from a save without validation.
    for(unsigned n=0;n<3;++n){
        auto* mail=record.data()+0x18+n*8;
        put16(mail,4);put16(mail+2,5);put16(mail+4,0xffff);put16(mail+6,0xffff);
    }
    for(unsigned i=0;i<6;++i)for(unsigned n=0;n<10;++n)put16(record.data()+0x30+i*0x38+0x24+n*2,0xffff);
    unsigned used=0;
    for(unsigned i=0;i<party;++i){
        const auto* raw=g+0xa0+i*236;Pk4 mon{};const char* why=nullptr;
        if(decodeRecord(raw,mon,why)!=Record::Valid)continue;
        const auto* d=mon.data();
        if(u32(d+0x38)&0x40000000u)continue; // eggs do not participate in Trainer House
        const auto species=u16(d+8);auto form=unsigned(d[0x40]>>3);
        if(species==492)form=0; // native snapshot uses land Shaymin
        if(form>=stockFormLimit(species)||u16(d+0xa)>536||d[0x15]>123||!stockLanguage(d[0x17]))continue;
        bool movesValid=true;
        for(unsigned n=0;n<4;++n)if(u16(d+0x28+2*n)>467||d[0x34+n]>3)movesValid=false;
        if(!movesValid)continue;
        auto* out=record.data()+0x30+used*0x38;
        put16(out,species|(form<<11));put16(out+2,u16(d+0xa));
        std::copy_n(d+0x28,8,out+4);put32(out+0xc,u32(d+0xc));put32(out+0x10,u32(d));
        put32(out+0x14,u32(d+0x38)&0x3fffffff);
        std::copy_n(d+0x18,6,out+0x18);
        for(unsigned n=0;n<4;++n)out[0x1e]|=d[0x34+n]<<(n*2);
        out[0x1f]=d[0x17];out[0x20]=d[0x15];out[0x21]=d[0x14];
        unsigned level=100;
        while(level>1&&u32(d+0x10)<experience(growth[species],level))--level;
        out[0x22]=static_cast<std::uint8_t>(level);
        nativeName(out+0x24,d+0x48,10,10);++used;
    }
    if(used)records.append("hgss:trainer-house",1,record.data(),record.size());
    return records;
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
        out+=",\"species_name\":";quote(out,hgssSpeciesName(m.species));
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
        out+=",\"background_id\":";num(out,r.backgroundId);out+=",\"description\":";quote(out,r.description);out+='}';
    }
    return out+"]}";
}
namespace {
constexpr std::size_t outgoing=walker+4, courseOffset=0xe6d4, modifiedBoxes=0x12004;
using Identity=std::array<std::uint8_t,23>;
struct Image {
    const std::uint8_t* bytes;
    SavePreview preview;
    const std::uint8_t* general() const {return bytes+preview.sector*sectorSize;}
    const std::uint8_t* storage() const {return general()+storageOffset;}
};
Image checkedImage(const std::uint8_t* bytes,std::size_t size) {
    std::string why;
    auto preview=previewHgss(bytes,size,why);
    if(!preview)throw std::runtime_error(why);
    // No guessing whether a damaged boxed record is occupied or a duplicate.
    if(!preview->invalidSlots.empty())throw std::runtime_error("The PC contains an invalid record; native transfer refused.");
    return {bytes,std::move(*preview)};
}
Identity trainerIdentity(const std::uint8_t* general) {
    Identity id{};
    std::copy_n(general+0x64,20,id.data());
    std::copy_n(general+0x7c,2,id.data()+20);
    id[22]=general[0x80];
    return id;
}
std::size_t boxOffset(BoxSlot p) {
    if(p.box<1||p.box>boxes||p.slot<1||p.slot>slots)throw std::runtime_error("Invalid PC slot.");
    return (p.box-1)*boxStride+(p.slot-1)*pk4Size;
}
bool sameSlot(BoxSlot a,BoxSlot b) noexcept {return a.box==b.box&&a.slot==b.slot;}
bool samePokemon(const Pk4& a,const Pk4& b) noexcept {
    return u32(a.data())==u32(b.data())&&u16(a.data()+8)==u16(b.data()+8)&&
        u32(a.data()+0xc)==u32(b.data()+0xc);
}
std::vector<BoxSlot> findIdentity(const Image& image,const Pk4& mon) {
    std::vector<BoxSlot> found;
    for(const auto& m:image.preview.pokemon) {
        Pk4 candidate{};const char* why=nullptr;
        if(decodeRecord(image.storage()+boxOffset(m.position),candidate,why)!=Record::Valid)
            throw std::runtime_error("Invalid boxed record.");
        if(samePokemon(candidate,mon))found.push_back(m.position);
    }
    return found;
}
Pk4 checkedRecord(const std::uint8_t* raw) {
    Pk4 plain{};const char* why=nullptr;
    if(decodeRecord(raw,plain,why)!=Record::Valid || (u32(plain.data()+0x38)&(std::uint32_t(1)<<30)))
        throw std::runtime_error(why?why:"Selected slot is empty or an egg.");
    return plain;
}
Pk4 emptyRecord() {
    Pk4 raw{};std::uint32_t seed=0;
    for(unsigned i=8;i<pk4Size;i+=2){seed=seed*0x41c64e6du+0x6073u;put16(raw.data()+i,seed>>16);}
    return raw;
}
struct PendingImage {
    explicit PendingImage(const Image& i):input(i),
        general(i.general(),i.general()+generalSize),storage(i.storage(),i.storage()+storageSize){}
    const Image& input;
    std::vector<std::uint8_t> general,storage;
    std::vector<std::uint8_t> publish(const std::vector<unsigned>& dirty) {
        auto flags=u32(storage.data()+modifiedBoxes);
        for(unsigned b:dirty){
            if(b<1||b>boxes)throw std::runtime_error("Invalid modified box.");
            flags|=std::uint32_t(1)<<(b-1);
        }
        put32(storage.data()+modifiedBoxes,flags);
        auto newCounter=input.preview.counter+std::uint32_t(1);
        auto update=[&](std::vector<std::uint8_t>& v,unsigned index){
            auto* f=v.data()+v.size()-footerSize;
            put32(f,newCounter);put32(f+4,static_cast<std::uint32_t>(v.size()));
            put16(f+12,index);put16(f+14,crc(v.data(),v.size()-footerSize));
        };
        update(general,0);update(storage,1);
        std::vector<std::uint8_t> image(input.bytes,input.bytes+kHgssSaveSize);
        auto target=1-input.preview.sector;
        auto* dest=image.data()+target*sectorSize;
        std::copy(general.begin(),general.end(),dest);
        std::copy(storage.begin(),storage.end(),dest+storageOffset);
        auto verified=checkedImage(image.data(),image.size());
        if(verified.preview.sector!=target || verified.preview.counter!=newCounter ||
            trainerIdentity(verified.general())!=trainerIdentity(input.general()) ||
            !std::equal(general.begin(),general.end(),verified.general()) ||
            !std::equal(storage.begin(),storage.end(),verified.storage()))
            throw std::runtime_error("Staged image failed native sector verification.");
        return image;
    }
};
HgssCompanion describeCompanion(const std::uint8_t* raw,BoxSlot pos,const Pk4& plain) {
    HgssCompanion out{};
    out.display.position=pos;
    const char* why=nullptr;
    if(boxed(raw,out.display,why)!=Record::Valid)throw std::runtime_error("Invalid companion.");
    out.heldItem=u16(plain.data()+0xa);out.friendship=plain[0x14];
    auto pair=types[out.display.species];
    if(out.display.species==413&&(out.display.form==1||out.display.form==2))pair[1]=out.display.form==1?4:8;
    if(out.display.species==492&&out.display.form==1)pair[1]=2;
    if(out.display.species==493&&plain[0x15]==121)pair[0]=pair[1]=out.display.form;
    out.type1=pair[0];out.type2=pair[1];
    for(unsigned i=0;i<4;i++)out.moves[i]=u16(plain.data()+0x28+2*i);
    return out;
}
void validateBinding(const Image& image,const HgssWalkBinding& b) {
    boxOffset(b.original);
    if(b.priorState>1||b.priorBox>0xffff||b.priorCourse>0xffff||!hgss::course(b.course))
        throw std::runtime_error("Invalid stored walk binding.");
    if(std::uint32_t(image.preview.counter-b.departureCounter)>=0x80000000u)
        throw std::runtime_error("Current save counter predates departure.");
    if(trainerIdentity(image.general())!=b.trainerIdentity)
        throw std::runtime_error("Wrong trainer or game.");
    if(image.preview.nativeState!=2 || image.preview.nativeCourse!=b.course ||
        image.preview.originalBox!=b.original.box-1 ||
        !std::equal(b.originalPk4.begin(),b.originalPk4.end(),image.general()+outgoing))
        throw std::runtime_error("The native outgoing Pokémon does not match this walk.");
    auto original=checkedRecord(b.originalPk4.data());
    if(!findIdentity(image,original).empty())
        throw std::runtime_error("The outgoing Pokémon already exists in the PC.");
}
std::vector<BoxSlot> emptySlots(const Image& image,BoxSlot preferred,unsigned count) {
    std::vector<BoxSlot> result;
    if(!count)return result;
    auto consider=[&](BoxSlot p){
        Pk4 plain{};const char* why=nullptr;
        auto state=decodeRecord(image.storage()+boxOffset(p),plain,why);
        if(state==Record::Invalid)throw std::runtime_error("Invalid native PC record.");
        if(state==Record::Empty)result.push_back(p);
    };
    consider(preferred);
    for(unsigned b=0;b<boxes&&result.size()<count;++b)for(unsigned s=1;s<=slots&&result.size()<count;++s){
        BoxSlot p{1+(preferred.box-1+b)%boxes,s};
        if(!sameSlot(p,preferred))consider(p);
    }
    if(result.size()!=count)throw std::runtime_error("Not enough PC capacity; the entire walk remains active.");
    return result;
}
}
std::optional<HgssDeparture> stageHgssDeparture(const std::uint8_t* bytes,std::size_t size,
    BoxSlot selected,unsigned course,std::string& error) {
    try{
        error.clear();auto input=checkedImage(bytes,size);
        auto off=boxOffset(selected);
        if(input.preview.nativeState>1||input.preview.nativeCompanionPresent)
            throw std::runtime_error("Native Pokéwalker already has an outgoing Pokémon or unknown state.");
        if(std::find(input.preview.unlockedRoutes.begin(),input.preview.unlockedRoutes.end(),course)==input.preview.unlockedRoutes.end())
            throw std::runtime_error("Selected course is not unlocked.");
        auto* raw=input.storage()+off;auto plain=checkedRecord(raw);
        auto matches=findIdentity(input,plain);
        if(matches.size()!=1||!sameSlot(matches[0],selected))
            throw std::runtime_error("Selected Pokémon identity is duplicated in the PC.");
        HgssDeparture result{};
        auto& binding=result.binding;binding.trainerIdentity=trainerIdentity(input.general());
        std::copy_n(raw,pk4Size,binding.originalPk4.data());
        binding.original=selected;binding.course=course;binding.priorState=input.preview.nativeState;
        binding.priorBox=input.preview.originalBox;binding.priorCourse=input.preview.nativeCourse;
        binding.departureCounter=input.preview.counter+std::uint32_t(1);
        result.companion=describeCompanion(raw,selected,plain);
        PendingImage pending(input);
        put16(pending.general.data()+walker,2);put16(pending.general.data()+walker+2,selected.box-1);
        std::copy_n(raw,pk4Size,pending.general.data()+outgoing);
        put16(pending.general.data()+courseOffset,course);
        auto empty=emptyRecord();std::copy(empty.begin(),empty.end(),pending.storage.data()+off);
        result.image=pending.publish({selected.box});
        auto verified=checkedImage(result.image.data(),result.image.size());
        validateBinding(verified,binding);
        Pk4 check{};const char* why=nullptr;
        if(decodeRecord(verified.storage()+off,check,why)!=Record::Empty)
            throw std::runtime_error("Outbound identity ownership verification failed.");
        return result;
    }catch(const std::exception& ex){error=ex.what();return std::nullopt;}
}
std::optional<HgssRestored> stageHgssRecovery(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,std::string& error) {
    try{
        error.clear();auto input=checkedImage(bytes,size);
        validateBinding(input,binding);
        auto slots=emptySlots(input,binding.original,1);auto restored=slots[0];
        PendingImage pending(input);
        put16(pending.general.data()+walker,binding.priorState);put16(pending.general.data()+walker+2,binding.priorBox);
        std::fill_n(pending.general.data()+outgoing,pk4Size,0);
        put16(pending.general.data()+courseOffset,binding.priorCourse);
        std::copy(binding.originalPk4.begin(),binding.originalPk4.end(),pending.storage.data()+boxOffset(restored));
        HgssRestored result{pending.publish({restored.box}),restored};
        auto verified=checkedImage(result.image.data(),result.image.size());
        auto identity=findIdentity(verified,checkedRecord(binding.originalPk4.data()));
        if(verified.preview.nativeCompanionPresent || identity.size()!=1||!sameSlot(identity[0],restored)||
            !std::equal(binding.originalPk4.begin(),binding.originalPk4.end(),verified.storage()+boxOffset(restored)))
            throw std::runtime_error("Recovered ownership verification failed.");
        return result;
    }catch(const std::exception& ex){error=ex.what();return std::nullopt;}
}

namespace {
constexpr unsigned bag=0x644,dex=0x12b8,nationalDex=dex+0x337,stepOffset=0xe704,
    wattOffset=0xe708,unlockOffset=0xe70c,counterCap=9999999;
struct ItemMeta {unsigned pocket,reward;};
constexpr std::array<ItemMeta,537> itemMeta{{
#include "items.inc"
}};
struct Pocket {unsigned offset,count;};
constexpr std::array<Pocket,8> pockets{{
    {0x000,165},{0x294,50},{0x35c,101},{0x4f0,12},{0x520,40},{0x5c0,64},{0x6c0,24},{0x720,30}
}};
struct CaptureMeta {
    unsigned ratio,ability1,ability2,friendship;
    std::array<unsigned,11> name;
};
constexpr std::array<CaptureMeta,494> captureMeta{{
#include "capture_species.inc"
}};
constexpr std::array<unsigned,468> movePp{{
#include "capture_pp.inc"
}};
unsigned cap(unsigned item,unsigned pocket) noexcept {
    return pocket==1||(item>=420&&item<=427)?1:pocket==2?99:999;
}
Pk4 encodeRecord(Pk4 plain) {
    if(u16(plain.data()+4)!=0||u16(plain.data()+8)==0)throw std::runtime_error("Invalid plaintext record.");
    unsigned sum=0;
    for(unsigned i=8;i<pk4Size;i+=2)sum+=u16(plain.data()+i);
    put16(plain.data()+6,sum&0xffff);
    Pk4 raw{},shuffle{};
    std::copy_n(plain.data(),8,raw.data());
    const auto order=payloadOrder[((u32(plain.data())>>13)&31)%24];
    for(unsigned i=0;i<4;i++)std::copy_n(plain.data()+8+32*i,32,shuffle.data()+8+32*(order[i]-'A'));
    std::uint32_t seed=sum&0xffff;
    for(unsigned i=8;i<pk4Size;i+=2){seed=seed*0x41c64e6du+0x6073u;put16(raw.data()+i,u16(shuffle.data()+i)^(seed>>16));}
    if(checkedRecord(raw.data())!=plain)throw std::runtime_error("PK4 failed encryption verification.");
    return raw;
}
Pk4 rewardCompanion(const Pk4& raw,const HgssRewards& rewards, unsigned& fromLevel, unsigned& toLevel, unsigned& xpAdded) {
    auto plain=checkedRecord(raw.data());
    auto curve=growth[u16(plain.data()+8)];
    auto level=[&](unsigned exp){unsigned n=100;while(n>1&&exp<experience(curve,n))--n;return n;};
    unsigned before=u32(plain.data()+0x10),oldLevel=level(before);
    unsigned limit=experience(curve,rewards.uncappedXp?100:std::min(100u,oldLevel+1));
    unsigned after=static_cast<unsigned>(std::min<std::uint64_t>(limit,std::uint64_t(before)+rewards.steps)),newLevel=level(after);
    fromLevel=oldLevel;toLevel=newLevel;xpAdded=after>=before?after-before:0;
    unsigned f=plain[0x14];bool soothe=u16(plain.data()+0xa)==218, luxury=plain[0x83]==11;
    auto eggLocation=u16(plain.data()+0x7e),extended=u16(plain.data()+0x44);
    if(eggLocation==3002&&extended)eggLocation=extended;
    for(unsigned n=oldLevel;n<newLevel;n++){
        unsigned delta=(f<100?5:f<200?3:2)+unsigned(luxury)+unsigned(eggLocation==8);
        f=std::min(255u,f+(soothe?delta*150/100:delta));
    }
    if(rewards.friendshipRolls){
        unsigned delta=1+unsigned(luxury);
        if(soothe)delta=delta*150/100;
        f=std::min(255u,f+delta * (*rewards.friendshipRolls));
    }else if(rewards.steps>=5000)f=std::min(255u,f+1);
    put32(plain.data()+0x10,after);plain[0x14]=static_cast<std::uint8_t>(f);
    return encodeRecord(plain);
}
void applyBag(std::vector<std::uint8_t>& g,const hgss::Course& course,const HgssRewards& r) {
    std::array<std::vector<std::pair<unsigned,unsigned>>,8> adds;
    auto add=[&](unsigned item){
        if(item>=itemMeta.size()||!itemMeta[item].reward||itemMeta[item].pocket>=pockets.size()||
            std::none_of(course.items.begin(),course.items.end(),[&](auto rule){return rule.id==item;}))
            throw std::runtime_error("Reward item is not valid for the selected stock course.");
        auto& list=adds[itemMeta[item].pocket];
        auto known=std::find_if(list.begin(),list.end(),[&](auto p){return p.first==item;});
        if(known==list.end())list.emplace_back(item,1);else ++known->second;
    };
    for(auto i:r.items)add(i);
    for(auto i:r.friendGifts)add(i);
    for(unsigned p=0;p<pockets.size();p++){
        if(adds[p].empty())continue;
        auto off=bag+pockets[p].offset;
        std::vector<std::pair<unsigned,unsigned>> slots;
        std::set<unsigned> seen;
        for(unsigned i=0;i<pockets[p].count;i++){
            unsigned item=u16(g.data()+off+4*i),qty=u16(g.data()+off+4*i+2);
            if(item||qty){
                if(item>=itemMeta.size()||itemMeta[item].pocket!=p||!seen.insert(item).second||qty<1||qty>cap(item,p))
                    throw std::runtime_error("Invalid or duplicate native bag stack.");
            }
            slots.emplace_back(item,qty);
        }
        for(auto add:adds[p]){
            auto it=std::find_if(slots.begin(),slots.end(),[&](auto s){return s.first==add.first;});
            if(it==slots.end())it=std::find(slots.begin(),slots.end(),std::pair<unsigned,unsigned>{0,0});
            if(it==slots.end()||it->second+add.second>cap(add.first,p))
                throw std::runtime_error("Not enough bag capacity; walk remains active.");
            *it={add.first,it->second+add.second};
        }
        if(p==2||p==5)std::sort(slots.begin(),slots.end(),[](auto a,auto b){
            return (a.second==0)!=(b.second==0)?a.second!=0:a.first<b.first;
        });
        for(unsigned i=0;i<slots.size();i++){
            put16(g.data()+off+4*i,slots[i].first);put16(g.data()+off+4*i+2,slots[i].second);
        }
    }
}
void applyProgress(std::vector<std::uint8_t>& g,const HgssRewards& r){
    auto oldSteps=u32(g.data()+stepOffset),oldWatts=u32(g.data()+wattOffset);
    if(oldSteps>counterCap||oldWatts>counterCap||u32(g.data()+dex)!=0xbeefcafe||g[nationalDex]>1)
        throw std::runtime_error("Invalid native walker progression.");
    auto steps=std::min<std::uint32_t>(counterCap,oldSteps+r.steps),watts=std::min<std::uint32_t>(counterCap,oldWatts+r.watts);
    auto flags=u32(g.data()+unlockOffset);
    if(auto next=hgss::nextWattUnlock(flags,watts,g[nationalDex]!=0))flags|=std::uint32_t(1)<<*next;
    put32(g.data()+stepOffset,steps);put32(g.data()+wattOffset,watts);put32(g.data()+unlockOffset,flags);
}
std::uint32_t lcrng(std::uint32_t seed) noexcept {return seed*0x41c64e6du+0x6073u;}
unsigned genderForPid(std::uint32_t pid,unsigned ratio) noexcept {
    if(ratio==255)return 2;
    if(ratio==254)return 1;
    if(ratio==0)return 0;
    return unsigned((pid&255)<ratio);
}
std::optional<std::uint32_t> walkerPid(std::uint32_t id,unsigned nature,unsigned gender,unsigned ratio){
    auto ts=(id^(id>>16))&0xffff;
    std::uint32_t pid=((ts>>8)^255)<<24;
    pid=pid+nature-pid%25;
    if(ratio!=0&&ratio!=254&&ratio!=255&&genderForPid(pid,ratio)!=gender){
        auto low=pid&255;
        if(gender==0){pid+=25*((ratio-low)/25+1);if((pid&1)!=(nature&1))pid+=25;}
        else{if(low==ratio)return {};pid-=25*((low-ratio)/25+1);if((pid&1)!=(nature&1))pid-=25;}
    }
    if(genderForPid(pid,ratio)!=gender||pid%25!=nature||(ts^(pid>>16)^(pid&0xffff))<8||
        ((pid&0x00ffff00)!=0&&(pid&0x00ffff00)!=0x00ffff00))return {};
    return pid;
}
bool validDate(unsigned y,unsigned m,unsigned d){
    if(y<2000||y>2099||m<1||m>12||d<1)return false;
    constexpr unsigned days[]{31,28,31,30,31,30,31,31,30,31,30,31};
    return d<=days[m-1]+unsigned(m==2&&y%4==0);
}
std::vector<Pk4> generateCaptures(const Image& image,const HgssWalkBinding& b,const HgssRewards& r,const hgss::Course& course,
    bool joined=false,unsigned joiningNatureStart=0,std::optional<std::uint32_t> captureSeed={}){
    std::vector<Pk4> output;
    if(!joined&&r.captures.empty())return output;
    const auto* g=image.general();
    if(g[0x7d]!=2||g[0x7c]>1||r.encounterSeed>=86400||!validDate(r.year,r.month,r.day))
        throw std::runtime_error("Native catches require supported English HGSS, native seed and date.");
    const auto original=checkedRecord(b.originalPk4.data());
    auto c=describeCompanion(b.originalPk4.data(),b.original,original);
    auto encounters=hgss::selectEncounters(course,r.encounterSeed,static_cast<std::uint8_t>(c.type1),static_cast<std::uint8_t>(c.type2));
    auto trainer=u32(g+0x74);
    std::array<std::uint8_t,16> ot{};unsigned otCount=0;
    for(;otCount<8;otCount++){auto code=u16(g+0x64+2*otCount);if(code==0||code==0xffff)break;put16(ot.data()+2*otCount,code);}
    if(otCount<1||otCount>7)throw std::runtime_error("Invalid native trainer name.");
    put16(ot.data()+2*otCount,0xffff);
    auto seed=captureSeed.value_or(r.encounterSeed);for(unsigned i=0;i<3;i++)seed=lcrng(seed);
    const auto count=r.captures.size()+unsigned(joined);
    for(unsigned n=0;n<count;n++){
        const bool joining=joined&&n==r.captures.size();
        auto index=joining?2:r.captures[n];
        const auto nature=joining?joiningNatureStart:r.natureStarts[n];
        if(index>=3||nature>=24)throw std::runtime_error("Invalid capture index or host nature draw.");
        const auto& e=encounters[index];
        if(e.species>=captureMeta.size()||!e.species||e.form||e.shiny||e.level<1||e.level>100||!captureMeta[e.species].ability1)
            throw std::runtime_error("Unsupported capture species/form.");
        const auto& m=captureMeta[e.species];unsigned gender=m.ratio==255?2:e.gender;
        if(gender>2||(m.ratio==0&&gender!=0)||(m.ratio==254&&gender!=1)||
            (e.heldItem&&(e.heldItem>=itemMeta.size()||itemMeta[e.heldItem].pocket>=pockets.size())))
            throw std::runtime_error("Invalid captured gender or held item.");
        std::optional<std::uint32_t> pid;
        for(unsigned attempt=0;attempt<24;attempt++){
            auto candidate=walkerPid(trainer,(nature+attempt)%24,gender,m.ratio);
            if(!candidate||(*candidate==u32(original.data())&&e.species==u16(original.data()+8)&&trainer==u32(original.data()+0xc)))continue;
            pid=candidate;break;
        }
        if(!pid)throw std::runtime_error("No valid native capture PID.");
        seed=lcrng(seed);auto iv=(seed>>16)&0x7fff;seed=lcrng(seed);iv|=((seed>>16)&0x7fff)<<15;
        Pk4 plain{};auto* d=plain.data();
        put32(d,*pid);put16(d+8,e.species);put16(d+0xa,e.heldItem);put32(d+0xc,trainer);
        put32(d+0x10,experience(growth[e.species],e.level));d[0x14]=static_cast<std::uint8_t>(m.friendship);
        d[0x15]=static_cast<std::uint8_t>(m.ability2&&(*pid&1)?m.ability2:m.ability1);d[0x17]=2;
        if(!e.moves[0])throw std::runtime_error("Invalid native capture moves.");
        for(unsigned i=0;i<4;i++){
            auto move=e.moves[i];
            if(move>=movePp.size()||(move&&!movePp[move]))throw std::runtime_error("Unverified native capture move.");
            put16(d+0x28+2*i,move);d[0x30+i]=static_cast<std::uint8_t>(movePp[move]);
        }
        if(((e.species==25&&e.level==10)||(e.species==74&&e.level==8))&&!e.moves[3])d[0x33]=20;
        put32(d+0x38,iv);d[0x40]=static_cast<std::uint8_t>(gender<<1);put16(d+0x46,233);
        for(unsigned i=0;i<m.name.size();i++)put16(d+0x48+2*i,m.name[i]);
        d[0x5f]=g[0x80];std::copy(ot.begin(),ot.end(),d+0x68);
        d[0x7b]=static_cast<std::uint8_t>(r.year-2000);d[0x7c]=static_cast<std::uint8_t>(r.month);d[0x7d]=static_cast<std::uint8_t>(r.day);
        put16(d+0x80,3002);d[0x83]=4;d[0x84]=static_cast<std::uint8_t>(e.level|(g[0x7c]<<7));d[0x86]=4;
        auto raw=encodeRecord(plain);
        BoxedPokemon check{};const char* why=nullptr;
        if(boxed(raw.data(),check,why)!=Record::Valid||check.species!=e.species||check.level!=e.level||check.egg||check.shiny||check.gender!=gender)
            throw std::runtime_error("Capture readback verification failed.");
        output.push_back(raw);
    }
    return output;
}
void registerCapture(std::vector<std::uint8_t>& g,const Pk4& raw){
    if(u32(g.data()+dex)!=0xbeefcafe)throw std::runtime_error("Invalid native Pokédex header.");
    auto mon=checkedRecord(raw.data());unsigned species=u16(mon.data()+8),gender=(mon[0x40]>>1)&3;
    if(species>=captureMeta.size()||!captureMeta[species].ability1||gender>2||(mon[0x40]>>3)||mon[0x17]!=2)
        throw std::runtime_error("Unsupported native capture registration.");
    unsigned byte=(species-1)/8,mask=1u<<((species-1)%8);
    unsigned caught=dex+4+byte,seen=caught+0x40,first=seen+0x40,second=first+0x40;
    bool wasSeen=g[seen]&mask,sex=gender==1;
    if((g[caught]&mask)&&!wasSeen)throw std::runtime_error("Native Pokédex caught without seen.");
    auto flag=[&](unsigned index,bool value){g[index]=static_cast<std::uint8_t>(value?g[index]|mask:g[index]&~mask);};
    if(!wasSeen){flag(first,sex);flag(second,sex);}
    else if(bool(g[first]&mask)!=sex)flag(second,sex);
    if(species==422){
        auto& form=g[dex+0x108];if(!wasSeen)form&=~3;else if((form&3)==3)form&=~2;
    }
    g[dex+0x144+species]|=2;g[caught]|=mask;g[seen]|=mask;
}
constexpr unsigned houseOffset=0xe714, eventFlagsOffset=0x10c4, houseFirstFlag=0xaaa;
static_assert(houseOffset+kHgssTrainerHouseLimit*HgssTrainerCard{}.size()+4==generalSize-footerSize);
bool validCardName(const std::uint8_t* p,unsigned units,bool needsTerminator) noexcept {
    bool end=false;
    for(unsigned i=0;i<units;++i){
        auto c=u16(p+i*2);
        if(c==0xffff)end=true;
        else if(end||!safeTrainerGlyph(c))return false;
    }
    return !needsTerminator||end;
}
bool validTrainerCard(const HgssTrainerCard& card) noexcept {
    const auto* p=card.data();
    if(p[5]!=2||(p[6]!=7&&p[6]!=8)||p[7]>1||p[4]!=stockAvatar(p[4],p[7]!=0)||
        u16(p+8)==0xffff||!validCardName(p+8,8,true))return false;
    for(unsigned i=0;i<3;++i){
        const auto* m=p+0x18+i*8;
        if(u16(m)!=4||u16(m+2)!=5||u32(m+4)!=0xffffffffu)return false;
    }
    bool empty=false;
    for(unsigned i=0;i<6;++i){
        const auto* m=p+0x30+i*0x38;
        auto packed=u16(m),species=packed&0x7ff;
        if(!species){
            if(i==0||!std::all_of(m,m+0x24,[](auto n){return n==0;})||
                !std::all_of(m+0x24,m+0x38,[](auto n){return n==0xff;}))return false;
            empty=true;continue;
        }
        if(empty||species>493||(packed>>11)>=stockFormLimit(species)||u16(m+2)>536||
            u32(m+0x14)>0x3fffffffu||!stockLanguage(m[0x1f])||m[0x20]>123||
            m[0x22]<1||m[0x22]>100||m[0x23]||!validCardName(m+0x24,10,false))return false;
        for(unsigned j=0;j<4;++j)if(u16(m+4+2*j)>467)return false;
    }
    return true;
}
bool sameTrainerCard(const std::uint8_t* a,const std::uint8_t* b) noexcept {
    if(u32(a)!=u32(b)||a[5]!=b[5]||a[6]!=b[6]||a[7]!=b[7])return false;
    for(unsigned i=8;i<24;i+=2){
        const auto x=u16(a+i),y=u16(b+i);
        const bool end=x==0||x==0xffff;
        if(end)return y==0||y==0xffff;
        if(x!=y)return false;
    }
    return true;
}
void applyTrainerHouse(std::vector<std::uint8_t>& g,const std::vector<HgssTrainerCard>& cards) {
    if(cards.empty())return;
    const auto record=[&](std::size_t i){return g.data()+houseOffset+i*HgssTrainerCard{}.size();};
    const auto flag=[&](std::size_t i){return houseFirstFlag+i;};
    const auto beaten=[&](std::size_t i){return (g[eventFlagsOffset+flag(i)/8]&(1u<<(flag(i)%8)))!=0;};
    const auto setBeaten=[&](std::size_t i,bool yes){
        const auto mask=1u<<(flag(i)%8);
        auto& value=g[eventFlagsOffset+flag(i)/8];
        value=static_cast<std::uint8_t>(yes?value|mask:value&~mask);
    };
    const auto occupied=[&](std::size_t i){return (u16(record(i)+0x30)&0x7ff)!=0;};
    std::size_t size=0;
    while(size<kHgssTrainerHouseLimit&&occupied(size))++size;
    // Do not rewrite an unfamiliar/sparse roster. Ordinary rewards still apply.
    for(auto i=size;i<kHgssTrainerHouseLimit;++i)if(occupied(i))return;
    HgssTrainerCard self{};
    put32(self.data(),u32(g.data()+0x74));
    self[5]=g[0x7d];self[6]=g[0x80];self[7]=g[0x7c];
    std::copy_n(g.data()+0x64,16,self.data()+8);
    for(const auto& card:cards){
        if(!validTrainerCard(card)||sameTrainerCard(card.data(),self.data()))continue;
        auto index=std::size_t{0};
        while(index<size&&!sameTrainerCard(record(index),card.data()))++index;
        if(index==size&&size==kHgssTrainerHouseLimit)index=0;
        // Stock HGSS moves the replaced slot’s daily flag along with the append.
        const bool carry=index<size&&beaten(index);
        if(index<size){
            for(auto i=index;i+1<size;++i){
                std::copy_n(record(i+1),card.size(),record(i));
                setBeaten(i,beaten(i+1));
            }
            --size;
        }
        std::copy(card.begin(),card.end(),record(size));
        setBeaten(size++,carry);
    }
}

}
std::vector<HgssTrainerCard> pendingHgssTrainerCards(const PeerState& peers){
    std::vector<HgssTrainerCard> result;
    for(auto i=peers.history.rbegin();i!=peers.history.rend();++i) {
        const auto card=i->extensions.find("hgss:trainer-house",1);
        if(!card||card.size!=HgssTrainerCard{}.size())continue;
        HgssTrainerCard native{};
        std::copy_n(card.bytes,card.size,native.data());
        if(validTrainerCard(native))result.push_back(native);
    }
    return result;
}
std::vector<std::uint8_t> encodeHgssTrainerCards(const std::vector<HgssTrainerCard>& cards){
    if(cards.empty()||cards.size()>kHgssTrainerHouseLimit)return {};
    std::vector<std::uint8_t> data{'H','G','T','1',static_cast<std::uint8_t>(cards.size())};
    for(const auto& c:cards)data.insert(data.end(),c.begin(),c.end());
    return data;
}
std::vector<HgssTrainerCard> decodeHgssTrainerCards(const std::vector<std::uint8_t>& data){
    constexpr std::array<std::uint8_t,4> magic{'H','G','T','1'};
    if(data.size()<5||!std::equal(magic.begin(),magic.end(),data.begin())||
        !data[4]||data[4]>kHgssTrainerHouseLimit||data.size()!=5+data[4]*HgssTrainerCard{}.size())return {};
    std::vector<HgssTrainerCard> cards(data[4]);
    for(std::size_t i=0;i<cards.size();++i)
        std::copy_n(data.begin()+5+i*cards[i].size(),cards[i].size(),cards[i].begin());
    return cards;
}

namespace {
bool carryValid(const HgssCarryParcel& carry){
    const auto& r=carry.rewards;
    return carry.previous.identity.size()==64&&
        carry.previous.identity.find_first_not_of("0123456789abcdef")==std::string::npos&&
        carry.previous.identity.find_first_not_of('0')!=std::string::npos&&hgss::course(carry.course)&&
        r.steps<=counterCap&&r.watts<=9999&&r.items.size()<=3&&r.friendGifts.size()<=10&&
        r.captures.empty()&&!r.uncappedXp&&!r.friendshipRolls&&r.trainerCards.size()<=kHgssTrainerHouseLimit;
}
bool sameSaveTag(const WalkSaveTag& next,const HgssCarryParcel& carry){
    const auto age=std::uint32_t(next.departureCounter-carry.previous.departureCounter);
    return next.identity==carry.previous.identity&&age>=2&&age<0x80000000u;
}
constexpr std::array<std::uint8_t,4> carryType{'H','G','C','1'};
}
bool isHgssCarrySupplement(const std::vector<std::uint8_t>& data){
    return data.size()>=carryType.size()&&std::equal(carryType.begin(),carryType.end(),data.begin());
}
std::optional<std::vector<std::uint8_t>> encodeHgssCarrySupplement(const HgssCarrySupplement& data){
    const auto& c=data.parcel;const auto& r=c.rewards;
    if(!carryValid(c)||data.occupiedCards.size()>kHgssTrainerHouseLimit)return {};
    std::vector<std::uint8_t> out(carryType.begin(),carryType.end());
    const auto put=[&](std::uint32_t n,unsigned size){
        while(size){--size;out.push_back(static_cast<std::uint8_t>(n>>(8*size)));}
    };
    const auto hex=[](char a){return a<='9'?a-'0':a-'a'+10;};
    for(std::size_t i=0;i<64;i+=2)put(16*hex(c.previous.identity[i])+hex(c.previous.identity[i+1]),1);
    put(c.previous.departureCounter,4);put(c.course,1);put(r.steps,4);put(r.watts,2);
    const auto inventory=[&](const std::vector<unsigned>& items){
        put(static_cast<std::uint32_t>(items.size()),1);
        for(auto n:items){if(!n||n>65535)return false;put(n,2);}
        return true;
    };
    if(!inventory(r.items)||!inventory(r.friendGifts))return {};
    const auto cards=[&](const auto& records){
        put(static_cast<std::uint32_t>(records.size()),1);
        for(const auto& card:records)out.insert(out.end(),card.begin(),card.end());
    };
    cards(data.occupiedCards);cards(r.trainerCards);
    return out;
}
std::optional<HgssCarrySupplement> decodeHgssCarrySupplement(const std::vector<std::uint8_t>& data){
    if(data.size()<51||data.size()>8192||!isHgssCarrySupplement(data))return {};
    std::size_t pos=4;
    const auto get=[&](unsigned size){
        if(size>data.size()-pos)throw std::runtime_error("Truncated carryover parcel.");
        std::uint32_t n=0;while(size--){n=(n<<8)|data[pos++];}return n;
    };
    try{
        HgssCarrySupplement out;auto& p=out.parcel;auto& r=p.rewards;
        constexpr char hex[]="0123456789abcdef";
        for(unsigned i=0;i<32;++i){const auto b=get(1);p.previous.identity+=hex[b>>4];p.previous.identity+=hex[b&15];}
        p.previous.departureCounter=get(4);p.course=get(1);r.steps=get(4);r.watts=get(2);
        const auto inventory=[&](auto& target,unsigned cap){
            const auto n=get(1);if(n>cap)throw std::runtime_error("Carryover inventory exceeds limit.");
            for(unsigned i=0;i<n;++i)target.push_back(get(2));
        };
        inventory(r.items,3);inventory(r.friendGifts,10);
        const auto cards=[&](auto& target){
            const auto n=get(1);if(n>kHgssTrainerHouseLimit)throw std::runtime_error("Carryover trainer records exceed limit.");
            target.resize(n);for(auto& card:target)for(auto& b:card)b=static_cast<std::uint8_t>(get(1));
        };
        cards(out.occupiedCards);cards(r.trainerCards);
        const auto canonical=encodeHgssCarrySupplement(out);
        if(!canonical||*canonical!=data)return {};
        return out;
    }catch(const std::exception&){return {};}
}

static std::optional<HgssReturn> stageOccupied(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& b,const HgssRewards& r,const HgssCarryParcel* carry,
    const WalkSaveTag* tag,std::string& error){
    try{
        error.clear();auto input=checkedImage(bytes,size);validateBinding(input,b);
        if(r.steps>counterCap||r.watts>9999||r.items.size()>3||r.friendGifts.size()>10||r.captures.size()>3||
            r.trainerCards.size()>kHgssTrainerHouseLimit||
            (r.friendshipRolls&&*r.friendshipRolls>r.steps/128))
            throw std::runtime_error("Walk rewards exceed native limits.");
        auto chosen=hgss::course(b.course);if(!chosen)throw std::runtime_error("Invalid stock course.");
        auto targets=emptySlots(input,b.original,1+static_cast<unsigned>(r.captures.size()));
        PendingImage pending(input);
        unsigned fromLevel=0,toLevel=0,xpAdded=0;
        auto returned=rewardCompanion(b.originalPk4,r,fromLevel,toLevel,xpAdded);
        auto caught=generateCaptures(input,b,r,*chosen);
        std::set<Pk4> existing;
        for(const auto& mon:input.preview.pokemon){Pk4 raw{};std::copy_n(input.storage()+boxOffset(mon.position),pk4Size,raw.begin());existing.insert(raw);}
        existing.insert(returned);
        for(const auto& raw:caught){
            if(!existing.insert(raw).second)throw std::runtime_error("Captured record would duplicate existing Pokémon; walk remains active.");
            registerCapture(pending.general,raw);
        }
        if(carry){
            if(!tag||tag->departureCounter!=b.departureCounter||!carryValid(*carry)||!sameSaveTag(*tag,*carry)||
                std::find(input.preview.unlockedRoutes.begin(),input.preview.unlockedRoutes.end(),carry->course)==input.preview.unlockedRoutes.end())
                throw std::runtime_error("Carryover belongs to a different or stale game save.");
            applyBag(pending.general,*hgss::course(carry->course),carry->rewards);
            auto progress=carry->rewards;
            progress.steps=std::min<std::uint32_t>(counterCap,progress.steps+r.steps);
            progress.watts+=r.watts;
            applyProgress(pending.general,progress);
            applyTrainerHouse(pending.general,carry->rewards.trainerCards);
        }
        applyBag(pending.general,*chosen,r);
        if(!carry)applyProgress(pending.general,r);
        applyTrainerHouse(pending.general,r.trainerCards);
        put16(pending.general.data()+walker,b.priorState);put16(pending.general.data()+walker+2,b.priorBox);
        std::fill_n(pending.general.data()+outgoing,pk4Size,0);put16(pending.general.data()+courseOffset,b.priorCourse);
        std::vector<Pk4> records{returned};records.insert(records.end(),caught.begin(),caught.end());
        std::vector<unsigned> dirty;
        for(unsigned n=0;n<records.size();n++){
            auto p=targets[n];dirty.push_back(p.box);
            std::copy(records[n].begin(),records[n].end(),pending.storage.data()+boxOffset(p));
        }
        auto wattsAdded=u32(pending.general.data()+wattOffset)-input.preview.watts;
        HgssReturn result{pending.publish(dirty),targets[0],{targets.begin()+1,targets.end()},
            wattsAdded,fromLevel,toLevel,{},xpAdded};
        for(const auto& raw:caught)result.capturedSpecies.push_back(u16(checkedRecord(raw.data()).data()+8));
        auto verified=checkedImage(result.image.data(),result.image.size());
        auto identity=findIdentity(verified,checkedRecord(b.originalPk4.data()));
        if(verified.preview.nativeCompanionPresent||identity.size()!=1||!sameSlot(identity[0],targets[0]))
            throw std::runtime_error("Return ownership verification failed.");
        for(unsigned n=0;n<records.size();n++)if(!std::equal(records[n].begin(),records[n].end(),verified.storage()+boxOffset(targets[n])))
            throw std::runtime_error("Native return record verification failed.");
        return result;
    }catch(const std::exception& ex){error=ex.what();return std::nullopt;}
}

std::optional<HgssReturn> stageHgssReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,const HgssRewards& rewards,std::string& error){
    return stageOccupied(bytes,size,binding,rewards,nullptr,nullptr,error);
}
std::optional<HgssReturn> stageHgssPortableReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,const HgssRewards& rewards,const HgssCarryParcel& carry,
    const WalkSaveTag& verifiedNewTag,std::string& error){
    return stageOccupied(bytes,size,binding,rewards,&carry,&verifiedNewTag,error);
}
std::optional<HgssReturn> stageHgssEmptyReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& prior,const HgssEmptyRewards& empty,std::string& error){
    try{
        error.clear();auto input=checkedImage(bytes,size);
        const auto& r=empty.rewards;
        // A completed registration may return to a moved or subsequently
        // played save, but never to another trainer or an occupied walker
        // slot. The prior outgoing PK4 is immutable host context solely
        // for reproducing the original selected encounters/type bonus.
        boxOffset(prior.original);
        checkedRecord(prior.originalPk4.data());
        if(trainerIdentity(input.general())!=prior.trainerIdentity||
            std::uint32_t(input.preview.counter-(prior.departureCounter+1))>=0x80000000u||
            input.preview.nativeState>1||input.preview.nativeCompanionPresent)
            throw std::runtime_error("Wrong trainer, stale save or another outgoing Pokemon.");
        auto chosen=hgss::course(prior.course);
        if(!chosen||std::find(input.preview.unlockedRoutes.begin(),input.preview.unlockedRoutes.end(),prior.course)==input.preview.unlockedRoutes.end())
            throw std::runtime_error("Retained course is not unlocked.");
        if(r.steps>counterCap||r.watts>9999||r.items.size()>3||r.friendGifts.size()>10||r.captures.size()>3||
            r.trainerCards.size()>kHgssTrainerHouseLimit||
            r.uncappedXp||r.friendshipRolls||(!empty.joined&&!r.captures.empty())||
            (empty.joined&&empty.joiningNatureStart>=24)||empty.captureSeed>=86400)
            throw std::runtime_error("Invalid empty walk rewards.");
        const auto count=static_cast<unsigned>(r.captures.size())+unsigned(empty.joined);
        auto targets=emptySlots(input,prior.original,count);
        auto caught=generateCaptures(input,prior,r,*chosen,empty.joined,empty.joiningNatureStart,empty.captureSeed);
        if(caught.size()!=count)throw std::runtime_error("Empty walk capture count differs.");
        PendingImage pending(input);
        std::set<Pk4> existing;
        for(const auto& mon:input.preview.pokemon){Pk4 raw{};std::copy_n(input.storage()+boxOffset(mon.position),pk4Size,raw.begin());existing.insert(raw);}
        std::vector<unsigned> dirty;
        for(unsigned n=0;n<count;n++){
            const auto& raw=caught[n];
            if(!existing.insert(raw).second)throw std::runtime_error("Captured record would duplicate existing Pokemon; walk remains active.");
            registerCapture(pending.general,raw);
            dirty.push_back(targets[n].box);
            std::copy(raw.begin(),raw.end(),pending.storage.data()+boxOffset(targets[n]));
        }
        applyBag(pending.general,*chosen,r);applyProgress(pending.general,r);
        applyTrainerHouse(pending.general,r.trainerCards);
        auto wattsAdded=u32(pending.general.data()+wattOffset)-input.preview.watts;
        HgssReturn result{pending.publish(dirty),{},targets,wattsAdded,0,0,{},0};
        auto verified=checkedImage(result.image.data(),result.image.size());
        if(verified.preview.nativeCompanionPresent||verified.preview.nativeState!=input.preview.nativeState||
            !std::equal(input.general()+walker,input.general()+courseOffset+2,verified.general()+walker))
            throw std::runtime_error("Empty return modified native outgoing ownership.");
        for(unsigned n=0;n<count;n++){
            if(!std::equal(caught[n].begin(),caught[n].end(),verified.storage()+boxOffset(targets[n])))
                throw std::runtime_error("Empty return capture readback verification failed.");
            result.capturedSpecies.push_back(u16(checkedRecord(caught[n].data()).data()+8));
        }
        return result;
    }catch(const std::exception& ex){error=ex.what();return std::nullopt;}
}

std::optional<HgssReturn> stageHgssCombinedReturn(const std::uint8_t* bytes,std::size_t size,
    const HgssWalkBinding& binding,const HgssRewards& rewards,const HgssCarriedRewards& carry,
    std::string& error){
    try{
        error.clear();
        auto original=checkedImage(bytes,size);
        const auto& prior=carry.priorBinding;
        const auto age=std::uint32_t(binding.departureCounter-prior.departureCounter);
        if(binding.trainerIdentity!=prior.trainerIdentity||age<2||age>=0x80000000u||
           carry.interval.joined||!carry.interval.rewards.captures.empty())
            throw std::runtime_error("Carryover is not an empty interval from this save.");
        auto ordinary=stageHgssReturn(bytes,size,binding,rewards,error);
        if(!ordinary)return {};
        auto empty=stageHgssEmptyReturn(ordinary->image.data(),ordinary->image.size(),prior,carry.interval,error);
        if(!empty)return {};
        auto combined=checkedImage(empty->image.data(),empty->image.size());
        // The two preview operations alternate sectors in memory. Publish
        // only the combined logical state into the ORIGINAL inactive sector
        // so the active before-image remains available through a torn write.
        PendingImage pending(original);
        pending.general.assign(combined.general(),combined.general()+generalSize);
        pending.storage.assign(combined.storage(),combined.storage()+storageSize);
        ordinary->image=pending.publish({});
        ordinary->wattsAdded+=empty->wattsAdded;
        return ordinary;
    }catch(const std::exception& ex){error=ex.what();return {};}
}

HgssReplacementReview reviewHgssReplacement(const WalkSession& old,const WalkerCheckpoint& checkpoint,
    std::uint64_t fingerprint,const std::optional<WalkSaveTag>& next,const WalkSaveTag* priorTag){
    std::string error;
    auto result=emptyWalkReturnData(old,checkpoint,fingerprint,error);
    if(!result||result->joined||checkpoint.walkingPokemon||!result->captures.empty())
        return {HgssReplacement::Blocked,"Return the current Pokemon first.",{}};
    auto cards=pendingHgssTrainerCards(checkpoint.peer);
    if(!result->steps&&!result->watts&&result->items.empty()&&result->friendGifts.empty()&&cards.empty())
        return {HgssReplacement::Clean,{},{}};
    std::string summary=std::to_string(result->steps)+" steps, "+std::to_string(result->watts)+" Watts, "+
        std::to_string(result->items.size())+" items, "+std::to_string(result->friendGifts.size())+" gifts, "+
        std::to_string(cards.size())+" trainer records.";
    const auto* identity=priorTag?priorTag:(old.saveTag()?&*old.saveTag():nullptr);
    if(!identity||!next)
        return {HgssReplacement::Discard,"The save link cannot be verified. Return your rewards to the previous save to keep them. "+summary,{}};
    if(identity->identity!=next->identity)
        return {HgssReplacement::Discard,"The pending rewards belong to the previous save. "+summary,{}};
    const auto age=std::uint32_t(next->departureCounter-identity->departureCounter);
    if(age<2||age>=0x80000000u)
        return {HgssReplacement::Blocked,"This save is too old for the pending walk rewards.",{}};
    unsigned course=0;
    if(old.routeId().empty()||old.routeId().size()>2||
       std::any_of(old.routeId().begin(),old.routeId().end(),[](char c){return c<'0'||c>'9';}))
        return {HgssReplacement::Blocked,"The previous route cannot be identified.",{}};
    for(char c:old.routeId())course=course*10+static_cast<unsigned>(c-'0');
    if(!hgss::course(course))return {HgssReplacement::Blocked,"The previous route is unsupported.",{}};
    HgssCarryParcel carry{*identity,course,{}};
    carry.rewards.steps=result->steps;carry.rewards.watts=result->watts;
    carry.rewards.items=std::move(result->items);carry.rewards.friendGifts=std::move(result->friendGifts);
    carry.rewards.trainerCards=std::move(cards);
    return {HgssReplacement::Carry,"Your unclaimed rewards will come back with this stroll. "+summary,std::move(carry)};
}

}
