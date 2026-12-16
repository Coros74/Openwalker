#include "wireless_board.hpp"
#include "return_journal.hpp"
#include <cassert>
#include <fstream>
#include <vector>

using namespace pwx::platform::wireless_board;
namespace {
std::vector<u8> top(400*240*3+2,0xce),bottom(320*240*3+2,0xce);
std::vector<u32> events;
std::size_t next=0;
unsigned restores=0,draws=0;
bool buffered=false;
touchPosition point{};
void prepare(std::initializer_list<u32> keys){events=keys;next=0;}
}
bool aptMainLoop(){return next<events.size();}
void hidScanInput(){}
u32 hidKeysDown(){return events[next++];}
void hidTouchRead(touchPosition* out){*out=point;}
void gfxFlushBuffers(){assert(buffered);}
void gfxSwapBuffers(){++draws;}
void gspWaitForVBlank(){}
void gfxSetScreenFormat(int screen,int format){assert(screen==GFX_BOTTOM&&format==GSP_BGR8_OES);}
void gfxSetDoubleBuffering(int screen,bool enabled){assert(screen==GFX_BOTTOM);buffered=enabled;}
void* consoleInit(int screen,void*){assert(screen==GFX_BOTTOM);buffered=false;++restores;return nullptr;}
u8* gfxGetFramebuffer(int screen,int,u16* h,u16* w){
    assert(buffered);
    *h=240;
    if(screen==GFX_TOP){*w=400;return top.data()+1;}
    assert(screen==GFX_BOTTOM);*w=320;return bottom.data()+1;
}
int main(int argc,char** argv){
    const std::vector<std::string> menu{"Receive returned Pokemon","Resume interrupted departure","Resume authorized return","Back"};
    prepare({KEY_DDOWN,KEY_DDOWN,KEY_A});
    assert(choose("Wireless game saves","Choose an option.",menu)==2);
    prepare({KEY_X,KEY_Y,KEY_TOUCH});point={20,firstRow+pitch+12};
    assert(choose("Wireless game saves","Choose an option.",menu)==1);
    prepare({KEY_TOUCH,KEY_B});point={5,10};
    assert(choose("Wireless game saves","Choose an option.",menu)==-1);
    prepare({KEY_START});
    assert(choose("Wireless game saves","Choose an option.",menu)==-2);
    prepare({KEY_A});
    assert(choose("Confirm","Keep the game CLOSED.",{"Commit","Cancel"},true)==1);
    prepare({KEY_DUP,KEY_A});
    assert(choose("Confirm","Keep the game CLOSED.",{"Commit","Cancel"},true)==0);
    const std::vector<std::string> many{"1","2","3","4","5","6","7","8"};
    prepare({KEY_TOUCH,KEY_A});point={290,195};
    assert(choose("Discover","Choose a receiver.",many)==4);
    assert(restores==7&&!buffered&&draws>0);
    {
        Graphics graphics;
        paint("Receive walk results","Compare all six digits on both screens.",{"Codes match","Disconnect / Back"},1,0,"123 456");
        assert(top.front()==0xce&&top.back()==0xce&&bottom.front()==0xce&&bottom.back()==0xce);
        if(argc==2){
            for(auto pair:{std::pair{&top,400},std::pair{&bottom,320}}){
                std::ofstream file(std::string(argv[1])+std::to_string(pair.second)+".ppm",std::ios::binary);
                file<<"P6\n"<<pair.second<<" 240\n255\n";
                for(int y=0;y<240;++y)for(int x=0;x<pair.second;++x){
                    const auto px=pair.first->data()+1+3*(x*240+239-y);
                    const char rgb[]={static_cast<char>(px[2]),static_cast<char>(px[1]),static_cast<char>(px[0])};
                    file.write(rgb,3);
                }
            }
        }
    }
    assert(restores==8&&!buffered);
    pwx::host::HgssReturn summary{};
    summary.wattsAdded=20;summary.xpAdded=400;summary.oldLevel=12;summary.newLevel=12;
    summary.captures.push_back({1,2});
    pwx::WalkerCheckpoint checkpoint{};
    checkpoint.walk.totalSteps=400;checkpoint.items[0]=4;checkpoint.peer.gifts[0]=5;
    const auto details=pwx::platform::localReturnDetails(summary,checkpoint);
    assert(details=="Close the game/emulator before saving.\nSteps: 400\nWatts added: 20\nEXP gained: 400\nLevels gained: 0\nCaught Pokemon: 1\nItems / gifts: 1 / 1\nA verified backup will be created.");
    // No vertical-only scaling: the 5x7 menu glyph is approximately
    // proportional, centered in its original line box.
    std::array<u8,20*20*3> letter{};
    Canvas canvas{letter.data(),20,20};
    menuText(canvas,2,2,"E",Color{255,255,255});
    int minX=20,minY=20,maxX=-1,maxY=-1;
    for(int x=0;x<20;++x)for(int y=0;y<20;++y)if(letter[(x*20+19-y)*3]){
        minX=std::min(minX,x);minY=std::min(minY,y);
        maxX=std::max(maxX,x);maxY=std::max(maxY,y);
    }
    assert(minX==2&&maxX==7&&minY==4&&maxY==12);
    unsigned pumps=0;
    prepare({KEY_A});
    assert(pwx::platform::reviewLocalReturn(summary,checkpoint,[&]{++pumps;})==1);
    prepare({KEY_DUP,KEY_A});
    assert(pwx::platform::reviewLocalReturn(summary,checkpoint,[&]{++pumps;})==0);
    prepare({KEY_TOUCH});point={20,firstRow+12};
    assert(pwx::platform::reviewLocalReturn(summary,checkpoint)==0);
    prepare({KEY_B});
    assert(pwx::platform::reviewLocalReturn(summary,checkpoint)==-1);
    prepare({KEY_START});
    assert(pwx::platform::reviewLocalReturn(summary,checkpoint)==-2);
    assert(pumps==3&&restores==13&&!buffered);
    assert(top.front()==0xce&&top.back()==0xce&&bottom.front()==0xce&&bottom.back()==0xce);
}
