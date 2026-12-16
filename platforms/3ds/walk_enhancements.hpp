#pragma once
#include <3ds.h>
#include <functional>
#include "pwx/session.hpp"
#include "save_preview_board.hpp"

namespace pwx::platform {

enum class WalkTarget { Back, Local, Wireless };

inline WalkTarget chooseWalkEnhancements(LocalWalkRules& rules,bool wireless,
                                         const std::function<void(bool)>& pumpMusic) {
    using namespace save_board;
    struct BottomGraphics {
        BottomGraphics(){
            gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
            gfxSetDoubleBuffering(GFX_BOTTOM,true);
        }
        ~BottomGraphics(){consoleInit(GFX_BOTTOM,nullptr);}
    } bottom;
    unsigned focus=0;
    // All choices, including the departure destination and Back, can be
    // reached with the D-pad and A; Y/X remain optional shortcuts.
    const unsigned back=wireless?5:4;
    const unsigned last=back;
    const std::array<bool*,3> flags{{&rules.noSleep,&rules.uncappedXp,&rules.walkingFriendship}};
    const std::array<const char*,3> names{{"NO SLEEP","UNCAPPED EXPERIENCE","WALKING FRIENDSHIP"}};
    const std::array<const char*,3> hints{{"KEEP THE LCD VISIBLE","ALLOW MULTIPLE LEVELS","EARN FRIENDSHIP FROM STEPS"}};
    while(aptMainLoop()){
        hidScanInput();
        const auto keys=hidKeysDown();
        if(keys&(KEY_START|KEY_B))return WalkTarget::Back;
        if(keys&KEY_Y)return WalkTarget::Local;
        if(wireless&&(keys&KEY_X))return WalkTarget::Wireless;
        if(keys&KEY_DUP)focus=(focus+last)%(last+1);
        if(keys&KEY_DDOWN)focus=(focus+1)%(last+1);
        if(wireless&&focus==3&&(keys&KEY_DRIGHT))focus=4;
        if(wireless&&focus==4&&(keys&KEY_DLEFT))focus=3;
        if(keys&KEY_A){
            if(focus<3)*flags[focus]=!*flags[focus];
            else if(focus==3)return WalkTarget::Local;
            else if(focus==back)return WalkTarget::Back;
            else if(wireless)return WalkTarget::Wireless;
        }
        if(keys&KEY_TOUCH){
            touchPosition t{};hidTouchRead(&t);
            for(unsigned n=0;n<3;++n){
                const auto y=49+n*42;
                if(t.px>=12&&t.px<308&&t.py>=y&&t.py<y+37){
                    focus=n;*flags[n]=!*flags[n];break;
                }
            }
            if(t.py>=180&&t.py<216){
                if(t.px>=12&&t.px<154)return WalkTarget::Local;
                if(wireless&&t.px>=166&&t.px<308)return WalkTarget::Wireless;
            }
            if(t.py>=219&&t.py<239&&t.px>=12&&t.px<308)return WalkTarget::Back;
        }
        if(pumpMusic)pumpMusic(true);
        u16 h=0,w=0;
        if(auto* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&h,&w)){
            const Canvas canvas{pixels,w,h};
            constexpr Color water{39,99,151},pale{218,241,252};
            canvas.rect(0,0,w,h,water);
            canvas.rect(0,0,w,41,navy);
            canvas.text(14,11,"WALK ENHANCEMENTS",3,white);
            canvas.text(14,30,"OPTIONAL - OFF IS AUTHENTIC",1,muted);
            for(unsigned n=0;n<3;++n){
                const int y=49+static_cast<int>(n)*42;
                canvas.rect(12,y,296,37,n==focus?gold:navy);
                canvas.rect(14,y+2,292,33,pale);
                canvas.text(22,y+7,names[n],2,ink);
                canvas.text(22,y+22,hints[n],1,ink);
                canvas.text(262,y+12,*flags[n]?"ON":"OFF",2,ink);
            }
            canvas.rect(12,180,142,36,focus==3?gold:navy);
            canvas.rect(14,182,138,32,pale);
            canvas.text(45,193,"THIS 3DS",2,ink);
            if(wireless){
                canvas.rect(166,180,142,36,focus==4?gold:navy);
                canvas.rect(168,182,138,32,pale);
                canvas.text(208,193,"WI-FI",2,ink);
            }
            canvas.rect(12,219,296,20,focus==back?gold:navy);
            canvas.text(144,224,"BACK",2,focus==back?ink:white);
        }
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    return WalkTarget::Back;
}

} // namespace pwx::platform
