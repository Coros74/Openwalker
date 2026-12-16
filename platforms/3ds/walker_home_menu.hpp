#pragma once

#include "picker_font.hpp"
#include <optional>
#include <string_view>

namespace pwx::platform {

enum class HomeAction { SaveManager, WirelessSaves, ImportPack, Case, WifiTest, Exit };

struct HomeEntry {
    HomeAction action;
    std::string_view title, hint;
};
struct HomeMenu {
    // Keep capabilities explicit so a session-only build never offers a
    // save-manager operation that it cannot perform.
    std::array<HomeEntry,6> entries{};
    unsigned count=0, first=0, selected=0;
    bool focused=false;
    static constexpr unsigned visible=3;
    explicit HomeMenu(bool saves,bool wifi) {
        auto add=[&](HomeAction action,std::string_view title,std::string_view hint){
            entries[count++]={action,title,hint};
        };
        if(saves)add(HomeAction::SaveManager,"Manage Game Saves","Choose a Pokemon or return it.");
        if(saves&&wifi)add(HomeAction::WirelessSaves,"Wireless Game Saves","Receive or resume a transfer.");
        add(HomeAction::ImportPack,"Import Asset Pack","Customize sprites and sounds.");
        add(HomeAction::Case,"Walker Case","Choose your walker style.");
        if(wifi)add(HomeAction::WifiTest,"Wi-Fi Connection","Test a wireless connection.");
        add(HomeAction::Exit,"Exit OpenWalker","Save and close the app.");
    }
    unsigned maxFirst()const{return count>visible?count-visible:0;}
    void scroll(int direction){
        const auto next=std::clamp(static_cast<int>(first)+direction,0,static_cast<int>(maxFirst()));
        first=static_cast<unsigned>(next);
        selected=std::clamp(selected,first,std::min(first+visible-1,count-1));
    }
    void move(int direction){
        selected=static_cast<unsigned>(std::clamp(static_cast<int>(selected)+direction,0,static_cast<int>(count-1)));
        if(selected<first)first=selected;
        if(selected>=first+visible)first=selected-visible+1;
    }
    void focus(bool value){focused=value;}
    HomeAction action()const{return entries[selected].action;}
    std::optional<HomeAction> touch(int x,int y){
        if(y>=216&&y<240){
            if(x>=10&&x<154)focus(false);
            else if(x>=160&&x<310)focus(true);
            return {};
        }
        if(x>=270&&x<314){
            if(y>=10&&y<52)scroll(-1);
            else if(y>=166&&y<208)scroll(1);
            else if(y>=56&&y<162&&maxFirst()){
                first=static_cast<unsigned>(std::clamp((y-56)*static_cast<int>(maxFirst())/105,0,static_cast<int>(maxFirst())));
                selected=std::clamp(selected,first,std::min(first+visible-1,count-1));
            }
            return {};
        }
        if(x>=10&&x<260&&y>=10&&y<208){
            const auto relative=y-10;
            const auto index=first+static_cast<unsigned>(relative/68);
            if(relative%68<62&&index<count){
                selected=index;
                return action();
            }
        }
        return {};
    }
};

namespace home_ui {
using namespace save_board;
inline constexpr Color purple{99,82,217}, purpleDark{77,63,182}, border{37,54,92},
    whiteCard{247,251,250}, aqua{126,211,208}, green{28,211,157},
    blueArrow{21,106,215}, grayArrow{139,147,155}, darkText{45,54,63};
inline void rounded(const Canvas& c,int x,int y,int w,int h,Color color){
    c.rect(x+2,y,w-4,h,color);c.rect(x,y+2,w,h-4,color);
    c.rect(x+1,y+1,w-2,h-2,color);
}
inline void title(const Canvas& c,int x,int y,std::string_view text,Color color){
    for(char ch:text){
        const auto g=menuGlyph(ch);
        for(int r=0;r<7;++r)for(int s=0;s<5;++s)
            if(g[r]&(1u<<(4-s)))c.rect(x+s*2,y+r*2,2,2,color);
        x+=12;
    }
}
inline void arrow(const Canvas& c,int y,bool up,bool enabled){
    rounded(c,271,y,41,42,border);rounded(c,273,y+2,37,38,enabled?whiteCard:muted);
    const auto shade=enabled?blueArrow:grayArrow;
    for(int r=0;r<12;++r){
        const int line=up?r:11-r;
        c.rect(291-line,y+(up?8:20)+r,2*line+1,1,shade);
    }
    c.rect(285,y+(up?20:8),13,12,shade);
}
// A graphical notice keeps safety and error feedback visible after leaving
// a legacy text-only file picker, without flashing the debug home console.
inline void notice(const Canvas& c,std::string_view message){
    rounded(c,9,35,302,170,border);rounded(c,12,38,296,164,whiteCard);
    title(c,22,47,"OpenWalker",darkText);
    int y=73;
    while(!message.empty()&&y<=157){
        auto length=std::min<std::size_t>(39,message.size());
        auto newline=message.find('\n');
        if(newline<length)length=newline;
        else if(length<message.size()&&message[length]!=' '){
            const auto last=message.substr(0,length).find_last_of(' ');
            if(last!=std::string_view::npos&&last>0)length=last;
        }
        menuText(c,22,y,message.substr(0,length),darkText);
        message.remove_prefix(length);
        while(!message.empty()&&(message.front()==' '||message.front()=='\n'))message.remove_prefix(1);
        y+=17;
    }
    rounded(c,118,172,84,25,border);rounded(c,120,174,80,21,aqua);
    menuText(c,154,177,"OK",darkText);
}
}

inline void drawHomeMenu(const save_board::Canvas& c,const HomeMenu& menu,std::string_view message={}){
    using namespace home_ui;
    c.rect(0,0,320,240,purple);
    for(int y=0;y<240;y+=8)c.rect(0,y,320,1,purpleDark);
    for(unsigned n=0;n<HomeMenu::visible&&menu.first+n<menu.count;++n){
        const auto index=menu.first+n;
        const auto& entry=menu.entries[index];
        const int y=10+static_cast<int>(n)*68;
        rounded(c,10,y,250,62,border);
        rounded(c,13,y+3,244,56,menu.focused&&menu.selected==index?green:aqua);
        rounded(c,17,y+7,236,48,whiteCard);
        title(c,23,y+13,entry.title,darkText);
        menuText(c,23,y+35,entry.hint,darkText);
    }
    arrow(c,10,true,menu.first>0);
    arrow(c,166,false,menu.first<menu.maxFirst());
    rounded(c,283,56,17,106,border);
    rounded(c,285,58,13,102,purpleDark);
    const int handle=102*std::min(menu.count,HomeMenu::visible)/menu.count;
    const int y=58+(menu.maxFirst()?(102-handle)*menu.first/menu.maxFirst():0);
    rounded(c,285,y,13,handle,aqua);
    rounded(c,10,216,144,21,menu.focused?border:green);
    rounded(c,160,216,150,21,menu.focused?green:border);
    menuText(c,61,219,"Walker",whiteCard);
    menuText(c,221,219,"Menu",whiteCard);
    if(!message.empty())notice(c,message);
}
}
