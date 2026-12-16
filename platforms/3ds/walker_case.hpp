#pragma once

#include "pwx/framebuffer.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <string>

namespace pwx::platform {

enum class WalkerCase : unsigned char { Poke, Great, Ultra, Master };
inline constexpr std::array<const char*,4> walkerCaseNames{{
    "Poke Ball", "Great Ball", "Ultra Ball", "Master Ball"
}};

inline std::optional<WalkerCase> readWalkerCase(const std::string& path) {
    auto* f=std::fopen(path.c_str(),"rb");
    if(!f)return std::nullopt;
    const auto tag=std::fgetc(f), value=std::fgetc(f), end=std::fgetc(f);
    const bool valid=tag=='1'&&value>='0'&&value<='3'&&end==EOF&&!std::ferror(f);
    std::fclose(f);
    if(!valid)return std::nullopt;
    return static_cast<WalkerCase>(value-'0');
}

inline WalkerCase loadWalkerCase(const std::string& path) {
    if(const auto skin=readWalkerCase(path))return *skin;
    return readWalkerCase(path+".previous").value_or(WalkerCase::Poke);
}

inline bool saveWalkerCase(const std::string& path,WalkerCase skin) {
    const auto index=static_cast<unsigned>(skin);
    if(index>=walkerCaseNames.size())return false;
    const auto temp=path+".tmp";
    auto* f=std::fopen(temp.c_str(),"wb");
    if(!f)return false;
    const char data[]{'1',static_cast<char>('0'+index)};
    bool ok=std::fwrite(data,1,sizeof(data),f)==sizeof(data);
    if(std::fclose(f)!=0)ok=false;
    if(ok){
        // FAT rename may not replace an existing destination. Preserve the
        // prior preference across a failed publish or interrupted rename.
        const auto backup=path+".previous";
        if(auto* current=std::fopen(path.c_str(),"rb")){
            std::fclose(current);
            if(readWalkerCase(path)){
                std::remove(backup.c_str());
                ok=std::rename(path.c_str(),backup.c_str())==0;
            }else ok=std::remove(path.c_str())==0;
        }
        if(ok&&std::rename(temp.c_str(),path.c_str())==0)return true;
    }
    std::remove(temp.c_str());
    return false;
}

inline bool insideShell(int x,int y,int inset) {
    const int edge=10+inset, top=3+inset, radius=23-inset;
    if(x<edge||x>=400-edge||y<top||y>=240-top)return false;
    const int dx=std::max({0,edge+radius-x,x-(399-edge-radius)});
    const int dy=std::max({0,top+radius-y,y-(239-top-radius)});
    return dx*dx+dy*dy<=radius*radius;
}

inline RGB walkerCaseColor(WalkerCase skin,int x,int y,int width,int height,
                           int lcdX,int lcdY,int lcdW,int lcdH) {
    if(x>=lcdX-5&&x<lcdX+lcdW+5&&y>=lcdY-5&&y<lcdY+lcdH+5)
        return {22,25,26};
    if(x>=lcdX-8&&x<lcdX+lcdW+8&&y>=lcdY-8&&y<lcdY+lcdH+8)
        return {69,72,70};

    const int sx=width==400?x:x*400/width, sy=height==240?y:y*240/height;
    if(!insideShell(sx,sy,0))return {19,23,29};
    if(!insideShell(sx,sy,3))return {29,30,34};
    if(sy>=119&&sy<147){
        if(sy==119||sy==146)return {45,47,54};
        return {17,19,24};
    }
    if(sy>=147)return sy>225?RGB{187,191,194}:RGB{239,239,231};
    const int side=std::min(sx,399-sx);
    const bool sheen=sy<12;
    switch(skin){
    case WalkerCase::Great:
        if(sy>28&&sy<86&&side>16+sy/5&&side<27+sy/5)return {227,55,62};
        return sheen?RGB{115,161,231}:RGB{49,87,165};
    case WalkerCase::Ultra:
        if((sy>=31&&sy<105&&side>=27&&side<41)||sy<17)return {242,191,47};
        return {51,57,67};
    case WalkerCase::Master:
        if(sy>29&&sy<76&&(side-31)*(side-31)+(sy-51)*(sy-51)<14*14)
            return {229,95,153};
        return sheen?RGB{181,135,222}:RGB{120,73,168};
    default:
        return sheen?RGB{249,112,110}:RGB{191,41,59};
    }
}

inline void drawWalkerCase(std::uint8_t* pixels,int width,int height,
                           const Framebuffer& screen,std::uint8_t contrast,bool awake,WalkerCase skin) {
    const int scale=std::min(width/kScreenWidth,height/kScreenHeight);
    if(!pixels||scale<1)return;
    const int lcdW=kScreenWidth*scale,lcdH=kScreenHeight*scale;
    const int x0=(width-lcdW)/2,y0=(height-lcdH)/2;
    for(int x=0;x<width;++x){
        for(int y=0;y<height;++y){
            const auto color=x>=x0&&x<x0+lcdW&&y>=y0&&y<y0+lcdH
                ?lcdColor(screen.at((x-x0)/scale,(y-y0)/scale),contrast,awake)
                :walkerCaseColor(skin,x,y,width,height,x0,y0,lcdW,lcdH);
            const auto offset=static_cast<std::size_t>(x*height+height-1-y)*3;
            pixels[offset]=color.b;pixels[offset+1]=color.g;pixels[offset+2]=color.r;
        }
    }
}

} // namespace pwx::platform
