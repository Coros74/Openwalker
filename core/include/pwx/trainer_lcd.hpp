#pragma once
#include "pwx/framebuffer.hpp"
#include <algorithm>
#include <string>
#include <string_view>

namespace pwx {
inline void drawTrainerLcd(Framebuffer& lcd,std::string_view message,std::string_view option,
                           bool browse,std::string_view code={},std::string_view position={},std::string_view heading="TRAINER LINK") {
    lcd.clear();
    auto center=[&](int y,std::string_view line,int scale=1){
        auto limit=static_cast<std::size_t>(92/(4*scale));
        line=line.substr(0,limit);
        lcd.text((kScreenWidth-Framebuffer::textWidth(line,scale))/2,y,line,scale);
    };
    center(4,heading);
    lcd.fill(4,12,88,1,Shade::Mid);
    // Fixed, bounded text budget. Callers supply short on-screen copy.
    for(int row=0;row<3&&!message.empty();++row){
        const auto newline=message.find('\n');
        const auto span=std::min<std::size_t>(22,newline);
        auto length=std::min(span,message.size());
        if(message.size()>length&&newline!=length){
            auto space=message.substr(0,length+1).find_last_of(' ');
            if(space!=std::string_view::npos&&space>0)length=space;
        }
        center(17+8*row,message.substr(0,length));
        message.remove_prefix(length);
        while(!message.empty()&&(message.front()==' '||message.front()=='\n'))message.remove_prefix(1);
    }
    if(!code.empty())center(32,code,2);
    if(!option.empty()){
        lcd.fill(4,46,88,14,Shade::Light);
        if(browse){lcd.text(7,51,"<");lcd.text(86,51,">");}
        const auto label=option.substr(0,18);
        center(51,label);
    }
    if(!position.empty())lcd.text(4,38,position.substr(0,5));
}
}
