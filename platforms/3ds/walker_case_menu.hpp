#pragma once

#include "save_preview_board.hpp"
#include "walker_case.hpp"

namespace pwx::platform {

enum class CaseTouch { None, Apply, Cancel };

struct CaseSelection {
    unsigned option;
    void move(int delta) {
        option=(option+(delta<0?3:1))%walkerCaseNames.size();
    }
    CaseTouch touch(int x,int y) {
        for(unsigned n=0;n<walkerCaseNames.size();++n){
            const int top=46+35*static_cast<int>(n);
            if(x>=14&&x<306&&y>=top&&y<top+29){option=n;return CaseTouch::None;}
        }
        if(y>=194&&y<232){
            if(x>=14&&x<153)return CaseTouch::Cancel;
            if(x>=167&&x<306)return CaseTouch::Apply;
        }
        return CaseTouch::None;
    }
};

inline void drawCaseMenu(const save_board::Canvas& canvas,unsigned option,unsigned current) {
    using namespace save_board;
    constexpr Color blue{42,106,171},sky{82,156,218},ice{234,246,253},
        mint{196,235,249},line{34,86,136};
    canvas.rect(0,0,320,240,blue);
    for(int y=0;y<240;y+=6)canvas.rect(0,y,320,2,line);
    canvas.rect(0,0,320,39,navy);
    canvas.rect(0,37,320,2,sky);
    canvas.text(15,11,"WALKER CASE",3,white);
    canvas.text(202,14,"TAP TO PREVIEW",1,ice);

    for(unsigned n=0;n<walkerCaseNames.size();++n){
        const int y=46+35*static_cast<int>(n);
        const bool focused=n==option;
        const auto rgb=walkerCaseColor(static_cast<WalkerCase>(n),20,97,400,240,56,24,288,192);
        canvas.rect(14,y,292,29,focused?gold:navy);
        canvas.rect(17,y+3,286,23,focused?mint:ice);
        canvas.rect(26,y+6,25,16,Color{rgb.r,rgb.g,rgb.b});
        canvas.rect(26,y+13,25,3,ink);
        canvas.rect(26,y+16,25,6,white);
        canvas.text(61,y+9,walkerCaseNames[n],2,ink);
        if(n==current)canvas.text(232,y+10,"CURRENT",2,line);
    }
    canvas.rect(14,194,139,38,navy);
    canvas.rect(17,197,133,32,ice);
    canvas.text(35,207,"B / CANCEL",2,ink);
    canvas.rect(167,194,139,38,navy);
    canvas.rect(170,197,133,32,mint);
    canvas.text(193,207,"A / APPLY",2,ink);
}

} // namespace pwx::platform
