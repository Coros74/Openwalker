#pragma once
#include <3ds.h>
#include <functional>
#include "pwx/session.hpp"
#include "save_preview_board.hpp"
#include "wireless_board.hpp"

namespace pwx::platform {

enum class DepartureMethod { Local, Wifi, LocalWireless, Back, Exit };

inline std::vector<DepartureMethod> departureMethods(bool local,bool wireless){
    std::vector<DepartureMethod> methods;
    if(local)methods.push_back(DepartureMethod::Local);
    if(wireless){methods.push_back(DepartureMethod::Wifi);methods.push_back(DepartureMethod::LocalWireless);}
    methods.push_back(DepartureMethod::Back);
    return methods;
}
inline DepartureMethod chooseDepartureMethod(bool local,bool wireless,const std::function<void(bool)>& pumpMusic){
    const auto methods=departureMethods(local,wireless);
    std::vector<std::string> labels;
    for(auto method:methods){
        switch(method){
        case DepartureMethod::Local: labels.push_back("Local (this device)");break;
        case DepartureMethod::Wifi: labels.push_back("Wi-Fi");break;
        case DepartureMethod::LocalWireless: labels.push_back("Local wireless (3DS)");break;
        default: labels.push_back("Back");break;
        }
    }
    const auto pick=wireless_board::choose("Connection method",
        "Choose where your Pokemon will walk. Local uses this 3DS. Wi-Fi works across platforms; local wireless connects two 3DS devices.",
        labels,true,"Game saves",[&]{if(pumpMusic)pumpMusic(true);});
    if(pick==-2)return DepartureMethod::Exit;
    if(pick<0||static_cast<std::size_t>(pick)>=methods.size())return DepartureMethod::Back;
    return methods[pick];
}
inline bool chooseWalkEnhancements(LocalWalkRules& rules,const std::function<void(bool)>& pumpMusic) {
    using namespace save_board;
    struct BottomGraphics {
        BottomGraphics(){
            gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
            gfxSetDoubleBuffering(GFX_BOTTOM,true);
        }
        ~BottomGraphics(){consoleInit(GFX_BOTTOM,nullptr);}
    } bottom;
    unsigned focus=0;
    constexpr unsigned back=4;
    const unsigned last=back;
    const std::array<bool*,3> flags{{&rules.noSleep,&rules.uncappedXp,&rules.walkingFriendship}};
    const std::array<const char*,3> names{{"NO SLEEP","UNCAPPED EXPERIENCE","WALKING FRIENDSHIP"}};
    const std::array<const char*,3> hints{{"KEEP THE LCD VISIBLE","ALLOW MULTIPLE LEVELS","EARN FRIENDSHIP FROM STEPS"}};
    while(aptMainLoop()){
        hidScanInput();
        const auto keys=hidKeysDown();
        if(keys&(KEY_START|KEY_B))return false;
        if(keys&KEY_Y)return true;
        if(keys&KEY_DUP)focus=(focus+last)%(last+1);
        if(keys&KEY_DDOWN)focus=(focus+1)%(last+1);
        if(keys&KEY_A){
            if(focus<3)*flags[focus]=!*flags[focus];
            else if(focus==3)return true;
            else if(focus==back)return false;
        }
        if(keys&KEY_TOUCH){
            touchPosition t{};hidTouchRead(&t);
            for(unsigned n=0;n<3;++n){
                const auto y=49+n*42;
                if(t.px>=12&&t.px<308&&t.py>=y&&t.py<y+37){
                    focus=n;*flags[n]=!*flags[n];break;
                }
            }
            if(t.py>=180&&t.py<216&&t.px>=12&&t.px<308)return true;
            if(t.py>=219&&t.py<239&&t.px>=12&&t.px<308)return false;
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
            canvas.rect(12,180,296,36,focus==3?gold:navy);
            canvas.rect(14,182,292,32,pale);
            canvas.text(126,193,"CONTINUE",2,ink);
            canvas.rect(12,219,296,20,focus==back?gold:navy);
            canvas.text(144,224,"BACK",2,focus==back?ink:white);
        }
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    return false;
}

} // namespace pwx::platform
