#include <3ds.h>
#include "save_manager.hpp"
#include "native_progress.hpp"
#include "native_controller.hpp"
#include "save_preview_board.hpp"
#include "pwx/host/save_file.hpp"
#include <cassert>
#include <algorithm>
#include <array>
#include <filesystem>
#include <vector>
static constexpr std::array<u32,28> inputs(){
    std::array<u32,28> sequence{};
    for(unsigned i=1;i<=9;++i)sequence[i]=KEY_DDOWN;
    for(unsigned i=10;i<=18;++i)sequence[i]=KEY_DUP;
    const u32 rest[]{KEY_A,KEY_A,KEY_DDOWN,KEY_TOUCH,KEY_TOUCH,KEY_A,KEY_B,KEY_B,KEY_B};
    for(unsigned i=0;i<9;++i)sequence[19+i]=rest[i];
    return sequence;
}
static std::vector<u32> steps;
static bool nested=false;
static std::size_t step=0,frames=0;
static std::array<u8,400*240*3> pixels;
using BottomFrame=std::array<u8,320*240*3>;
static std::array<BottomFrame,2> bottom;
static BottomFrame shownBeforeDraw;
static bool doubleBuffered=false;
static unsigned front=0,graphicalFrames=0,drawnBuffers=0;
static unsigned switches=0,restores=0,flushes=0,vblanks=0,clears=0;
void hidTouchRead(touchPosition* pos){*pos=nested?touchPosition{50,211}:step==24?touchPosition{270,211}:touchPosition{65,75};}
void gfxSetDoubleBuffering(int screen,bool enabled){
    assert(screen==GFX_BOTTOM&&enabled);
    doubleBuffered=enabled;
    shownBeforeDraw=bottom[front];
}
void gfxSetScreenFormat(int screen,int format){assert(screen==GFX_BOTTOM&&format==GSP_BGR8_OES);++switches;}
void* consoleInit(int screen,void*){
    assert(screen==GFX_BOTTOM);++restores;
    doubleBuffered=false; // libctru's console restores its single-buffer mode
    return nullptr;
}
bool aptMainLoop(){return step<steps.size();}
void hidScanInput(){}
u32 hidKeysDown(){return steps[step++];}
void gfxFlushBuffers(){++flushes;}
void gfxSwapBuffers(){
    using namespace pwx::platform::save_board;
    ++frames;
    if(doubleBuffered){
        // A full render must never modify the visible buffer before the swap.
        assert(bottom[front]==shownBeforeDraw);
        front^=1;
        shownBeforeDraw=bottom[front];
        drawnBuffers|=1u<<front;
        ++graphicalFrames;
    }
    if(!nested&&step==20){
        // The comma in WELCOME, TRAINER must be a comma, not the fallback '?'.
        assert(glyph(',')==(Glyph{0,0,0,2,4}));
    }
    if(doubleBuffered&&!nested&&(step==21||step==23)){
        // An opaque 32x24 sprite must leave every edge of its frame intact.
        const int x=step==21?10:49,y=step==21?39:68;
        auto check=[&](int px,int py){
            const auto i=(px*240+239-py)*3;
            assert(bottom[front][i]==65&&bottom[front][i+1]==92&&bottom[front][i+2]==213);
        };
        for(int dx=0;dx<36;++dx){check(x+dx,y);check(x+dx,y+26);}
        for(int dy=0;dy<27;++dy){check(x,y+dy);check(x+35,y+dy);}
        const auto center=((x+10)*240+239-(y+10))*3;
        assert(bottom[front][center]==0&&bottom[front][center+1]==0&&bottom[front][center+2]==255);
        const auto topCenter=(70*240+239-95)*3;
        assert(pixels[topCenter]==0&&pixels[topCenter+1]==0&&pixels[topCenter+2]==255);
    }
    if(!nested&&step==25){
        std::array<u8,400*240*3> expected{};
        Canvas top{expected.data(),400,240};
        top.text(39,147,"Magnemite  LV 7",2,ink);
        top.text(39,171,"BOX 1 / SLOT 8",2,ink);
        unsigned found=0;
        for(std::size_t i=0;i<expected.size();++i)
            if(expected[i]){assert(expected[i]==pixels[i]);++found;}
        assert(found>0);
        std::array<u8,320*240*3> expectedBottom{};
        Canvas lower{expectedBottom.data(),320,240};
        lower.text(17,123,"NATIVE WALKER SLOT IN USE",2,{165,57,45});
        lower.text(17,138,"OR UNKNOWN.",2,{165,57,45});
        found=0;
        for(std::size_t i=0;i<expectedBottom.size();++i)
            if(expectedBottom[i]){assert(expectedBottom[i]==bottom[front][i]);++found;}
        assert(found>0);
    }
}
void gspWaitForVBlank(){++vblanks;}
void consoleClear(){++clears;}
u8* gfxGetFramebuffer(int screen,int,u16* h,u16* w){*h=240;*w=screen==GFX_BOTTOM?320:400;return screen==GFX_BOTTOM?bottom[front^unsigned(doubleBuffered)].data():pixels.data();}
namespace pwx::host{
std::optional<std::vector<std::uint8_t>> readHgssSaveFile(const std::string& path,std::string&){assert(path==(nested?"sdmc:/saves/00-Trial.SAV3":"sdmc:/00-Trial.SAV3"));return std::vector<std::uint8_t>(kHgssSaveSize);}
std::optional<SavePreview> previewHgss(const std::uint8_t*,std::size_t,std::string&){
 SavePreview p;p.game="SoulSilver";p.trainerName="Isaac";p.nativeState=2;p.unlockedRoutes={1};p.routes.push_back({1,1,"Refreshing Field","A test field."});
 p.pokemon.push_back({{1,1},25,5,0,0,false,false,"Pikachu"});p.pokemon.push_back({{1,8},81,7,0,0,false,false,"Magnemite"});return p;
}
}
int main(){
    using namespace pwx::platform::save_board;
    using pwx::Button;
    using pwx::platform::walkerDirection;
    assert(walkerDirection(KEY_DUP)==Button::Left);
    assert(walkerDirection(KEY_DDOWN)==Button::Right);
    assert(walkerDirection(KEY_DLEFT)==Button::Left);
    assert(walkerDirection(KEY_DRIGHT)==Button::Right);
    assert(walkerDirection(KEY_DLEFT|KEY_DUP)==Button::Left);
    assert(walkerDirection(KEY_A,Button::Right)==Button::Right);
    assert(!walkerDirection(KEY_A));
    pwx::platform::showTransferProgress("Preparing your stroll...", "Creating a verified backup.");
    assert(clears==1&&flushes==1&&vblanks==1); // feedback reaches LCD before SD write
    std::array<u8,14> guarded{};
    guarded.front()=91; guarded.back()=92;
    Canvas clipped{guarded.data()+1,2,2};
    clipped.rect(-2,-2,8,8,gold);
    assert(guarded.front()==91&&guarded.back()==92);
    for(unsigned n=1;n<13;n+=3){
        assert(guarded[n]==gold.b&&guarded[n+1]==gold.g&&guarded[n+2]==gold.r);
    }
    unsigned artLookups=0;
    auto art=[&](const pwx::Encounter& p,pwx::platform::BoxPreviewPixels& pixels){
        assert(p.species==25||p.species==81);++artLookups;
        pixels.fill(pwx::platform::boxPixel(255,0,0));return true;
    };
    const auto original=inputs();
    steps.assign(original.begin(),original.end());
    bool musicPlaying=false;
    unsigned musicStarts=0;
    auto music=[&](bool playing){if(playing&&!musicPlaying)++musicStarts;musicPlaying=playing;};
    assert(pwx::platform::runSaveManager(art,music));
    assert(musicStarts==1&&!musicPlaying);
    assert(artLookups==2);
    assert(switches==1&&restores==1);
    assert(graphicalFrames>=2&&drawnBuffers==3&&!doubleBuffered);
    assert(std::any_of(bottom[front].begin(),bottom[front].end(),[](auto x){return x!=0;}));
    assert(step==steps.size()&&frames==steps.size()-1);
    assert(std::any_of(pixels.begin(),pixels.end(),[](auto x){return x!=0;}));
    // Start in a nested directory; one touch on BACK from boxes returns to
    // the walker, rather than requiring repeated parent-folder navigation.
    std::filesystem::create_directory("sdmc:/saves");
    std::filesystem::copy_file("sdmc:/00-Trial.SAV3","sdmc:/saves/00-Trial.SAV3");
    nested=true;step=0;steps={KEY_A,KEY_A,KEY_A,KEY_TOUCH};
    assert(pwx::platform::runSaveManager(art,music));
    assert(step==steps.size()&&!doubleBuffered&&!musicPlaying&&musicStarts==2);
    std::filesystem::remove_all("sdmc:/saves");
}
