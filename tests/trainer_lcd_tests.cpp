#include "pwx/trainer_lcd.hpp"
#include "pwx/receive_lcd.hpp"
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

    pwx::ReceiveLcdMenu receive;
    const std::string endpoint="255.255.255.255:65535";
    receive.update(1,"Waiting for sender\n"+endpoint,{},{"Back"},true);
    check(receive.text().find(endpoint)!=std::string_view::npos,"full direct endpoint fits on the LCD");
    check(receive.position().empty(),"direct endpoint needs no paging");
    check(receive.select()==0,"Back maps to transport exit");
    receive.update(2,"Match all six digits","123 456",{"Codes match","Back"},true);
    check(receive.selectedLabel()=="Back","pairing defaults to Back");
    receive.move(-1);
    check(receive.selectedLabel()=="Codes match"&&receive.select()==0,"explicit code approval");
    receive.draw(screen);
    const auto receiveCode=screen.pixels();
    receive.update(3,"Sender: check code","123 456",{"Back"},true);
    receive.draw(screen);
    for(int y=32;y<42;++y)for(int x=0;x<pwx::kScreenWidth;++x)
        check(receiveCode[y*pwx::kScreenWidth+x]==screen.at(x,y),"receive code stays visible until sender approves");

    const std::string review="Receive Bulbasaur?\nTrainer: New Trainer\nRoute: Quiet Cave\n"
        "These rewards belong to the previous save. Discard only after a successful activation.";
    const std::vector<std::string> rows={"Keep rewards","Discard and switch","Back"};
    receive.update(100,review,{},rows,true);
    std::string shown;
    unsigned pages=0;
    while(receive.selectedLabel()=="Next page"){
        check(receive.text().size()<=45,"bounded review page");
        shown+=std::string(receive.text())+' ';
        check(receive.select()==-1,"page navigation is not transport approval");
        check(++pages<10,"review pagination terminates");
    }
    shown+=receive.text();
    std::replace(shown.begin(),shown.end(),'\n',' ');
    check(shown.find("Bulbasaur")!=std::string::npos&&shown.find("New Trainer")!=std::string::npos&&
          shown.find("Quiet Cave")!=std::string::npos&&shown.find("successful activation.")!=std::string::npos,
          "review displays trainer, route, reward and final warning");
    check(receive.selectedLabel()=="Back","last page defaults to Back");
    receive.move(-1);
    check(receive.selectedLabel()=="Prev page","previous page available");
    receive.move(-1);
    check(receive.selectedLabel()=="Discard and switch"&&receive.select()==1,"discard choice maps exactly to explicit approval");
    check(receive.selectedLabel().size()<=18,"discard label fully fits");
    receive.move(-1);
    check(receive.selectedLabel()=="Keep rewards"&&receive.select()==0,"keep rewards maps to cancellation row");
    receive.update(100,review+" Changed.",{},rows,true);
    check(receive.selectedLabel()=="Next page","changed review resets old selection");
    receive.update(100,"Pokemon received!\nReady for a stroll.",{},{"Open walker"},true);
    check(receive.selectedLabel()=="Open walker"&&receive.select()==0,"completion exits receive");
    receive.draw(screen);
    for(int y=32;y<42;++y)for(int x=0;x<pwx::kScreenWidth;++x)
        check(screen.at(x,y)==pwx::Shade::Background,"receive completion clears code");
}
