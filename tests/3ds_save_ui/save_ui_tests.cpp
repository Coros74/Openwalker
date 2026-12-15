#include <3ds.h>
#include "save_manager.hpp"
#include "save_preview_board.hpp"
#include "pwx/host/save_file.hpp"
#include <cassert>
#include <algorithm>
#include <array>
static constexpr std::array<u32,28> inputs(){
    std::array<u32,28> sequence{};
    for(unsigned i=1;i<=9;++i)sequence[i]=KEY_DDOWN;
    for(unsigned i=10;i<=18;++i)sequence[i]=KEY_DUP;
    const u32 rest[]{KEY_A,KEY_A,KEY_DDOWN,KEY_DRIGHT,KEY_A,KEY_A,KEY_B,KEY_B,KEY_START};
    for(unsigned i=0;i<9;++i)sequence[19+i]=rest[i];
    return sequence;
}
static constexpr auto steps=inputs();
static std::size_t step=0,frames=0;
static std::array<u8,400*240*3> pixels;
bool aptMainLoop(){return step<steps.size();}
void hidScanInput(){}
u32 hidKeysDown(){return steps[step++];}
void gfxFlushBuffers(){}
void gfxSwapBuffers(){++frames;}
void gspWaitForVBlank(){}
void consoleClear(){}
u8* gfxGetFramebuffer(int,int,u16* h,u16* w){*h=240;*w=400;return pixels.data();}
namespace pwx::host{
std::optional<std::vector<std::uint8_t>> readHgssSaveFile(const std::string& path,std::string&){assert(path=="sdmc:/00-Trial.SAV3");return std::vector<std::uint8_t>(kHgssSaveSize);}
std::optional<SavePreview> previewHgss(const std::uint8_t*,std::size_t,std::string&){
 SavePreview p;p.game="SoulSilver";p.trainerName="Isaac";p.unlockedRoutes={1};p.routes.push_back({1,1,"Refreshing Field","A test field."});
 p.pokemon.push_back({{1,1},25,5,0,0,false,false,"Pikachu"});p.pokemon.push_back({{1,8},81,7,0,0,false,false,"Magnemite"});return p;
}
}
int main(){
    using namespace pwx::platform::save_board;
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
        pixels.fill(pwx::Shade::Ink);return true;
    };
    assert(!pwx::platform::runSaveManager(art));
    assert(artLookups==2);
    assert(step==steps.size()&&frames==steps.size()-1);
    assert(std::any_of(pixels.begin(),pixels.end(),[](auto x){return x!=0;}));
}
