#include "pwx/ui_theme.hpp"
#include "pwx/walker.hpp"
#include "pwx/session.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstdlib>

using namespace pwx;
static void check(bool value,const char* msg){if(!value){std::cerr<<msg<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    check(argc==3,"expected default theme and session files");
    std::ifstream input(argv[1]);std::ostringstream disk;disk<<input.rdbuf();
    const auto original=defaultUiThemeJson();
    check(disk.str()==original+"\n","default theme template must match renderer");
    std::string error;
    auto defaultTheme=parseUiTheme(original,error);
    check(defaultTheme!=nullptr,"parse default theme");
    for(std::size_t n=0;n<kUiIconCount;++n){
        Framebuffer a,b;a.clear(Shade::Mid);b.clear(Shade::Mid);b.setUiTheme(defaultTheme.get());
        drawUiIcon(a,static_cast<UiIcon>(n),8,8);drawUiIcon(b,static_cast<UiIcon>(n),8,8);
        check(a.pixels()==b.pixels(),"default template must match fallback on nonwhite background");
    }
    auto theme=parseUiTheme("{\"schema\":1,\"icons\":{\"menu.radar\":\""+std::string(256,'3')+"\"}}",error);
    check(theme!=nullptr,"parse partial theme");
    check(!theme->view(UiIcon::MenuDowsing).valid(),"missing icon should fall back");
    for(const auto* bad:{"{}",R"({"schema":2,"icons":{}})",R"({"schema":1,"icons":{"bad":"0"}})",
        R"({"schema":1,"icons":{"menu.radar":"3"}})",R"({"schema":1,"schema":1,"icons":{}})"})
        check(!parseUiTheme(bad,error),"invalid schema/name/size/duplicate rejected");
    std::ifstream sessionFile(argv[2]);std::ostringstream doc;doc<<sessionFile.rdbuf();
    auto session=parseWalkSession(doc.str(),error);
    check(session!=nullptr,"session parse");
    auto game=std::make_unique<WalkerGame>(session->view());
    Framebuffer a,b;
    game->press(Button::Confirm);
    check(game->screen()==Screen::Menu,"enter menu");
    game->draw(a);b.setUiTheme(theme.get());game->draw(b);
    check(a.at(0,21)!=Shade::Ink && b.at(0,21)==Shade::Ink,"real menu render override");
    check(a.at(20,30)==b.at(20,30),"unprovided icon fallback unchanged");
    check(a.pixels()!=b.pixels(),"theme changes render");
    game->press(Button::Right);
    game->draw(a);b.setUiTheme(defaultTheme.get());game->draw(b);
    check(a.pixels()==b.pixels(),"default theme identical in actual menu");
    check(game->walkState().totalSteps==0,"theme leaves gameplay unchanged");
    std::cout<<kUiIconCount<<" named UI slots verified; default and partial runtime themes passed.\n";
}
