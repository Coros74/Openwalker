#include "walk_enhancements.hpp"
#include <cassert>

using namespace pwx::platform;
namespace {
std::array<u8,320*240*3> buffer{};
std::array<u32,7> events{};
unsigned next,frames,restores;
touchPosition touch{};
bool buffered;
}
bool aptMainLoop(){return next<events.size();}
void hidScanInput(){}
u32 hidKeysDown(){return events[next++];}
void hidTouchRead(touchPosition* out){*out=touch;}
void gfxFlushBuffers(){assert(buffered);}
void gfxSwapBuffers(){++frames;}
void gspWaitForVBlank(){}
u8* gfxGetFramebuffer(int screen,int,u16* h,u16* w){
    assert(screen==GFX_BOTTOM&&buffered);*h=240;*w=320;return buffer.data();
}
void gfxSetScreenFormat(int screen,int format){assert(screen==GFX_BOTTOM&&format==GSP_BGR8_OES);}
void gfxSetDoubleBuffering(int screen,bool enable){assert(screen==GFX_BOTTOM);buffered=enable;}
void* consoleInit(int screen,void*){assert(screen==GFX_BOTTOM);buffered=false;++restores;return nullptr;}
int main(){
    pwx::LocalWalkRules rules;
    assert(!rules.noSleep&&!rules.uncappedXp&&!rules.walkingFriendship);
    events={KEY_A,KEY_DDOWN,KEY_A,KEY_TOUCH,KEY_Y};
    touch={21,140};
    unsigned musicPumps=0;
    assert(chooseWalkEnhancements(rules,DepartureMode::Send,[&](bool play){assert(play);++musicPumps;}));
    assert(rules.noSleep&&rules.uncappedXp&&rules.walkingFriendship&&restores==1&&frames==4&&musicPumps==4);
    rules={};next=0;events={KEY_X,KEY_TOUCH};touch={225,182};
    assert(chooseWalkEnhancements(rules,DepartureMode::Local,{}));
    assert(!rules.noSleep&&!rules.uncappedXp&&!rules.walkingFriendship&&restores==2);
    next=0;events={KEY_B};
    assert(!chooseWalkEnhancements(rules,DepartureMode::Send,{})&&restores==3);
    next=0;events={KEY_DDOWN,KEY_DDOWN,KEY_DDOWN,KEY_A};
    assert(chooseWalkEnhancements(rules,DepartureMode::Send,{})&&restores==4);
    next=0;events={KEY_DUP,KEY_A};
    assert(!chooseWalkEnhancements(rules,DepartureMode::Send,{})&&restores==5);
    next=0;events={KEY_TOUCH};touch={20,225};
    assert(!chooseWalkEnhancements(rules,DepartureMode::Local,{})&&restores==6);
}
