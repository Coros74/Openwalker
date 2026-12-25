#include "walk_enhancements.hpp"
#include <cassert>

using namespace pwx::platform;
namespace {
std::array<u8,320*240*3> buffer{};
std::array<u8,400*240*3> top{};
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
    assert(buffered);*h=240;
    if(screen==GFX_TOP){*w=400;return top.data();}
    assert(screen==GFX_BOTTOM);*w=320;return buffer.data();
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
    assert(chooseWalkEnhancements(rules,[&](bool play){assert(play);++musicPumps;}));
    assert(rules.noSleep&&rules.uncappedXp&&rules.walkingFriendship&&restores==1&&frames==4&&musicPumps==4);
    rules={};next=0;events={KEY_X,KEY_TOUCH};touch={225,182};
    assert(chooseWalkEnhancements(rules,{}));
    assert(!rules.noSleep&&!rules.uncappedXp&&!rules.walkingFriendship&&restores==2);
    next=0;events={KEY_B};
    assert(!chooseWalkEnhancements(rules,{})&&restores==3);
    next=0;events={KEY_DDOWN,KEY_DDOWN,KEY_DDOWN,KEY_A};
    assert(chooseWalkEnhancements(rules,{})&&restores==4);
    next=0;events={KEY_DUP,KEY_A};
    assert(!chooseWalkEnhancements(rules,{})&&restores==5);
    next=0;events={KEY_TOUCH};touch={20,225};
    assert(!chooseWalkEnhancements(rules,{})&&restores==6);
    assert(departureMethods(true,false)==std::vector<DepartureMethod>({DepartureMethod::Local,DepartureMethod::Back}));
    assert(departureMethods(false,true)==std::vector<DepartureMethod>({DepartureMethod::Wifi,DepartureMethod::LocalWireless,DepartureMethod::Back}));
    assert(departureMethods(true,true)==std::vector<DepartureMethod>({DepartureMethod::Local,DepartureMethod::Wifi,DepartureMethod::LocalWireless,DepartureMethod::Back}));
    next=0;events={KEY_TOUCH};touch={20,wireless_board::firstRow+12};
    assert(chooseDepartureMethod(true,true,{})==DepartureMethod::Local);
    next=0;events={KEY_TOUCH};touch={20,wireless_board::firstRow+wireless_board::pitch+12};
    assert(chooseDepartureMethod(true,true,{})==DepartureMethod::Wifi);
    next=0;events={KEY_DUP,KEY_A};
    assert(chooseDepartureMethod(true,true,{})==DepartureMethod::LocalWireless);
    next=0;events={KEY_A};
    assert(chooseDepartureMethod(true,false,{})==DepartureMethod::Back);
    next=0;events={KEY_START};
    assert(chooseDepartureMethod(true,true,{})==DepartureMethod::Exit);
    next=0;events={KEY_TOUCH};touch={20,wireless_board::firstRow+12};
    assert(chooseDepartureMethod(true,false,{})==DepartureMethod::Local);
}
