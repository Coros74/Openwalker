#include "picker_music.hpp"
#include "native_progress.hpp"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace {
std::vector<ndspWaveBuf> queue;
unsigned allocations=0,clears=0,frames=0,restores=0;
bool graphical=false,failNextAlloc=false;
std::array<u8,320*240*3> bottom{};
}
void* linearAlloc(std::size_t n){++allocations;if(failNextAlloc){failNextAlloc=false;return nullptr;}return std::malloc(n);}
void linearFree(void* p){assert(queue.empty());std::free(p);}
void DSP_FlushDataCache(void*,std::size_t){}
void ndspChnReset(int ch){assert(ch==1&&queue.empty());}
void ndspChnSetFormat(int ch,int fmt){assert(ch==1&&fmt==NDSP_FORMAT_MONO_PCM16);}
void ndspChnSetRate(int ch,float rate){assert(ch==1&&rate==44100);}
void ndspChnSetMix(int ch,float*){assert(ch==1);}
void ndspChnWaveBufAdd(int ch,ndspWaveBuf* buf){assert(ch==1);queue.push_back(*buf);}
void ndspChnWaveBufClear(int ch){assert(ch==1);queue.clear();++clears;}
void gfxSetScreenFormat(int screen,int format){assert(screen==GFX_BOTTOM&&format==GSP_BGR8_OES);}
void gfxSetDoubleBuffering(int screen,bool enabled){assert(screen==GFX_BOTTOM);graphical=enabled;}
void* consoleInit(int screen,void*){assert(screen==GFX_BOTTOM);graphical=false;++restores;return nullptr;}
u8* gfxGetFramebuffer(int screen,int,u16* h,u16* w){assert(graphical&&screen==GFX_BOTTOM);*h=240;*w=320;return bottom.data();}
void gfxFlushBuffers(){assert(graphical);}
void gfxSwapBuffers(){assert(graphical);++frames;}
void gspWaitForVBlank(){assert(frames);}
void consoleClear(){}

int main(int argc,char** argv){
    assert(argc==2);
    const std::string path=argv[1];
    pwx::platform::PickerMusic mute(path,false);
    mute.update(true);
    assert(!allocations);
    pwx::platform::PickerMusic player(path,true);
    player.update(true);
    assert(allocations==1&&queue.size()==2);
    assert(!queue[0].looping&&queue[0].nsamples==3);
    assert(queue[1].looping&&queue[1].nsamples==297);
    assert(static_cast<const std::int16_t*>(queue[0].data_vaddr)[0]==0);
    assert(static_cast<const std::int16_t*>(queue[0].data_vaddr)[2]==2);
    assert(static_cast<const std::int16_t*>(queue[1].data_vaddr)[0]==3);
    assert(static_cast<const std::int16_t*>(queue[1].data_vaddr)[296]==299);
    assert(reinterpret_cast<std::uintptr_t>(queue[1].data_vaddr)-
        reinterpret_cast<std::uintptr_t>(queue[0].data_vaddr)==32);
    player.update(false);
    assert(clears==1&&queue.empty());
    failNextAlloc=true;
    player.update(true);
    assert(allocations==3&&queue.size()==3&&!queue[0].looping);
    const auto* stream=static_cast<const std::int16_t*>(queue[0].data_vaddr);
    assert(queue[0].nsamples==4096&&stream[0]==0&&stream[299]==299&&stream[300]==3);
    player.update(false);
    assert(clears==2);
    player.update(true);
    assert(allocations==4&&queue.size()==2&&queue[1].looping);
    assert(std::remove(path.c_str())==0);
    {
        const pwx::platform::TransferProgress progress("Preparing your stroll", "Verifying the backup.");
        assert(graphical&&frames==1&&bottom[12]!=0);
        player.update(true);
        assert(allocations==4&&queue.size()==2);
    }
    assert(!graphical&&restores==1);
    player.update(false);
    assert(clears==3&&queue.empty());
}
