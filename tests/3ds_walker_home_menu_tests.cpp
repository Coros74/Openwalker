#include "walker_home_menu.hpp"
#include <cassert>
#include <vector>
#include <fstream>

int main(int argc,char** argv){
    using namespace pwx::platform;
    using namespace pwx::platform::save_board;
    HomeMenu full(true,true);
    assert(full.count==7&&full.action()==HomeAction::LocalStroll);
    assert(full.touch(24,40)==HomeAction::LocalStroll);
    assert(full.touch(24,108)==HomeAction::SendPokemon);
    assert(full.touch(24,176)==HomeAction::ReceiveResults);
    assert(!full.touch(24,73)); // gap
    assert(!full.touch(292,189)&&full.first==1);
    assert(full.touch(24,176)==HomeAction::Recovery);
    assert(!full.touch(292,189)&&full.first==2);
    assert(full.touch(24,176)==HomeAction::ImportPack);
    assert(!full.touch(292,189)&&full.first==3);
    assert(full.touch(24,176)==HomeAction::Case);
    assert(!full.touch(292,189)&&full.first==4);
    assert(full.touch(24,176)==HomeAction::Exit);
    assert(!full.touch(292,189)&&full.first==4);
    assert(!full.touch(292,30)&&full.first==3);
    assert(!full.touch(292,57)&&full.first==0);
    assert(!full.touch(220,224));
    while(full.selected>0)full.move(-1);
    assert(full.action()==HomeAction::LocalStroll);
    full.move(1);assert(full.action()==HomeAction::SendPokemon);
    full.move(1);assert(full.action()==HomeAction::ReceiveResults);
    full.move(1);assert(full.action()==HomeAction::Recovery&&full.first==1);
    for(int i=0;i<12;++i)full.move(1);
    assert(full.action()==HomeAction::Exit&&full.first==4);
    for(int i=0;i<12;++i)full.move(-1);
    assert(full.action()==HomeAction::LocalStroll&&full.first==0);
    assert(!full.touch(70,224)&&full.action()==HomeAction::LocalStroll);

    HomeMenu minimal(false,false);
    assert(minimal.count==3&&minimal.maxFirst()==0);
    assert(minimal.touch(24,40)==HomeAction::ImportPack);
    assert(minimal.touch(24,108)==HomeAction::Case);
    assert(minimal.touch(24,176)==HomeAction::Exit);
    assert(!minimal.touch(292,189)&&minimal.first==0);
    HomeMenu local(true,false);assert(local.count==5);
    assert(local.touch(24,40)==HomeAction::LocalStroll);
    assert(local.touch(24,108)==HomeAction::Recovery);
    assert(local.touch(24,176)==HomeAction::ImportPack);
    HomeMenu wireless(false,true);assert(wireless.count==4&&wireless.action()==HomeAction::Recovery);

    std::vector<std::uint8_t> bytes(320*240*3+2,0xCE);
    Canvas display{bytes.data()+1,320,240};
    const auto at=[&](int x,int y){
        const auto p=display.pixels+3*(x*240+239-y);
        return Color{p[2],p[1],p[0]};
    };
    drawHomeMenu(display,full);
    assert(at(14,25).g==home_ui::green.g);
    assert(at(5,12).b==home_ui::purple.b);
    assert(at(240,55).r==home_ui::whiteCard.r);
    assert(bytes.front()==0xCE&&bytes.back()==0xCE);
    if(argc==2){
        std::ofstream file(argv[1],std::ios::binary);
        file<<"P6\n320 240\n255\n";
        for(int y=0;y<240;++y)for(int x=0;x<320;++x){
            const auto c=at(x,y);
            const char rgb[]={static_cast<char>(c.r),static_cast<char>(c.g),static_cast<char>(c.b)};
            file.write(rgb,3);
        }
    }
    full.scroll(3);
    drawHomeMenu(display,full,"A transfer needs to resume. Close the game before returning your Pokemon.");
    assert(at(20,45).r==home_ui::whiteCard.r);
    assert(at(126,179).g==home_ui::aqua.g);
    assert(bytes.front()==0xCE&&bytes.back()==0xCE);
}
