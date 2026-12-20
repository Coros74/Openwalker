#include "pwx/trainer_lcd.hpp"
#include <cstdlib>
#include <iostream>

int main(){
    pwx::Framebuffer screen;
    const auto check=[](bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}};
    pwx::drawTrainerLcd(screen,"Match all six digits","Codes match",true,"123 456");
    const auto pairing=screen.pixels();
    check(screen.at(4,12)==pwx::Shade::Mid,"header line");
    check(screen.at(4,46)==pwx::Shade::Light,"selected button");
    pwx::drawTrainerLcd(screen,"Other trainer: check","Back",false,"123 456");
    for(int y=32;y<42;++y)for(int x=0;x<pwx::kScreenWidth;++x)
        check(pairing[y*pwx::kScreenWidth+x]==screen.at(x,y),"code stays visible after first approval");
    pwx::drawTrainerLcd(screen,"Trainer exchange\ncomplete!","Done",false);
    for(int y=33;y<42;++y)for(int x=0;x<pwx::kScreenWidth;++x)
        check(screen.at(x,y)==pwx::Shade::Background,"completed screen clears the code");
}
