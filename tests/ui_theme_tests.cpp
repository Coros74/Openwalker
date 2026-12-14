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
    check(a.at(0,24)!=Shade::Ink && b.at(0,24)==Shade::Ink,"real menu render override");
    check(a.at(20,30)==b.at(20,30),"unprovided icon fallback unchanged");
    check(a.pixels()!=b.pixels(),"theme changes render");
    game->press(Button::Right);
    game->draw(a);b.setUiTheme(defaultTheme.get());game->draw(b);
    check(a.pixels()==b.pixels(),"default theme identical in actual menu");
    check(game->walkState().totalSteps==0,"theme leaves gameplay unchanged");
    // Native-size labels, arrows, cursor and decimal cells are all independently
    // authorable. Draw the Dowsing menu at a known balance and sample their
    // actual positions, including zero and the original four-digit limit.
    auto fullMenu=parseUiTheme("{\"schema\":1,\"icons\":{\"menu.label-dowsing\":\""+std::string(1280,'1')+
        "\",\"menu.navigation-left\":\""+std::string(128,'2')+
        "\",\"menu.navigation-right\":\""+std::string(128,'3')+
        "\",\"menu.cursor-filled\":\""+std::string(64,'1')+
        "\",\"menu.cursor-inset\":\""+std::string(64,'1')+
        "\",\"menu.dowsing\":\""+std::string(256,'2')+
        "\",\"lcd.digit-3\":\""+std::string(128,'3')+
        "\",\"lcd.digit-0\":\""+std::string(128,'2')+
        "\",\"lcd.digit-9\":\""+std::string(128,'1')+
        "\",\"lcd.watts\":\""+std::string(256,'1')+
        "\",\"lcd.slash\":\""+std::string(128,'2')+"\"}}",error);
    check(fullMenu!=nullptr,"full native menu theme parses");
    WalkerGame menu(session->view());
    menu.press(Button::Right);menu.press(Button::Right);
    check(menu.selection()==1 && menu.screen()==Screen::Menu,"select Dowsing");
    a.setUiTheme(fullMenu.get());menu.draw(a);
    check(a.at(8,0)==Shade::Light && a.at(87,15)==Shade::Light,"full menu title raster");
    check(a.at(0,0)==Shade::Mid && a.at(95,15)==Shade::Ink,"full navigation raster cells");
    check(a.at(20,19)==Shade::Light && a.at(27,26)==Shade::Light,"full cursor above Dowsing");
    check(a.at(16,27)==Shade::Mid && a.at(31,42)==Shade::Mid,"menu icon at native arc position");
    check(a.at(8,48)==Shade::Ink && a.at(24,48)==Shade::Light &&
        a.at(40,48)==Shade::Mid && a.at(72,48)==Shade::Mid &&
        a.at(80,48)==Shade::Light,"cost, slash, zero balance and watt glyph");
    check(a.at(16,44)==Shade::Background,"no obsolete underline below icon");
    auto menuState=*menu.checkpoint();menuState.walk.watts=9999;
    check(menu.restore(menuState),"restore max watt balance");
    menu.press(Button::Right);menu.press(Button::Right);menu.draw(a);
    for(int x=48;x<80;++x)check(a.at(x,48)==Shade::Light,"all four balance digits fit");
    menu.press(Button::Right);menu.draw(a);
    check(a.at(40,48)==Shade::Background && a.at(24,48)==Shade::Background,"free menu entry omits cost and slash");
    // Use deliberately distinguishable pixels in the existing 8x8 item
    // and ball slots. Older themes can style the home strip unchanged.
    auto inventoryTheme=parseUiTheme("{\"schema\":1,\"icons\":{\"inventory.pokeball\":\""+std::string(64,'1')+
        "\",\"inventory.item\":\""+std::string(64,'2')+"\",\"home.steps\":\""+std::string(49,'3')+
        "\",\"home.watts\":\""+std::string(54,'3')+"\"}}",error);
    check(inventoryTheme!=nullptr,"legacy inventory theme parses");
    WalkerGame home(session->view());
    home.addSteps(99999);
    auto checkpoint=home.checkpoint();
    check(checkpoint.has_value(),"home checkpoint");
    a.setUiTheme(inventoryTheme.get());
    b.setUiTheme(nullptr);
    home.draw(b);
    check(b.at(93,48)==Shade::Ink,"native-style home divider");
    for(const auto captures:{0,1,3})for(const auto items:{0,2,3}) {
        for(int i=0;i<3;++i) {
            checkpoint->captures[i]=i<captures?static_cast<std::uint8_t>(i):kEmptyCapture;
            checkpoint->items[i]=i<items?session->view().route.items[0].id:0;
        }
        check(home.restore(*checkpoint),"restore fixture inventory");
        home.draw(a);
        for(int y=49;y<64;++y)for(int x=0;x<48;++x) {
            const auto want=y<56?Shade::Background:x<24?
                (x/8<captures?Shade::Light:Shade::Background):
                ((x-24)/8<items?Shade::Mid:Shade::Background);
            if(a.at(x,y)!=want)std::cerr<<"capture "<<captures<<" item "<<items<<" x "<<x<<" y "<<y<<" expected "<<static_cast<int>(want)<<" actual "<<static_cast<int>(a.at(x,y))<<'\n';
            check(a.at(x,y)==want,"home draw exact inventory slot or empty space");
        }
        for(int y=49;y<64;++y)for(int x=48;x<96;++x)
            check(a.at(x,y)==b.at(x,y),"home inventory does not overlap max step counter");
    }
    // The note is rendered on the actual peer presentation, not just
    // sampled from the theme table or isolated fallback drawer.
    auto noteTheme=parseUiTheme("{\"schema\":1,\"icons\":{\"peer.note-full\":\""+std::string(64,'2')+
        "\",\"peer.note\":\""+std::string(15,'1')+"\"}}",error);
    auto legacyNote=parseUiTheme("{\"schema\":1,\"icons\":{\"peer.note\":\""+std::string(15,'1')+"\"}}",error);
    check(noteTheme && legacyNote,"new and legacy musical note theme formats");
    WalkerGame left(session->view()),right(session->view());
    PeerId idA{},idB{};idA[0]=1;idB[0]=2;
    check(left.setPeerIdentity(idA)&&right.setPeerIdentity(idB),"peer fixture identity");
    for(auto* side:{&left,&right}) {
        side->observeTime({1,1,0});
        side->press(Button::Confirm);side->press(Button::Confirm);
        check(side->outgoingPeer().has_value(),"peer fixture offer");
    }
    check(left.completePeer(*right.outgoingPeer())==PeerStatus::Ready,"enter peer presentation");
    left.tick(4000);
    const auto noteX=(96-8*left.lastPeerGift().notes)/2;
    a.setUiTheme(noteTheme.get());left.draw(a);
    check(a.at(noteX,8)==Shade::Mid && a.at(noteX+7,15)==Shade::Mid,"full native musical-note theme rendered intact");
    a.setUiTheme(legacyNote.get());left.draw(a);
    check(a.at(noteX+2,9)==Shade::Light && a.at(noteX+4,13)==Shade::Light,"older note artwork still rendered");
    std::cout<<kUiIconCount<<" named UI slots verified; default and partial runtime themes passed.\n";
}
