#pragma once
#include "walker_home_menu.hpp"
#include <3ds.h>
#include <functional>
#include <string>
#include <vector>

namespace pwx::platform::wireless_board {
using namespace save_board;
inline constexpr unsigned visibleRows=4;
inline constexpr int firstRow=40,pitch=44;
struct Graphics {
    Graphics(){enable();}
    ~Graphics(){consoleInit(GFX_BOTTOM,nullptr);}
    static void enable(){
        gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
        gfxSetDoubleBuffering(GFX_BOTTOM,true);
    }
};
inline void backdrop(const Canvas& c){
    c.rect(0,0,c.width,c.height,home_ui::purple);
    for(int y=0;y<c.height;y+=8)c.rect(0,y,c.width,1,home_ui::purpleDark);
}
inline void textLines(const Canvas& c,std::string_view details,int y){
    constexpr std::size_t maxChars=50;
    while(!details.empty()&&y<=212){
        auto length=std::min(maxChars,details.size());
        const auto newline=details.find('\n');
        if(newline<length)length=newline;
        else if(length<details.size()&&details[length]!=' '){
            const auto space=details.substr(0,length).find_last_of(' ');
            if(space!=std::string_view::npos&&space>0)length=space;
        }
        menuText(c,24,y,details.substr(0,length),home_ui::darkText);
        details.remove_prefix(length);
        while(!details.empty()&&(details.front()=='\n'||details.front()==' '))details.remove_prefix(1);
        y+=16;
    }
}
inline void paint(std::string_view title,std::string_view details,const std::vector<std::string>& options,
                  std::size_t selected,std::size_t offset=0,std::string_view code={},
                  std::string_view menuTitle="Wireless game saves"){
    // Keep the journal, warnings and pairing code on the large upper screen;
    // the lower screen is reserved for touch targets and selection.
    u16 h=0,w=0;
    if(auto* pixels=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,&h,&w)){
        const Canvas c{pixels,w,h};
        backdrop(c);
        home_ui::rounded(c,10,8,380,224,home_ui::border);
        home_ui::rounded(c,14,12,372,216,home_ui::whiteCard);
        if(title.size()<=29)home_ui::title(c,24,23,title,home_ui::darkText);
        else menuText(c,24,23,title,home_ui::darkText);
        c.rect(22,45,356,2,home_ui::aqua);
        if(!code.empty()){
            c.text(200-static_cast<int>(code.size())*8,55,code,4,home_ui::darkText);
            textLines(c,details,88);
        }else textLines(c,details,55);
    }
    if(auto* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&h,&w)){
        const Canvas c{pixels,w,h};
        backdrop(c);
        home_ui::rounded(c,10,7,300,26,home_ui::border);
        menuText(c,23,13,options.empty()?"Please wait...":menuTitle,home_ui::whiteCard);
        for(std::size_t i=offset;i<std::min(options.size(),offset+visibleRows);++i){
            const auto y=firstRow+int(i-offset)*pitch;
            home_ui::rounded(c,10,y,250,40,home_ui::border);
            home_ui::rounded(c,13,y+3,244,34,i==selected?home_ui::green:home_ui::aqua);
            home_ui::rounded(c,17,y+7,236,26,home_ui::whiteCard);
            menuText(c,23,y+12,std::string_view(options[i]).substr(0,32),home_ui::darkText);
        }
        if(options.size()>visibleRows){
            home_ui::arrow(c,40,true,offset>0);
            home_ui::arrow(c,174,false,offset+visibleRows<options.size());
            home_ui::rounded(c,283,86,17,84,home_ui::border);
            const int handle=80*visibleRows/options.size();
            const int y=88+(80-handle)*offset/(options.size()-visibleRows);
            home_ui::rounded(c,285,y,13,std::max(4,handle),home_ui::aqua);
        }
        if(!options.empty())c.text(14,227,"UP/DOWN, A OR TAP   B: BACK",2,home_ui::whiteCard);
    }
    gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
}
inline void progress(std::string_view heading,std::string_view detail){
    paint(heading,std::string(detail)+"\n\nThis may take a minute. Do not power off.",{},0);
}
inline int input(u32 keys,std::size_t n,std::size_t& selected,std::size_t offset=0){
    selected=n?std::min(selected,n-1):0;
    if(!n)return -1;
    if(keys&KEY_DUP)selected=selected?selected-1:n-1;
    else if(keys&KEY_DDOWN)selected=(selected+1)%n;
    if(keys&KEY_TOUCH){
        touchPosition t{};hidTouchRead(&t);
        if(t.px>=270&&t.px<314&&n>visibleRows){
            if(t.py>=40&&t.py<82&&offset>0)selected=offset-1;
            else if(t.py>=174&&t.py<216&&offset+visibleRows<n)selected=offset+visibleRows;
            return -1;
        }
        if(t.px>=10&&t.px<260&&t.py>=firstRow){
            const auto row=static_cast<unsigned>(t.py-firstRow);
            const auto i=offset+row/pitch;
            if(row/pitch<visibleRows&&row%pitch<40&&i<n){selected=i;return int(i);}
        }
        return -1;
    }
    return keys&KEY_A?int(selected):-1;
}
inline std::size_t offsetFor(std::size_t selected){return selected>=visibleRows?selected-visibleRows+1:0;}
inline int choose(std::string_view title,std::string_view details,const std::vector<std::string>& options,bool defaultCancel=false,
                  std::string_view menuTitle="Wireless game saves",const std::function<void()>& pump={}){
    Graphics graphics;
    std::size_t selected=!defaultCancel||options.empty()?0:options.size()-1;
    while(aptMainLoop()){
        const auto offset=offsetFor(selected);
        if(pump)pump();
        paint(title,details,options,selected,offset,{},menuTitle);
        hidScanInput();const auto keys=hidKeysDown();
        if(keys&KEY_START)return -2;
        if(keys&KEY_B)return -1;
        if(const auto choice=input(keys,options.size(),selected,offset);choice>=0)return choice;
    }
    return -2;
}
}
