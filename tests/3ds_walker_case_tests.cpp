#include "walker_case_menu.hpp"
#include <cassert>
#include <vector>

int main(int argc,char** argv){
    using namespace pwx;
    using namespace pwx::platform;
    assert(argc==2);
    const std::string path=argv[1];
    assert(loadWalkerCase(path)==WalkerCase::Poke);
    for(unsigned n=0;n<walkerCaseNames.size();++n){
        const auto skin=static_cast<WalkerCase>(n);
        assert(saveWalkerCase(path,skin));
        assert(loadWalkerCase(path)==skin);
    }
    assert(!saveWalkerCase(path,static_cast<WalkerCase>(99)));
    assert(loadWalkerCase(path)==WalkerCase::Master);
    assert(std::remove(path.c_str())==0);
    assert(loadWalkerCase(path)==WalkerCase::Ultra);
    assert(saveWalkerCase(path,WalkerCase::Great));
    assert(loadWalkerCase(path)==WalkerCase::Great);

    CaseSelection selection{0};
    selection.move(-1);
    assert(selection.option==3);
    selection.move(1);
    assert(selection.option==0);
    assert(selection.touch(14,116)==CaseTouch::None&&selection.option==2);
    assert(selection.touch(305,144)==CaseTouch::None&&selection.option==2);
    assert(selection.touch(305,145)==CaseTouch::None&&selection.option==2);
    assert(selection.touch(14,194)==CaseTouch::Cancel);
    assert(selection.touch(167,231)==CaseTouch::Apply);
    assert(selection.touch(166,231)==CaseTouch::None);
    assert(selection.touch(167,232)==CaseTouch::None);
    std::vector<std::uint8_t> bottom(320*240*3+2,0xCE);
    drawCaseMenu({bottom.data()+1,320,240},selection.option,0);
    assert(bottom.front()==0xCE&&bottom.back()==0xCE);

    constexpr int w=400,h=240;
    std::vector<std::uint8_t> bytes(w*h*3+2,0xCE);
    auto* pixels=bytes.data()+1;
    Framebuffer screen;
    screen.put(0,0,Shade::Ink);
    const auto colorAt=[&](int x,int y){
        const auto p=pixels+3*(x*h+h-1-y);
        return RGB{p[2],p[1],p[0]};
    };
    const auto same=[](RGB a,RGB b){return a.r==b.r&&a.g==b.g&&a.b==b.b;};
    std::array<RGB,4> accents{};
    for(unsigned i=0;i<accents.size();++i){
        drawWalkerCase(pixels,w,h,screen,9,true,static_cast<WalkerCase>(i));
        for(int y=0;y<192;++y)for(int x=0;x<288;++x)
            assert(same(colorAt(x+56,y+24),lcdColor(screen.at(x/3,y/3),9,true)));
        accents[i]=colorAt(20,97);
        for(unsigned j=0;j<i;++j)assert(!same(accents[i],accents[j]));
        assert(colorAt(20,130).r<30&&colorAt(20,200).r>200);
        assert(bytes.front()==0xCE&&bytes.back()==0xCE);
    }
    drawWalkerCase(pixels,w,h,screen,9,false,WalkerCase::Poke);
    assert(same(colorAt(56,24),lcdColor(Shade::Background)));
    assert(colorAt(20,97).r>150);
}
