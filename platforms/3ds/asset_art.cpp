#include "asset_art.hpp"
#include <jansson.h>
#include <png.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <tuple>

namespace pwx::platform {
namespace {
constexpr int largeSize=kPokemonWidth*kPokemonHeight,smallSize=kSmallWidth*kSmallHeight;
constexpr std::size_t maxImage=128*1024,maxManifest=1024*1024,maxEntries=8192;
constexpr unsigned wildcard=256;
using J=std::unique_ptr<json_t,decltype(&json_decref)>;
J json(std::string_view doc) {
    return J(doc.size()>maxManifest?nullptr:json_loadb(doc.data(),doc.size(),JSON_REJECT_DUPLICATES,nullptr),json_decref);
}
bool is(std::string_view name,std::string_view suffix) {
    return name.size()>suffix.size()&&name.substr(name.size()-suffix.size())==suffix;
}
unsigned byte(char c){return static_cast<unsigned char>(c);}
unsigned u16(std::string_view s,std::size_t p){return byte(s[p])|(byte(s[p+1])<<8);}
void add16(std::string& s,unsigned v){s+=static_cast<char>(v&255);s+=static_cast<char>(v>>8);}
bool label(const json_t* j,std::string_view& result,std::size_t limit) {
    if(!json_is_string(j))return false;
    result={json_string_value(j),json_string_length(j)};
    if(result.empty()||result.size()>limit)return false;
    for(const auto c:result)if(byte(c)<32||byte(c)>126)return false;
    return true;
}
bool number(const json_t* j,unsigned& out,unsigned max) {
    if(!json_is_integer(j))return false;
    const auto n=json_integer_value(j);
    if(n<0||n>max)return false;
    out=static_cast<unsigned>(n);return true;
}
bool number(const json_t* j,const char* name,unsigned& out,unsigned max,bool optional=false) {
    const auto* value=json_object_get(j,name);
    return value?number(value,out,max):optional;
}
struct FrameRead {
    std::string_view bytes;
    std::size_t position=0;
};
void pngRead(png_structp p,png_bytep dest,png_size_t len){
    auto& source=*static_cast<FrameRead*>(png_get_io_ptr(p));
    if(len>source.bytes.size()-source.position)png_error(p,"truncated input");
    std::memcpy(dest,source.bytes.data()+source.position,len);source.position+=len;
}
void pngFail(png_structp p,png_const_charp){png_longjmp(p,1);}
void pngWarn(png_structp,png_const_charp){}
using RgbaBuffer=std::array<png_byte,largeSize*4>;
bool readPngRgba(std::string_view raw,int w,int h,RgbaBuffer& rgba) {
    // Allocate all C++ objects before setjmp; libpng never jumps over an
    // object's construction. Check IHDR before the decoder sees the image.
    if(raw.size()<33||png_sig_cmp(reinterpret_cast<const png_byte*>(raw.data()),0,8)||
       raw.substr(12,4)!="IHDR")return false;
    const auto field=[&](std::size_t p){
        return byte(raw[p])*16777216u+byte(raw[p+1])*65536u+byte(raw[p+2])*256u+byte(raw[p+3]);
    };
    if(field(8)!=13||field(16)!=static_cast<unsigned>(w)||field(20)!=static_cast<unsigned>(h))return false;
    std::array<png_bytep,kPokemonHeight> rows{};
    FrameRead source{raw};
    auto* p=png_create_read_struct(PNG_LIBPNG_VER_STRING,nullptr,pngFail,pngWarn);
    if(!p)return false;
    auto* info=png_create_info_struct(p);
    if(!info){png_destroy_read_struct(&p,nullptr,nullptr);return false;}
    if(setjmp(png_jmpbuf(p))){png_destroy_read_struct(&p,&info,nullptr);return false;}
    png_set_read_fn(p,&source,pngRead);
    png_set_user_limits(p,w,h);
    png_set_chunk_malloc_max(p,maxImage);
    png_set_chunk_cache_max(p,32);
    png_set_crc_action(p,PNG_CRC_ERROR_QUIT,PNG_CRC_ERROR_QUIT);
    png_read_info(p,info);
    const auto depth=png_get_bit_depth(p,info);
    const auto color=png_get_color_type(p,info);
    if(depth==16)png_set_strip_16(p);
    if(color==PNG_COLOR_TYPE_PALETTE)png_set_palette_to_rgb(p);
    if(color==PNG_COLOR_TYPE_GRAY&&depth<8)png_set_expand_gray_1_2_4_to_8(p);
    const auto alpha=png_get_valid(p,info,PNG_INFO_tRNS);
    if(alpha)png_set_tRNS_to_alpha(p);
    if(color==PNG_COLOR_TYPE_GRAY||color==PNG_COLOR_TYPE_GRAY_ALPHA)png_set_gray_to_rgb(p);
    if(!(color&PNG_COLOR_MASK_ALPHA)&&!alpha)png_set_filler(p,255,PNG_FILLER_AFTER);
    png_set_interlace_handling(p);
    png_read_update_info(p,info);
    if(png_get_rowbytes(p,info)!=static_cast<unsigned>(4*w))png_error(p,"unexpected row width");
    for(int y=0;y<h;++y)rows[y]=rgba.data()+4*w*y;
    png_read_image(p,rows.data());png_read_end(p,info);
    png_destroy_read_struct(&p,&info,nullptr);
    return true;
}
bool readPng(std::string_view raw,int w,int h,std::string& pixels) {
    RgbaBuffer rgba{};
    if(!readPngRgba(raw,w,h,rgba))return false;
    pixels.clear();pixels.reserve(w*h);
    for(int i=0;i<w*h;++i){
        const auto* c=rgba.data()+i*4;
        const unsigned lum=299u*c[0]+587u*c[1]+114u*c[2];
        pixels+=c[3]<128?'.':static_cast<char>('0'+3-std::min(3u,lum*4/256000));
    }
    return true;
}
bool pixelString(std::string_view p) {
    for(auto c:p)if(c!='.'&&(c<'0'||c>'3'))return false;
    return true;
}
bool readText(std::string_view raw,int w,int h,std::string& pixels) {
    pixels.clear();
    for(int y=0;y<h;++y){
        const auto next=raw.find('\n');
        auto line=raw.substr(0,next);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(line.size()!=static_cast<std::size_t>(w)||!pixelString(line)||
           (next==std::string_view::npos&&y+1!=h))return false;
        pixels+=line;
        if(next==std::string_view::npos)raw={};else raw.remove_prefix(next+1);
    }
    return raw.empty();
}
bool frame(const ArchiveFrameReader& read,const json_t* j,int w,int h,std::string& pixels) {
    std::string_view path;
    std::string raw;
    if(!label(j,path,240))return false;
    if(is(path,".txt"))return read(path,8192,raw)&&readText(raw,w,h,pixels);
    if(is(path,".png"))return read(path,maxImage,raw)&&readPng(raw,w,h,pixels);
    return false;
}
int hexDigit(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
bool readRgbaText(std::string_view raw,RgbaBuffer& rgba){
    for(unsigned y=0;y<kBoxIconSize;++y){
        const auto end=raw.find('\n');
        auto line=raw.substr(0,end);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(line.size()!=kBoxIconSize*8||(end==raw.npos&&y+1!=kBoxIconSize))return false;
        for(unsigned x=0;x<kBoxIconSize*4;++x){
            const auto a=hexDigit(line[x*2]),b=hexDigit(line[x*2+1]);
            if(a<0||b<0)return false;
            rgba[y*kBoxIconSize*4+x]=static_cast<png_byte>(a*16+b);
        }
        if(end==raw.npos)raw={};else raw.remove_prefix(end+1);
    }
    return raw.empty();
}
bool boxFrame(const ArchiveFrameReader& read,const json_t* j,std::string& pixels){
    std::string_view path;std::string raw;
    if(!label(j,path,240))return false;
    RgbaBuffer rgba{};
    if(is(path,".png")){
        if(!read(path,maxImage,raw)||!readPngRgba(raw,kBoxIconSize,kBoxIconSize,rgba))return false;
    }else if(is(path,".rgba")){
        if(!read(path,16384,raw)||!readRgbaText(raw,rgba))return false;
    }else return false;
    pixels.clear();pixels.reserve(kBoxIconSize*kBoxIconSize*2);
    for(unsigned i=0;i<kBoxIconSize*kBoxIconSize;++i){
        const auto* c=rgba.data()+4*i;
        add16(pixels,boxPixel(c[0],c[1],c[2],c[3]));
    }
    return true;
}
enum class Size:unsigned { Large=1,Small=2 };
struct Selector{unsigned species,form,gender,shiny;};
using SelectTuple=std::tuple<unsigned,unsigned,unsigned,unsigned,unsigned>;
constexpr std::size_t spriteHeader=8,routeHeader=2;
template<class Fn> bool visitSprites(std::string_view sprites,Fn visit,bool checkPixels) {
    unsigned count=0;
    if(sprites.size()>kNativeSpriteCatalogLimit)return false;
    while(!sprites.empty()){
        if(++count>maxEntries||sprites.size()<spriteHeader)return false;
        Selector key{u16(sprites,0),u16(sprites,2),u16(sprites,4),byte(sprites[6])};
        if(key.shiny==255)key.shiny=wildcard;
        const auto flags=byte(sprites[7]);
        if(!key.species||key.form>wildcard||key.gender>wildcard||
           (key.shiny>1&&key.shiny!=wildcard)||!flags||flags>3)return false;
        const auto total=static_cast<std::size_t>((flags&1?2*largeSize:0)+(flags&2?2*smallSize:0));
        sprites.remove_prefix(spriteHeader);
        if(sprites.size()<total||(checkPixels&&!pixelString(sprites.substr(0,total))))return false;
        if(flags&1)visit(key,Size::Large,sprites.substr(0,2*largeSize));
        if(flags&2)visit(key,Size::Small,sprites.substr((flags&1)?2*largeSize:0,2*smallSize));
        sprites.remove_prefix(total);
    }
    return true;
}
template<class Fn> bool visitRoutes(std::string_view routes,Fn visit,bool checkPixels) {
    if(routes.size()>kNativeRouteCatalogLimit||routes.size()%(routeHeader+smallSize))return false;
    while(!routes.empty()){
        const auto id=u16(routes,0);
        const auto pixels=routes.substr(routeHeader,smallSize);
        if(!id||(checkPixels&&!pixelString(pixels)))return false;
        visit(id,pixels);routes.remove_prefix(routeHeader+smallSize);
    }
    return true;
}
template<class Frame> void copyPixels(std::string_view pixels,Frame& frame) {
    for(std::size_t i=0;i<frame.size();++i)
        frame[i]=pixels[i]=='.'?Shade::Transparent:static_cast<Shade>(pixels[i]-'0');
}
template<class Frame> void copyPair(std::string_view pixels,Frame& pair) {
    copyPixels(pixels,pair[0]);copyPixels(pixels.substr(pair[0].size()),pair[1]);
}
}
bool compileNativeSprites(std::string_view manifest,const ArchiveFrameReader& read,
    std::string& catalog,std::string& error) {
    error.clear();
    const auto fail=[&](const char* why){error=why;return false;};
    auto doc=json(manifest);
    if(!json_is_object(doc.get()))return fail("Invalid sprite manifest JSON.");
    const auto* entries=json_object_get(doc.get(),"entries");
    // Some theme manifests do not carry any Pokémon art.
    if(!entries&&json_is_object(json_object_get(doc.get(),"ui"))){catalog.clear();return true;}
    unsigned schema=0;
    std::string_view space;
    if(!number(doc.get(),"schema",schema,1)||schema!=1||
       !label(json_object_get(doc.get(),"species_namespace"),space,80)||
        space!="national"||!json_is_array(entries)||!json_array_size(entries)||
        json_array_size(entries)>maxEntries)return fail("Expected a National Dex sprite manifest.");
    std::string result,pixels;
    std::set<SelectTuple> seen;
    // Cache shared asset references; template packs often recycle frames.
    std::map<std::pair<Size,std::string>,std::string> decoded;
    std::size_t decodedBytes=0;
    for(std::size_t i=0;i<json_array_size(entries);++i){
        const auto* e=json_array_get(entries,i);
        Selector key{0,wildcard,wildcard,wildcard};
        if(!json_is_object(e)||!number(e,"species",key.species,65535)||!key.species||
           !number(e,"form",key.form,255,true)||!number(e,"gender",key.gender,255,true))
            return fail("Invalid sprite species or form.");
        if(const auto* shiny=json_object_get(e,"shiny")){
            if(!json_is_boolean(shiny))return fail("Invalid shiny selector.");
            key.shiny=json_is_true(shiny)?1:0;
        }
        const auto* large=json_object_get(e,"large");
        const auto* small=json_object_get(e,"small");
        if(!large&&!small){
            if(json_is_array(json_object_get(e,"box")))continue; // host box art, not walker LCD
            return fail("Sprite has no supported animation frames.");
        }
        const unsigned flags=(large?1:0)|(small?2:0);
        const auto size=spriteHeader+(large?2*largeSize:0)+(small?2*smallSize:0);
        if(size>kNativeSpriteCatalogLimit-result.size())return fail("Too much sprite art for this 3DS importer.");
        add16(result,key.species);add16(result,key.form);add16(result,key.gender);
        result+=key.shiny==wildcard?static_cast<char>(255):static_cast<char>(key.shiny);
        result+=static_cast<char>(flags);
        for(const auto sizeTag:{Size::Large,Size::Small}){
            const auto* pair=sizeTag==Size::Large?large:small;
            if(!pair)continue;
            if(!json_is_array(pair)||json_array_size(pair)!=2||
               !seen.emplace(key.species,key.form,key.gender,key.shiny,static_cast<unsigned>(sizeTag)).second)
                return fail("Duplicate sprite selector or incomplete animation.");
            for(unsigned n=0;n<2;++n){
                const auto* entry=json_array_get(pair,n);
                std::string_view asset;
                if(!label(entry,asset,240))return fail("Invalid sprite frame path.");
                auto k=std::make_pair(sizeTag,std::string(asset));
                auto it=decoded.find(k);
                if(it!=decoded.end()){result+=it->second;continue;}
                const bool big=sizeTag==Size::Large;
                if(!frame(read,entry,big?kPokemonWidth:kSmallWidth,big?kPokemonHeight:kSmallHeight,pixels))
                    return fail("Missing or invalid sprite frame (PNG or indexed TXT).");
                result+=pixels;
                if(decodedBytes+pixels.size()<1024*1024){
                    decodedBytes+=pixels.size();decoded.emplace(std::move(k),pixels);
                }
            }
        }
    }
    // Box-only manifests may legitimately have no walker sprites.

    catalog=std::move(result);return true;
}
bool compileNativeRoutes(std::string_view manifest,const ArchiveFrameReader& read,
    std::string& catalog,std::string& error) {
    error.clear();
    const auto fail=[&](const char* why){error=why;return false;};
    auto doc=json(manifest);
    unsigned schema=0;
    std::string_view routeCatalog;
    auto* backgrounds=json_object_get(doc.get(),"backgrounds");
    if(!number(doc.get(),"schema",schema,1)||schema!=1||
       !label(json_object_get(doc.get(),"catalog"),routeCatalog,80)||routeCatalog!="hgss"||
       !json_is_object(backgrounds))return fail("Expected an HGSS route art manifest.");
    std::string result,pixels;
    const char* key=nullptr;json_t* entry=nullptr;
    json_object_foreach(backgrounds,key,entry){
        unsigned id=0;
        const std::string_view tag=key;
        if(tag.empty()||tag.size()>5||tag.front()=='0')return fail("Invalid route art ID.");
        for(auto c:tag){if(c<'0'||c>'9')return fail("Invalid route art ID.");id=id*10+c-'0';}
        if(!id||id>65535||result.size()+routeHeader+smallSize>kNativeRouteCatalogLimit)
            return fail("Too many route backgrounds.");
        if(!frame(read,entry,kSmallWidth,kSmallHeight,pixels))return fail("Missing or invalid route background.");
        add16(result,id);result+=pixels;
    }
    // A descriptions-only pack is allowed but not installed as artwork.
    catalog=std::move(result);return true;
}
namespace {
constexpr std::size_t boxHeader=7,boxFrameBytes=kBoxIconSize*kBoxIconSize*2,boxRecord=boxHeader+2*boxFrameBytes;
template<class Fn> bool visitBoxes(std::string_view boxes,Fn visit,bool checkPixels){
    if(boxes.size()>kNativeBoxCatalogLimit||boxes.size()%boxRecord||boxes.size()/boxRecord>maxEntries)return false;
    while(!boxes.empty()){
        Selector key{u16(boxes,0),u16(boxes,2),u16(boxes,4),byte(boxes[6])};
        if(key.shiny==255)key.shiny=wildcard;
        if(!key.species||key.form>wildcard||key.gender>wildcard||(key.shiny>1&&key.shiny!=wildcard))return false;
        const auto frames=boxes.substr(boxHeader,2*boxFrameBytes);
        if(checkPixels)for(std::size_t offset=0;offset<frames.size();offset+=2){
            const auto pixel=u16(frames,offset);
            if(pixel&&!(pixel&0x8000))return false;
        }
        visit(key,frames);boxes.remove_prefix(boxRecord);
    }
    return true;
}
}
bool compileNativeBoxes(std::string_view manifest,const ArchiveFrameReader& read,
    std::string& catalog,std::string& error){
    error.clear();
    const auto fail=[&](const char* why){error=why;return false;};
    auto doc=json(manifest);
    if(!json_is_object(doc.get()))return fail("Invalid sprite manifest JSON.");
    const auto* entries=json_object_get(doc.get(),"entries");
    if(!entries&&json_is_object(json_object_get(doc.get(),"ui"))){catalog.clear();return true;}
    unsigned schema=0;std::string_view space;
    if(!number(doc.get(),"schema",schema,1)||schema!=1||
       !label(json_object_get(doc.get(),"species_namespace"),space,80)||space!="national"||
       !json_is_array(entries)||!json_array_size(entries)||json_array_size(entries)>maxEntries)
        return fail("Expected a National Dex sprite manifest.");
    std::string result,pixels;
    std::set<std::tuple<unsigned,unsigned,unsigned,unsigned>> seen;
    std::map<std::string,std::string> decoded;std::size_t decodedBytes=0;
    for(std::size_t i=0;i<json_array_size(entries);++i){
        const auto* entry=json_array_get(entries,i);
        const auto* pair=json_object_get(entry,"box");
        if(!pair)continue;
        Selector key{0,wildcard,wildcard,wildcard};
        if(!number(entry,"species",key.species,65535)||!key.species||
           !number(entry,"form",key.form,255,true)||!number(entry,"gender",key.gender,255,true))
            return fail("Invalid box icon selector.");
        if(const auto* shiny=json_object_get(entry,"shiny")){
            if(!json_is_boolean(shiny))return fail("Invalid box icon shiny selector.");
            key.shiny=json_is_true(shiny)?1:0;
        }
        if(!json_is_array(pair)||json_array_size(pair)!=2||
           !seen.emplace(key.species,key.form,key.gender,key.shiny).second)
            return fail("Duplicate box icon selector or incomplete animation.");
        if(result.size()+boxRecord>kNativeBoxCatalogLimit)return fail("Too much PC box artwork for the 3DS.");
        add16(result,key.species);add16(result,key.form);add16(result,key.gender);
        result+=key.shiny==wildcard?static_cast<char>(255):static_cast<char>(key.shiny);
        for(unsigned n=0;n<2;++n){
            const auto* frame=json_array_get(pair,n);std::string_view path;
            if(!label(frame,path,240))return fail("Invalid box icon path.");
            auto it=decoded.find(std::string(path));
            if(it!=decoded.end()){result+=it->second;continue;}
            if(!boxFrame(read,frame,pixels))return fail("Missing or invalid 32x32 color box icon (PNG or RGBA).");
            result+=pixels;
            if(decodedBytes+pixels.size()<512*1024){
                decodedBytes+=pixels.size();decoded.emplace(std::string(path),pixels);
            }
        }
    }
    catalog=std::move(result);return true;
}
bool readNativeBoxIcon(std::string_view catalog,const Encounter& target,BoxPreviewPixels& pixels,unsigned frame){
    if(frame>1)return false;
    std::string_view best;int score=-1;bool tied=false;
    if(!visitBoxes(catalog,[&](Selector key,std::string_view art){
        if(key.species!=target.species||(key.form!=wildcard&&key.form!=target.form)||
           (key.gender!=wildcard&&key.gender!=target.gender)||(key.shiny!=wildcard&&key.shiny!=target.shiny))return;
        const int candidate=(key.form!=wildcard)+(key.gender!=wildcard)+(key.shiny!=wildcard);
        if(candidate>score){score=candidate;best=art;tied=false;}
        else if(candidate==score)tied=true;
    },false)||best.empty()||tied)return false;
    for(std::size_t i=0;i<pixels.size();++i)pixels[i]=static_cast<BoxPixel>(u16(best,frame*boxFrameBytes+2*i));
    return true;
}
bool validateNativeCatalogs(std::string_view sprites,std::string_view routes,std::string_view boxes) {
    std::set<SelectTuple> entries;
    std::set<unsigned> backgrounds;
    std::set<std::tuple<unsigned,unsigned,unsigned,unsigned>> icons;
    bool unique=true;
    return visitSprites(sprites,[&](Selector key,Size size,std::string_view){
        unique&=entries.emplace(key.species,key.form,key.gender,key.shiny,static_cast<unsigned>(size)).second;
    },true)&&visitRoutes(routes,[&](unsigned id,std::string_view){unique&=backgrounds.insert(id).second;},true)&&
        visitBoxes(boxes,[&](Selector key,std::string_view){unique&=icons.emplace(key.species,key.form,key.gender,key.shiny).second;},true)&&unique;
}
void NativeWalkArt::load(std::string_view sprites,std::string_view routes,std::uint32_t background,
    const Encounter& companion,const SessionEncounters& encounters){
    for(auto& c:creatures_){c.hasLarge=false;c.hasSmall=false;}
    hasRoute_=false;
    const std::array<Encounter,4> keys{{companion,encounters[0],encounters[1],encounters[2]}};
    struct Choice{std::string_view pixels;int score=-1;bool tied=false;};
    std::array<std::array<Choice,2>,4> best{};
    if(visitSprites(sprites,[&](Selector key,Size size,std::string_view p){
        for(std::size_t i=0;i<keys.size();++i){
            const auto& target=keys[i];
            if(key.species!=target.species||(key.form!=wildcard&&key.form!=target.form)||
                (key.gender!=wildcard&&key.gender!=target.gender)||(key.shiny!=wildcard&&key.shiny!=target.shiny))continue;
            const int score=(key.form!=wildcard)+(key.gender!=wildcard)+(key.shiny!=wildcard);
            auto& choice=best[i][size==Size::Large?0:1];
            if(score>choice.score)choice={p,score,false};
            else if(score==choice.score)choice.tied=true;
        }
    },false))for(std::size_t i=0;i<keys.size();++i){
        auto& c=creatures_[i];
        if(!best[i][0].tied&&!best[i][0].pixels.empty()){copyPair(best[i][0].pixels,c.large);c.hasLarge=true;}
        if(!best[i][1].tied&&!best[i][1].pixels.empty()){copyPair(best[i][1].pixels,c.small);c.hasSmall=true;}
    }
    if(!visitRoutes(routes,[&](unsigned id,std::string_view pixels){
        if(background==id){copyPixels(pixels,route_);hasRoute_=true;}
    },false))hasRoute_=false;
}
SpriteView NativeWalkArt::route()const noexcept {
    return hasRoute_?SpriteView{kSmallWidth,kSmallHeight,route_.data(),route_.size()}:SpriteView{};
}
SelectedSessionArt NativeWalkArt::selected()const noexcept {
    const auto view=[](const Creature& creature){
        SessionCreatureArt frames;
        for(unsigned n=0;n<2;++n){
            if(creature.hasLarge)frames.large[n]={kPokemonWidth,kPokemonHeight,creature.large[n].data(),creature.large[n].size()};
            if(creature.hasSmall)frames.small[n]={kSmallWidth,kSmallHeight,creature.small[n].data(),creature.small[n].size()};
        }
        return frames;
    };
    return {view(creatures_[0]),{view(creatures_[1]),view(creatures_[2]),view(creatures_[3])}};
}
}
