#pragma once

#include <3ds.h>
#include <cstdio>
#include "picker_font.hpp"

namespace pwx::platform {
// A scoped status card stays visible during synchronous save/backup work.
// Restore the legacy console before handing back to callers that use it.
class TransferProgress {
public:
    TransferProgress(std::string_view heading,std::string_view detail) {
        using namespace save_board;
        gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
        gfxSetDoubleBuffering(GFX_BOTTOM,true);
        u16 h=0,w=0;
        if(auto* pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&h,&w)){
            const Canvas c{pixels,w,h};
            constexpr Color purple{99,82,217},line{77,63,182},
                edge{37,54,92},paper{247,251,250},aqua{126,211,208};
            c.rect(0,0,w,h,purple);
            for(int y=0;y<h;y+=8)c.rect(0,y,w,1,line);
            c.rect(10,28,300,184,edge);
            c.rect(13,31,294,178,paper);
            c.rect(13,31,294,30,aqua);
            menuText(c,21,42,"OpenWalker / Transfer",ink);
            text(c,21,75,heading,2,34,105);
            text(c,21,113,detail,1,39,155);
            menuText(c,21,172,"This may take a minute.",ink);
            menuText(c,21,187,"Keep the system powered on.",ink);
        }
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    ~TransferProgress(){consoleInit(GFX_BOTTOM,nullptr);}
    TransferProgress(const TransferProgress&)=delete;
    TransferProgress& operator=(const TransferProgress&)=delete;
private:
    static void text(const save_board::Canvas& c,int x,int y,std::string_view value,int scale,
                     std::size_t maxChars,int lastY){
        using namespace save_board;
        while(!value.empty()&&y<=lastY){
            auto length=std::min(value.size(),maxChars);
            const auto newline=value.find('\n');
            if(newline<length)length=newline;
            else if(length<value.size()&&value[length]!=' '){
                const auto space=value.substr(0,length).find_last_of(' ');
                if(space!=value.npos&&space)length=space;
            }
            if(scale==1)menuText(c,x,y,value.substr(0,length),ink);
            else c.text(x,y,value.substr(0,length),scale,ink);
            value.remove_prefix(length);
            while(!value.empty()&&(value.front()==' '||value.front()=='\n'))value.remove_prefix(1);
            y+=15;
        }
    }
};
// Transfer screens use the bottom text console. Flush and wait for an LCD
// refresh before doing synchronous SD I/O; otherwise the prompt can remain
// visible for the entire operation and look like a hang.
inline void showTransferProgress(const char* heading, const char* detail) {
    consoleClear();
    std::printf("OpenWalker\n\n%s\n\n%s\n\nThis may take a minute.\nPlease do not power off the system.\n", heading, detail);
    std::fflush(stdout);
    gfxFlushBuffers();
    gspWaitForVBlank();
}
}
