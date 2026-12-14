#include "pwx/ui_theme.hpp"
#include <algorithm>

namespace pwx {
namespace {
void outline(Framebuffer& f,int x,int y,int w,int h) noexcept {
    f.fill(x,y,w,1,Shade::Ink);f.fill(x,y+h-1,w,1,Shade::Ink);
    f.fill(x,y,1,h,Shade::Ink);f.fill(x+w-1,y,1,h,Shade::Ink);
}
// Original slender pixel fonts for the default theme. Native artwork is
// optional and comes only from the user's own extracted ROM.
using TitleGlyph=std::array<unsigned char,7>;
TitleGlyph titleGlyph(char c) noexcept {
    switch(c) {
    case 'A':return {6,9,9,15,9,9,9};
    case 'B':return {14,9,9,14,9,9,14};
    case 'C':return {7,8,8,8,8,8,7};
    case 'D':return {14,9,9,9,9,9,14};
    case 'E':return {15,8,8,14,8,8,15};
    case 'F':return {15,8,8,14,8,8,8};
    case 'G':return {7,8,8,11,9,9,7};
    case 'H':return {9,9,9,15,9,9,9};
    case 'I':return {7,2,2,2,2,2,7};
    case 'J':return {3,1,1,1,9,9,6};
    case 'K':return {9,10,12,12,10,9,9};
    case 'L':return {8,8,8,8,8,8,15};
    case 'M':return {9,15,15,9,9,9,9};
    case 'N':return {9,13,13,11,11,9,9};
    case 'O':return {6,9,9,9,9,9,6};
    case 'P':return {14,9,9,14,8,8,8};
    case 'Q':return {6,9,9,9,11,10,5};
    case 'R':return {14,9,9,14,10,9,9};
    case 'S':return {7,8,8,6,1,1,14};
    case 'T':return {15,6,6,6,6,6,6};
    case 'U':return {9,9,9,9,9,9,6};
    case 'V':return {9,9,9,9,9,6,6};
    case 'W':return {9,9,9,9,15,15,9};
    case 'X':return {9,9,6,6,6,9,9};
    case 'Y':return {9,9,9,6,6,6,6};
    case 'Z':return {15,1,2,4,8,8,15};
    case 'a':return {0,0,6,1,7,9,7};
    case 'b':return {8,8,14,9,9,9,14};
    case 'c':return {0,0,7,8,8,8,7};
    case 'd':return {1,1,7,9,9,9,7};
    case 'e':return {0,0,6,9,15,8,7};
    case 'f':return {3,4,14,4,4,4,4};
    case 'g':return {0,0,7,9,7,1,6};
    case 'h':return {8,8,14,9,9,9,9};
    case 'i':return {2,0,6,2,2,2,7};
    case 'j':return {1,0,1,1,1,9,6};
    case 'k':return {8,8,9,10,12,10,9};
    case 'l':return {6,2,2,2,2,2,7};
    case 'm':return {0,0,15,15,9,9,9};
    case 'n':return {0,0,14,9,9,9,9};
    case 'o':return {0,0,6,9,9,9,6};
    case 'p':return {0,0,14,9,14,8,8};
    case 'q':return {0,0,7,9,7,1,1};
    case 'r':return {0,0,11,12,8,8,8};
    case 's':return {0,0,7,8,6,1,14};
    case 't':return {4,4,14,4,4,4,3};
    case 'u':return {0,0,9,9,9,9,7};
    case 'v':return {0,0,9,9,9,6,6};
    case 'w':return {0,0,9,9,9,15,6};
    case 'x':return {0,0,9,9,6,9,9};
    case 'y':return {0,0,9,9,7,1,6};
    case 'z':return {0,0,15,1,6,8,15};
    case '0':return {6,9,9,9,9,9,6};
    case '1':return {2,6,2,2,2,2,7};
    case '2':return {6,9,1,2,4,8,15};
    case '3':return {14,1,1,6,1,1,14};
    case '4':return {9,9,9,15,1,1,1};
    case '5':return {15,8,8,14,1,1,14};
    case '6':return {6,8,8,14,9,9,6};
    case '7':return {15,1,2,2,4,4,4};
    case '8':return {6,9,9,6,9,9,6};
    case '9':return {6,9,9,7,1,1,6};
    case '-':return {0,0,0,7,0,0,0};
    case '.':return {0,0,0,0,0,0,2};
    case ':':return {0,0,2,0,0,2,0};
    case '\'':return {2,2,0,0,0,0,0};
    case '!':return {2,2,2,2,2,0,2};
    case '&':return {6,9,10,4,10,9,6};
    case ' ':return {};
    default:return {6,9,1,2,2,0,2};
    }
}
void tallText(Framebuffer& f,int x,int y,std::string_view text) noexcept {
    for(int shade=1;shade>=0;--shade) {
        int xx=x;
        for(char c:text) {
            const auto glyph=titleGlyph(c);
            for(int row=0;row<7;++row)for(int col=0;col<4;++col)
                if(glyph[row]&(1u<<(3-col)))
                    f.put(xx+col+shade,y+row+shade,shade?Shade::Light:Shade::Ink);
            xx+=5;
        }
    }
}
void lcdTextRow(Framebuffer& f,int x,int y,int width,std::string_view text) noexcept {
    const auto fit=static_cast<std::size_t>((width-4)/5);
    if(text.size()<=fit) {tallText(f,x+2,y+4,text);return;}
    if(text.size()>2*fit) {f.text(x+2,y+5,text.substr(0,(width-4)/4));return;}
    auto split=text.rfind(' ',fit);
    if(split==std::string_view::npos || split==0 || text.size()-split-1>fit) split=fit;
    tallText(f,x+2,y,text.substr(0,split));
    if(text[split]==' ')++split;
    tallText(f,x+2,y+8,text.substr(split,fit));
}
void panelBorders(Framebuffer& f,int y,bool top,bool bottom) noexcept {
    f.fill(0,y,1,16,Shade::Ink);f.fill(95,y,1,16,Shade::Ink);
    if(top)f.fill(0,y,96,1,Shade::Ink);
    if(bottom)f.fill(0,y+15,96,1,Shade::Ink);
}
void menuLabel(Framebuffer& f,int x,int y,std::string_view text) noexcept {
    outline(f,x+2,y+1,76,15);
    tallText(f,x+(80-static_cast<int>(text.size()*5))/2,y+5,text);
}
void smallBoxLabel(Framebuffer& f,int x,int y,int width,std::string_view text) noexcept {
    outline(f,x+1,y+1,width-2,14);
    tallText(f,x+(width-static_cast<int>(text.size()*5))/2,y+4,text);
}
constexpr std::array<std::array<unsigned char,9>,10> digitRows{{
    {{14,17,17,17,17,17,17,17,14}},
    {{4,12,4,4,4,4,4,4,14}},
    {{14,17,1,1,2,4,8,16,31}},
    {{14,17,1,1,6,1,1,17,14}},
    {{2,6,10,18,18,31,2,2,2}},
    {{31,16,16,16,30,1,1,17,14}},
    {{14,17,16,16,30,17,17,17,14}},
    {{31,1,2,2,4,4,8,8,8}},
    {{14,17,17,17,14,17,17,17,14}},
    {{14,17,17,17,15,1,1,17,14}}
}};
void lcdDigit(Framebuffer& f,int x,int y,int digit) noexcept {
    for(int shade=1;shade>=0;--shade)
        for(int row=0;row<9;++row)for(int col=0;col<5;++col)
            if(digitRows[digit][row]&(1u<<(4-col)))
                f.put(x+2+col+shade,y+2+row+shade,shade?Shade::Light:Shade::Ink);
}
void fallback(Framebuffer& f,UiIcon id,int x,int y) noexcept {
    using S=Shade;
    switch(id) {
    case UiIcon::BagFilled:
        outline(f,x+1,y+2,6,6);f.fill(x+3,y,2,2,S::Ink);f.fill(x+3,y+4,2,2,S::Mid);break;
    case UiIcon::CreatureFilled:
        outline(f,x,y+1,8,7);f.fill(x+1,y+4,6,1,S::Ink);f.fill(x+3,y+3,2,3,S::Ink);break;
    case UiIcon::BagCursor:
        f.fill(x+1,y+1,6,1,S::Ink);f.fill(x+2,y+2,4,1,S::Ink);f.fill(x+3,y+3,2,2,S::Ink);break;
    case UiIcon::BatteryLow:
        f.fill(x,y,8,8,S::Background);outline(f,x+1,y+1,6,6);f.fill(x+7,y+3,1,2,S::Ink);f.fill(x+2,y+4,1,2,S::Ink);break;
    case UiIcon::HomeClock:break; // legacy explicit theme override only
    case UiIcon::HomeSteps:
        outline(f,x,y,7,7);f.fill(x,y+3,7,1,S::Ink);f.fill(x+3,y+2,1,3,S::Ink);break;
    case UiIcon::HomeWatts:
        outline(f,x,y+2,6,7);f.fill(x+2,y,2,2,S::Ink);break;
    case UiIcon::MenuRadar:
        outline(f,x+2,y+3,12,10);f.fill(x+7,y+2,2,12,S::Ink);f.fill(x+1,y+7,14,2,S::Ink);break;
    case UiIcon::MenuDowsing:
        f.fill(x+2,y+10,12,3,S::Ink);f.fill(x+5,y+7,8,3,S::Mid);f.fill(x+8,y+2,2,5,S::Ink);break;
    case UiIcon::MenuConnect:
        outline(f,x+1,y+5,6,8);outline(f,x+9,y+5,6,8);f.fill(x+7,y+7,2,2,S::Mid);break;
    case UiIcon::MenuTrainer:
        outline(f,x+1,y+3,14,11);f.fill(x+3,y+5,3,5,S::Ink);f.fill(x+8,y+5,5,1,S::Mid);f.fill(x+8,y+8,5,1,S::Mid);break;
    case UiIcon::MenuInventory:
        outline(f,x+3,y+5,10,10);outline(f,x+6,y+2,4,5);f.fill(x+4,y+9,8,2,S::Mid);break;
    case UiIcon::MenuSettings:
        outline(f,x+4,y+4,8,8);f.fill(x+7,y+1,2,14,S::Ink);f.fill(x+1,y+7,14,2,S::Ink);f.fill(x+6,y+6,4,4,S::Background);break;
    case UiIcon::MenuTop:
        f.fill(x,y,3,2,S::Ink);f.fill(x+1,y+2,1,2,S::Ink);break;
    case UiIcon::MenuBottom:f.fill(x,y,14,1,S::Ink);break;
    case UiIcon::SocialExclaim:case UiIcon::SocialBored:
        f.fill(x,y,24,17,S::Background);outline(f,x,y,24,17);f.text(x+9,y+4,id==UiIcon::SocialBored?"...":"!",id==UiIcon::SocialBored?1:2);
        f.fill(x+20,y+17,2,3,S::Ink);break;
    case UiIcon::FeelingItem:case UiIcon::FeelingWatts50:case UiIcon::FeelingWatts20:
    case UiIcon::FeelingWatts10:case UiIcon::FeelingBored:case UiIcon::FeelingReserved:case UiIcon::FeelingJoin:
        f.fill(x,y,24,14,S::Background);outline(f,x,y,24,14);f.fill(x+20,y+14,2,2,S::Ink);
        if(id==UiIcon::FeelingBored) f.text(x+7,y+4,"...");
        else if(id==UiIcon::FeelingJoin || id==UiIcon::FeelingReserved) f.text(x+10,y+4,"!",2);
        else {
            // Original fallback art, not a copied native feeling raster.
            f.fill(x+11,y+3,1,6,S::Ink);f.fill(x+12,y+4,3,1,S::Ink);
            f.put(x+14,y+5,S::Ink);f.fill(x+8,y+8,3,2,S::Ink);
        }
        break;
    case UiIcon::ItemEmpty:outline(f,x,y,12,12);break;
    case UiIcon::Item:
        f.fill(x+4,y,4,3,S::Ink);outline(f,x+2,y+3,8,9);f.fill(x+3,y+6,6,3,S::Mid);f.fill(x+5,y+5,2,5,S::Ink);break;
    case UiIcon::DowsingDark:case UiIcon::DowsingLight: {
        const auto shade=id==UiIcon::DowsingLight?S::Light:S::Ink;
        f.fill(x+1,y+12,14,2,shade);
        for(int i=0;i<5;++i) {int h=6+(i%3)*2;f.fill(x+2+i*3,y+12-h,1,h,shade);
            f.put(x+1+i*3,y+12-h+1,shade);f.put(x+3+i*3,y+12-h+2,shade);}
        break;
    }
    case UiIcon::DowsingCursor:
        for(int row=0;row<3;++row) f.fill(x+2-row,y+row,2*row+1,1,S::Ink);
        f.fill(x+2,y+3,1,3,S::Ink);break;
    case UiIcon::RadarGrass:
        for(int j=0;j<9;++j) {int h=7+(j%3)*3;f.fill(x+1+j*3,y+23-h,2,h,S::Ink);f.put(x+j*3,y+23-h,S::Mid);}
        f.fill(x,y+23,30,1,S::Ink);break;
    case UiIcon::RadarOne:case UiIcon::RadarTwo:case UiIcon::RadarThree:
        f.fill(x,y,15,9,S::Background);f.text(x+1,y+1,id==UiIcon::RadarOne?"!":id==UiIcon::RadarTwo?"!!":"!!!");break;
    case UiIcon::BattleHpFull:case UiIcon::BattleHpEmpty:
        f.fill(x,y,7,4,id==UiIcon::BattleHpFull?S::Ink:S::Light);break;
    case UiIcon::BattleBall:
        f.fill(x,y,12,11,S::Ink);f.fill(x+2,y+2,8,7,S::Light);f.fill(x,y+5,12,2,S::Ink);break;
    case UiIcon::EncounterFallback:
        f.fill(x+7,y+4,18,15,S::Ink);f.fill(x+4,y+8,24,11,S::Mid);f.fill(x+8,y+5,17,12,S::Light);
        f.fill(x+8,y+1,4,6,S::Ink);f.fill(x+20,y+1,4,6,S::Ink);f.fill(x+20,y+9,2,2,S::Ink);
        f.fill(x+8,y+19,5,3,S::Ink);f.fill(x+21,y+19,5,3,S::Ink);break;
    case UiIcon::BattleReplace:f.fill(x,y,16,2,S::Ink);break;
    case UiIcon::NavLeft:f.text(x,y,"<");break;
    case UiIcon::NavRight:f.text(x,y,">");break;
    case UiIcon::PeerNote:f.text(x,y,"*");break;
    case UiIcon::PeerNoteFull:
        f.fill(x+3,y+1,1,5,S::Ink);f.fill(x+4,y+2,2,1,S::Ink);
        f.put(x+5,y+3,S::Ink);f.fill(x+1,y+5,2,2,S::Ink);break;
    case UiIcon::VolumeOff:case UiIcon::VolumeLow:case UiIcon::VolumeHigh: {
        outline(f,x+2,y+2,20,12);
        f.fill(x+5,y+6,3,4,S::Ink);
        f.fill(x+8,y+5,2,6,S::Ink);f.fill(x+10,y+4,1,8,S::Ink);
        if(id!=UiIcon::VolumeOff) {f.fill(x+13,y+6,1,4,S::Ink);f.put(x+12,y+5,S::Ink);f.put(x+12,y+10,S::Ink);}
        if(id==UiIcon::VolumeHigh) {f.fill(x+17,y+5,1,6,S::Ink);f.put(x+16,y+4,S::Ink);f.put(x+16,y+11,S::Ink);}
        break;
    }
    case UiIcon::MenuLabelRadar:case UiIcon::MenuLabelDowsing:case UiIcon::MenuLabelConnect:
    case UiIcon::MenuLabelTrainer:case UiIcon::MenuLabelInventory:case UiIcon::MenuLabelSettings: {
        constexpr std::array<std::string_view,6> labels{"POKE RADAR","DOWSING","CONNECT",
            "TRAINER CARD","POKEMON & ITEMS","SETTINGS"};
        menuLabel(f,x,y,labels[static_cast<int>(id)-static_cast<int>(UiIcon::MenuLabelRadar)]);break;
    }
    case UiIcon::MenuNavLeft:case UiIcon::MenuNavRight: {
        // Solid arrow in a full native-size slot, not a tiny text chevron.
        for(int row=0;row<8;++row) {
            const int w=1+std::min(row,7-row);
            const int left=id==UiIcon::MenuNavLeft?7-w:1;
            f.fill(x+left,y+4+row,w,1,S::Ink);
        }
        break;
    }
    case UiIcon::MenuCursorFilled:case UiIcon::MenuCursorInset:
        for(int row=0;row<4;++row) {
            const auto shade=id==UiIcon::MenuCursorInset?S::Mid:S::Ink;
            f.fill(x+row,y+2+row,8-2*row,1,shade);
        }
        break;
    case UiIcon::LcdWatts:
        // Compact lower-case watt symbol; reserve the whole 16x16 cell.
        f.fill(x+4,y+7,1,4,S::Ink);f.fill(x+6,y+8,1,3,S::Ink);
        f.fill(x+8,y+7,1,4,S::Ink);f.fill(x+5,y+11,3,1,S::Ink);break;
    case UiIcon::LcdSlash:
        for(int row=0;row<10;++row)f.put(x+6-row/2,y+1+row,S::Ink);
        break;
    case UiIcon::LcdDigit0:case UiIcon::LcdDigit1:case UiIcon::LcdDigit2:case UiIcon::LcdDigit3:
    case UiIcon::LcdDigit4:case UiIcon::LcdDigit5:case UiIcon::LcdDigit6:case UiIcon::LcdDigit7:
    case UiIcon::LcdDigit8:case UiIcon::LcdDigit9:
        lcdDigit(f,x,y,static_cast<int>(id)-static_cast<int>(UiIcon::LcdDigit0));break;
    case UiIcon::MenuNavReturn:
        // Bent back-arrow, distinct from the nav chevron.
        f.fill(x+5,y+4,2,5,S::Ink);f.fill(x+2,y+8,5,2,S::Ink);
        f.fill(x+2,y+7,1,4,S::Ink);f.put(x+1,y+8,S::Ink);f.put(x+1,y+9,S::Ink);
        f.put(x+3,y+6,S::Ink);f.put(x+3,y+11,S::Ink);break;
    case UiIcon::CursorRightFilled:case UiIcon::CursorRightInset:case UiIcon::CursorRightOutline:
        for(int row=0;row<8;++row) {
            const int width=1+std::min(row,7-row);
            if(id==UiIcon::CursorRightOutline) {
                f.put(x+2,y+row,S::Ink);f.put(x+1+width+1,y+row,S::Ink);
            } else f.fill(x+2,y+row,width,1,id==UiIcon::CursorRightInset?S::Mid:S::Ink);
        }
        break;
    case UiIcon::TrainerIcon:
        outline(f,x+2,y+1,12,14);f.fill(x+5,y+3,6,6,S::Mid);
        f.fill(x+4,y+10,8,3,S::Ink);f.put(x+6,y+5,S::Ink);f.put(x+9,y+5,S::Ink);break;
    case UiIcon::CourseIcon:
        f.fill(x+2,y+12,12,2,S::Ink);f.fill(x+5,y+6,1,6,S::Ink);
        f.fill(x+3,y+4,5,5,S::Mid);f.fill(x+9,y+8,5,4,S::Mid);f.put(x+11,y+7,S::Ink);break;
    case UiIcon::LcdSteps:smallBoxLabel(f,x,y,40,"STEPS");break;
    case UiIcon::LcdTime:smallBoxLabel(f,x,y,32,"TIME");break;
    case UiIcon::LcdDays:smallBoxLabel(f,x,y,40,"DAYS");break;
    case UiIcon::LcdTotalDays:smallBoxLabel(f,x,y,64,"TOTAL DAYS");break;
    case UiIcon::SettingsSound:smallBoxLabel(f,x,y,40,"SOUND");break;
    case UiIcon::SettingsShade:smallBoxLabel(f,x,y,40,"SHADE");break;
    case UiIcon::SettingsContrastSample:
        // The same test pattern repeated in each cell; LCD contrast itself
        // changes the visible shades, rather than representing a color ramp.
        f.fill(x,y+2,8,1,S::Ink);f.fill(x,y+14,8,1,S::Ink);
        f.fill(x,y+3,2,11,S::Ink);f.fill(x+3,y+3,2,11,S::Mid);
        f.fill(x+6,y+3,2,11,S::Light);break;
    case UiIcon::LcdColon:
        f.fill(x+3,y+5,2,2,S::Ink);f.fill(x+3,y+10,2,2,S::Ink);break;
    case UiIcon::LcdHyphen:
        f.fill(x+2,y+7,5,2,S::Ink);break;
    case UiIcon::CursorUpFilled:case UiIcon::CursorUpInset:
        for(int row=0;row<4;++row)
            f.fill(x+3-row,y+2+row,2+2*row,1,id==UiIcon::CursorUpInset?S::Mid:S::Ink);
        break;
    case UiIcon::DowsingAttempts:tallText(f,x+2,y+4,"LEFT:");break;
    case UiIcon::DowsingSuffix:break; // English has no additional suffix
    case UiIcon::BattleHitEffect: case UiIcon::BattleCriticalEffect: {
        const int radius=id==UiIcon::BattleCriticalEffect?7:4;
        f.fill(x+8-radius,y+14,2*radius+1,2,S::Ink);
        f.fill(x+8,y+14-radius,2,2*radius+1,S::Ink);
        for(int d=-radius/2;d<=radius/2;++d){
            f.put(x+8+d,y+14+d,S::Ink);
            f.put(x+8+d,y+14-d,S::Ink);
        }
        break;
    }
    case UiIcon::BattleCloud:
        for(int j=3;j<20;++j)for(int i=2;i<30;++i){
            const int a=i-15,b=j-11;
            if(a*a*2+b*b*4<300) f.put(x+i,y+j,(a*a*2+b*b*4<220)?S::Background:S::Mid);
        }
        break;
    case UiIcon::BattleStar:
        f.fill(x+1,y+3,7,1,S::Ink);f.fill(x+4,y,1,7,S::Ink);break;
    case UiIcon::BattleHpNative:f.fill(x,y+3,7,3,S::Ink);break;
    case UiIcon::BattleActions:
        outline(f,x,y,96,32);
        for(int row=0;row<8;++row) {
            const auto w=1+std::min(row,7-row);
            f.fill(x+7-w,y+5+row,w,1,S::Ink);
            f.fill(x+89,y+5+row,w,1,S::Ink);
        }
        tallText(f,x+10,y+5,"ATTACK");tallText(f,x+59,y+5,"EVADE");
        f.fill(x+26,y+21,5,5,S::Ink);f.fill(x+25,y+22,7,3,S::Ink);
        tallText(f,x+34,y+21,"CATCH");break;
    case UiIcon::ItemDetail:
        outline(f,x+5,y+4,22,19);f.fill(x+8,y+2,16,2,S::Mid);
        f.fill(x+6,y+10,20,1,S::Ink);f.fill(x+10,y+12,12,8,S::Light);
        outline(f,x+13,y+11,6,4);break;
    case UiIcon::GiftDetail:
        outline(f,x+5,y+8,22,15);f.fill(x+14,y+8,4,15,S::Mid);
        outline(f,x+3,y+5,26,5);outline(f,x+8,y+1,8,4);outline(f,x+16,y+1,8,4);break;
    case UiIcon::RadarOneFull:case UiIcon::RadarTwoFull:case UiIcon::RadarThreeFull:
        f.fill(x+1,y,14,11,S::Background);outline(f,x+1,y,14,11);
        f.put(x+5,y+11,S::Ink);f.put(x+4,y+12,S::Ink);
        {const auto t=id==UiIcon::RadarOneFull?"!":id==UiIcon::RadarTwoFull?"!!":"!!!";
         f.text(x+(16-Framebuffer::textWidth(t))/2,y+3,t);}
        break;
    case UiIcon::RadarReveal:
        f.fill(x+1,y,14,12,S::Background);
        f.fill(x+3,y+1,2,5,S::Ink);f.put(x+4,y+7,S::Ink);
        f.fill(x+8,y+2,2,4,S::Ink);f.put(x+11,y+5,S::Ink);f.put(x+10,y+6,S::Ink);break;
    case UiIcon::MessageDowsingSearch:case UiIcon::MessageDowsingFound:case UiIcon::MessageDowsingEmpty:
    case UiIcon::MessageDowsingNear:case UiIcon::MessageDowsingFar:
    case UiIcon::MessageRadarSearch:case UiIcon::MessageRadarResponse:case UiIcon::MessageRadarEscape:
    case UiIcon::MessageBattleEncounter:case UiIcon::MessageBattleCaught:case UiIcon::MessageBattleEscape:
    case UiIcon::MessageBattleDefeat:case UiIcon::MessageBattleAttack:case UiIcon::MessageBattleDodge:
    case UiIcon::MessageBattleCritical:case UiIcon::MessageBattleHit:case UiIcon::MessageBattleThrow:
    case UiIcon::MessageBattleAlmost:case UiIcon::MessageBattleStare: {
        constexpr std::array<std::string_view,19> messages{
            "Discover an item!","found!","Nothing found.","It's near!","It's far!",
            "Find a Pokemon!","Found something!","It got away!",
            "appeared!","was caught!","It got away!","Your Pokemon lost!",
            "Attacked!","Dodged!","Critical hit!","It hit!","Threw a Ball!","So close!","Staredown!"};
        lcdTextRow(f,x,y,96,messages[static_cast<int>(id)-static_cast<int>(UiIcon::MessageDowsingSearch)]);
        break;
    }
    case UiIcon::Count:break;
    }
}
}
SpriteView UiTheme::view(UiIcon icon) const noexcept {
    const auto i=static_cast<std::size_t>(icon);
    if(i>=kUiIconCount || pixels_[i].empty())return {};
    return {kUiIconSpecs[i].width,kUiIconSpecs[i].height,pixels_[i].data(),pixels_[i].size()};
}
void drawUiIcon(Framebuffer& out,UiIcon icon,int x,int y) noexcept {
    if(const auto* theme=out.uiTheme()) {
        const auto sprite=theme->view(icon);
        if(sprite.valid()){out.blit(sprite,x,y);return;}
    }
    fallback(out,icon,x,y);
}
void drawLcdName(Framebuffer& out,int x,int y,std::string_view name) noexcept {
    lcdTextRow(out,x,y,80,name);
}
void drawLcdPanel(Framebuffer& out,int y,std::string_view text,bool top,bool bottom) noexcept {
    out.fill(0,y,96,16,Shade::Background);lcdTextRow(out,0,y,96,text);panelBorders(out,y,top,bottom);
}
void drawLcdMessagePanel(Framebuffer& out,int y,UiIcon icon,bool top,bool bottom) noexcept {
    out.fill(0,y,96,16,Shade::Background);drawUiIcon(out,icon,0,y);panelBorders(out,y,top,bottom);
}
void drawLcdItemPanel(Framebuffer& out,int y,std::string_view name,bool top,bool bottom) noexcept {
    // HGSS catalogs historically store item names in uppercase. Use normal
    // item-label capitalization without altering the content or save ID;
    // preserve mixed-case names, initials and codes.
    if(name.size()>22 || std::any_of(name.begin(),name.end(),[](char c){return c>='a' && c<='z';})) {
        drawLcdPanel(out,y,name,top,bottom);return;
    }
    std::array<char,22> display{};
    for(std::size_t i=0;i<name.size();) {
        if(name[i]==' ') {display[i]=name[i];++i;continue;}
        auto end=name.find(' ',i);if(end==std::string_view::npos)end=name.size();
        const auto word=name.substr(i,end-i);
        const bool title=word.size()>2 && std::all_of(word.begin(),word.end(),[](char c){return c>='A' && c<='Z';});
        for(std::size_t j=i;j<end;++j)
            display[j]=title && j!=i?static_cast<char>(name[j]-'A'+'a'):name[j];
        i=end;
    }
    drawLcdPanel(out,y,{display.data(),name.size()},top,bottom);
}
std::string defaultUiThemeJson() {
    std::string result="{\"schema\":1,\"icons\":{";
    for(std::size_t i=0;i<kUiIconCount;++i){
        if(i)result+=',';
        const auto& spec=kUiIconSpecs[i];
        result+='"';result+=spec.name;result+="\":\"";
        // Compare two rendering backgrounds to distinguish untouched pixels
        // from deliberately painted white. Preserves procedural fallback art.
        Framebuffer a,b;a.clear(Shade::Background);b.clear(Shade::Light);
        fallback(a,static_cast<UiIcon>(i),0,0);fallback(b,static_cast<UiIcon>(i),0,0);
        for(int y=0;y<spec.height;++y)for(int x=0;x<spec.width;++x){
            const auto p=a.at(x,y),q=b.at(x,y);
            result+=p==q?static_cast<char>('0'+static_cast<unsigned>(p)):'.';
        }
        result+='"';
    }
    return result+"}}";
}
}
