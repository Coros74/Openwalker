#include "pwx/ui_theme.hpp"
#include "pwx/walker.hpp"
#include "pwx/session.hpp"
#include "pwx/dowsing_view.hpp"
#include "pwx/radar_view.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstdlib>

using namespace pwx;
static void check(bool value,const char* msg){if(!value){std::cerr<<msg<<'\n';std::exit(1);}}
struct FixedRandom:RandomSource {
    std::uint32_t value=0;
    std::uint32_t next() noexcept override{return value;}
};
int main(int argc,char** argv){
    check(argc==3,"expected default theme and session files");
    std::ifstream input(argv[1]);std::ostringstream disk;disk<<input.rdbuf();
    const auto original=defaultUiThemeJson();
    check(disk.str()==original+"\n","default theme template must match renderer");
    check(original.size()+1<kMaxUiThemeBytes,"complete editable theme fits portable import bound");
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
    // Exercise real trainer/settings screens using a deliberately distinct
    // local theme, including dynamic clock and maximum native step history.
    auto themeJson=[](const std::initializer_list<std::pair<UiIcon,char>>& entries){
        std::string out="{\"schema\":1,\"icons\":{";
        bool first=true;
        for(const auto& entry:entries) {
            const auto &spec=kUiIconSpecs[static_cast<std::size_t>(entry.first)];
            if(!first)out+=',';
            first=false;
            out+='"';out+=spec.name;out+="\":\"";out+=std::string(spec.width*spec.height,entry.second);out+='"';
        }
        return out+"}}";
    };
    auto cardTheme=parseUiTheme(themeJson({
        {UiIcon::MenuLabelTrainer,'1'},{UiIcon::MenuLabelSettings,'2'},
        {UiIcon::MenuNavReturn,'2'},{UiIcon::MenuNavRight,'1'},{UiIcon::MenuNavLeft,'3'},
        {UiIcon::TrainerIcon,'1'},{UiIcon::CourseIcon,'2'},
        {UiIcon::LcdTime,'1'},{UiIcon::LcdSteps,'2'},{UiIcon::LcdDays,'1'},
        {UiIcon::LcdTotalDays,'2'},{UiIcon::LcdDigit0,'1'},{UiIcon::LcdDigit1,'2'},
        {UiIcon::LcdDigit2,'3'},{UiIcon::LcdDigit3,'1'},{UiIcon::LcdDigit4,'2'},
        {UiIcon::LcdDigit9,'3'},{UiIcon::LcdColon,'3'},{UiIcon::LcdHyphen,'2'},
        {UiIcon::SettingsSound,'1'},{UiIcon::SettingsShade,'2'},
        {UiIcon::CursorRightFilled,'3'},{UiIcon::CursorRightInset,'3'},{UiIcon::CursorRightOutline,'1'},
        {UiIcon::VolumeOff,'1'},{UiIcon::VolumeLow,'2'},{UiIcon::VolumeHigh,'3'},
        {UiIcon::SettingsContrastSample,'2'},{UiIcon::MenuCursorFilled,'3'},{UiIcon::MenuCursorInset,'3'}
    }),error);
    check(cardTheme!=nullptr,"trainer/settings full theme parses");
    WalkerGame card(session->view());
    card.observeTime({5,12,34,9});
    card.press(Button::Confirm);card.press(Button::Right);card.press(Button::Confirm);
    check(card.screen()==Screen::TrainerCard && card.historyPage()==0,"trainer page selected");
    a.setUiTheme(cardTheme.get());card.draw(a);
    check(a.at(0,0)==Shade::Mid && a.at(8,0)==Shade::Light && a.at(88,0)==Shade::Light,
        "trainer heading and native arrows");
    check(a.at(0,16)==Shade::Light && a.at(0,32)==Shade::Mid && a.at(0,48)==Shade::Light,
        "trainer, course and time cells aligned");
    check(a.at(32,48)==Shade::Mid && a.at(40,48)==Shade::Ink && a.at(48,48)==Shade::Ink &&
        a.at(56,48)==Shade::Light && a.at(64,48)==Shade::Mid && a.at(72,48)==Shade::Ink &&
        a.at(80,48)==Shade::Light && a.at(88,48)==Shade::Ink,"six clock digits including leading zero and colons");
    card.press(Button::Right);card.draw(a);
    check(a.at(24,0)==Shade::Mid && a.at(32,0)==Shade::Mid && a.at(40,0)==Shade::Light,
        "history day offset -1 with boxed label");
    check(a.at(56,16)==Shade::Mid && a.at(0,32)==Shade::Mid && a.at(56,48)==Shade::Mid,
        "three accurate aligned history labels");
    check(a.at(48,16)==Shade::Light && a.at(88,32)==Shade::Light && a.at(48,48)==Shade::Light,
        "history zero counts are displayed");
    for(int i=0;i<6;++i)card.press(Button::Right);
    card.draw(a);check(card.historyPage()==7 && a.at(95,15)==Shade::Background,
        "right arrow omitted on last history page");
    WalkState fullHistory;
    fullHistory.history[0]=99999;fullHistory.totalSteps=9999999;fullHistory.days=9999;
    WalkerGame maxCard(session->view(),fullHistory);
    maxCard.press(Button::Confirm);maxCard.press(Button::Right);maxCard.press(Button::Confirm);
    maxCard.press(Button::Right);maxCard.draw(a);
    for(int x=16;x<56;++x)check(a.at(x,16)==Shade::Ink,"all five daily-history digits fit");
    for(int x=64;x<96;++x)check(a.at(x,32)==Shade::Ink,"all four day-count digits fit");
    for(int x=0;x<56;++x)check(a.at(x,48)==Shade::Ink,"all seven lifetime-step digits fit");
    WalkerGame controls(session->view());
    controls.press(Button::Left);controls.press(Button::Confirm);controls.draw(a);
    check(a.at(8,0)==Shade::Mid && a.at(8,16)==Shade::Light && a.at(56,16)==Shade::Mid &&
        a.at(0,20)==Shade::Ink && a.at(24,48)==Shade::Background,"settings select shows labels and cursor only");
    controls.press(Button::Confirm);controls.draw(a);
    check(a.at(0,20)==Shade::Light && a.at(8,40)==Shade::Light &&
        a.at(40,40)==Shade::Mid && a.at(72,40)==Shade::Ink && a.at(64,44)==Shade::Ink,
        "three native volume cells and selection marker");
    controls.press(Button::Right);controls.draw(a);
    check(a.at(0,44)==Shade::Ink && a.at(64,44)==Shade::Background,"volume marker follows selection");
    controls.press(Button::Confirm);controls.press(Button::Left);controls.press(Button::Confirm);
    controls.press(Button::Right);controls.press(Button::Confirm);controls.draw(a);
    check(a.at(48,20)==Shade::Light && a.at(40,32)==Shade::Ink,"shade selected at default contrast level");
    for(int i=0;i<10;++i)check(a.at(8+8*i,40)==Shade::Mid,"all ten shade samples rendered");
    controls.press(Button::Right);controls.draw(a);
    check(a.at(48,32)==Shade::Ink && a.at(40,32)==Shade::Background,"shade cursor follows contrast value");
    // Match photographed gameplay screens at their native pixel positions.
    auto playTheme=parseUiTheme(themeJson({
        {UiIcon::DowsingAttempts,'1'},{UiIcon::DowsingSuffix,'0'},{UiIcon::LcdDigit2,'2'},
        {UiIcon::LcdDigit1,'3'},{UiIcon::LcdDigit0,'1'},
        {UiIcon::DowsingDark,'2'},{UiIcon::DowsingLight,'1'},
        {UiIcon::CursorUpFilled,'3'},{UiIcon::CursorUpInset,'1'},
        {UiIcon::BagFilled,'3'},{UiIcon::CreatureFilled,'1'},{UiIcon::ItemDetail,'2'},
        {UiIcon::MenuLabelInventory,'1'},{UiIcon::MenuNavReturn,'2'},{UiIcon::MenuCursorFilled,'3'},
        {UiIcon::MessageDowsingSearch,'2'},{UiIcon::MessageDowsingFound,'1'},
        {UiIcon::MessageDowsingEmpty,'3'},{UiIcon::MessageDowsingFar,'1'},
        {UiIcon::RadarGrass,'1'},{UiIcon::RadarOneFull,'2'},{UiIcon::RadarReveal,'3'},
        {UiIcon::CursorRightFilled,'3'},{UiIcon::MessageRadarSearch,'2'},{UiIcon::MessageRadarResponse,'1'},
        {UiIcon::BattleHpNative,'2'},{UiIcon::BattleActions,'1'},
        {UiIcon::MessageBattleEncounter,'1'},{UiIcon::MessageBattleCaught,'2'}
    }),error);
    check(playTheme!=nullptr,"full gameplay theme parses");
    a.setUiTheme(playTheme.get());FixedRandom random;WalkState active;active.watts=100;
    ItemInventory found;
    const auto sample=session->view();
    DowsingGame dow;random.value=5u<<5;
    check(dow.begin(active,sample.route,random)==DowsingStart::Started,"Dowsing fixture begins");
    drawDowsing(a,dow,sample.route,sample.sprites.route,found);
    check(a.at(32,0)==Shade::Light && a.at(64,0)==Shade::Mid &&
        a.at(4,40)==Shade::Ink && a.at(5,50)==Shade::Mid,"LEFT, attempts, upward cursor and search message");
    for(int x=0;x<96;++x)check(a.at(x,24)==Shade::Mid,"six grass cells, no hidden treasure spoiler");
    dow.press(Button::Confirm,found);dow.tick(1000,0,random);
    drawDowsing(a,dow,sample.route,sample.sprites.route,found);
    check(a.at(0,24)==Shade::Light && a.at(64,0)==Shade::Ink,"first miss fades grass and decrements attempts");
    dow.press(Button::Confirm,found);dow.press(Button::Confirm,found);
    dow.press(Button::Right,found);dow.press(Button::Confirm,found);dow.tick(1000,0,random);
    drawDowsing(a,dow,sample.route,sample.sprites.route,found);
    check(a.at(84,22)==Shade::Ink && a.at(64,0)==Shade::Light && a.at(1,50)==Shade::Ink,
        "final miss reveals a treasure above the last grass and shows empty message");
    dow.press(Button::Confirm,found);random.value=0;
    check(dow.begin(active,sample.route,random)==DowsingStart::Started,"Dowsing fixture restarts");
    dow.press(Button::Confirm,found);dow.tick(1000,0,random);
    drawDowsing(a,dow,sample.route,sample.sprites.route,found);
    check(a.at(4,24)==Shade::Ink && a.at(95,32)==Shade::Ink && a.at(1,50)==Shade::Light &&
        a.at(90,48)==Shade::Light,"found treasure and joined two-row message frame");
    // Radar cursor, visible ! bubble and reveal marker in the actual grass cells.
    RadarGame radar;
    check(radar.begin(active,sample.encounters,true,random)==RadarStart::Started,"Radar fixture begins");
    drawRadar(a,radar);
    check(a.at(0,8)==Shade::Ink && a.at(8,0)==Shade::Light && a.at(24,0)==Shade::Light,
        "radar starts with cursor and grass; ! remains hidden");
    radar.tick(157,random);drawRadar(a,radar);
    check(a.at(24,0)==Shade::Mid,"native-sized ! bubble on visible patch");
    radar.press(Button::Confirm);drawRadar(a,radar);
    check(a.at(24,0)==Shade::Ink && a.at(1,50)==Shade::Light,"native reveal marker and found prompt");
    // Opponent is on the upper left (mirrored if not fixed-facing);
    // companion on the right; HP segments are drawn in their native cells.
    CaptureInventory caught;BattleGame battle;
    auto foes=sample.encounters;foes[0].fixedFacing=false;
    std::array<Shade,768> wildPixels{},ownPixels{};
    wildPixels.fill(Shade::Background);ownPixels.fill(Shade::Light);wildPixels[0]=Shade::Ink;
    std::array<SpriteView,3> foeArts{{{32,24,wildPixels.data(),wildPixels.size()},{},{}}};
    const SpriteView ownArt{32,24,ownPixels.data(),ownPixels.size()};
    battle.begin(foes[0]);drawBattle(a,battle,{},caught,ownArt,foeArts,foes);
    check(a.at(39,0)==Shade::Ink && a.at(8,0)==Shade::Background &&
        a.at(56,8)==Shade::Light && a.at(56,0)==Shade::Mid && a.at(8,24)==Shade::Mid,
        "opponent mirrors left, companion right, HP above and below");
    check(a.at(0,32)==Shade::Ink && a.at(1,50)==Shade::Light,"encounter joins name and appeared message");
    battle.press(Button::Confirm,active,caught,random);drawBattle(a,battle,{},caught,ownArt,foeArts,foes);
    check(a.at(0,32)==Shade::Light && a.at(95,63)==Shade::Light,"full 96x32 attack/evade/catch artwork");
    battle.press(Button::Confirm,active,caught,random);battle.tick(2250,active,random);
    check(battle.phase()==BattlePhase::Caught,"capture fixture");
    drawBattle(a,battle,{},caught,ownArt,foeArts,foes);
    check(a.at(20,12)==Shade::Light && a.at(8,24)==Shade::Background &&
        a.at(0,32)==Shade::Ink && a.at(1,50)==Shade::Mid,"caught ball, no phantom opponent HP, joined result");
    WalkerGame pack(sample);
    auto packState=*pack.checkpoint();packState.captures={0,kEmptyCapture,kEmptyCapture};
    packState.items={sample.route.items[0].id,0,0};
    check(pack.restore(packState),"mixed inventory fixture");
    pack.press(Button::Left);pack.press(Button::Left);pack.press(Button::Confirm);pack.draw(a);
    check(a.at(8,0)==Shade::Light && a.at(0,0)==Shade::Mid && a.at(8,16)==Shade::Ink &&
        a.at(8,24)==Shade::Light && a.at(24,24)==Shade::Light && a.at(24,40)==Shade::Ink,
        "native title, return, active/held balls, item marker and cursor");
    pack.press(Button::Right);pack.press(Button::Right);pack.draw(a);
    check(pack.inventorySlot()==6 && a.at(24,32)==Shade::Ink && a.at(60,24)==Shade::Mid &&
        a.at(91,47)==Shade::Mid && a.at(0,48)==Shade::Ink,"selected item has full-size detail and boxed name");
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
        side->press(Button::Confirm);side->press(Button::Confirm);side->press(Button::Confirm);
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
