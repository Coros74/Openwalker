#pragma once
#include "pwx/trainer_lcd.hpp"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace pwx {

// A receive offer can contain many lines (trainer, route, replacement rewards,
// or an IPv4 endpoint). Keep all of them readable on the 96x64 screen, and
// don't expose the approval choices until the last page.
class ReceiveLcdMenu {
public:
    void update(int state,std::string message,std::string code,
                std::vector<std::string> rows,bool mayLeave){
        if(state==state_&&message==message_&&code==code_&&rows==rows_&&mayLeave==mayLeave_)return;
        state_=state;message_=std::move(message);code_=std::move(code);
        rows_=std::move(rows);mayLeave_=mayLeave;
        pages_=paginate(message_);page_=0;rebuild();
    }

    void move(int direction){
        if(!choices_.empty())
            selected_=(selected_+(direction<0?choices_.size()-1:1))%choices_.size();
    }

    // Return the original transport row, never a page navigation pseudo-row.
    int select(){
        if(choices_.empty())return -1;
        const auto row=choices_[selected_].row;
        if(row==nextPage){++page_;rebuild();return -1;}
        if(row==prevPage){--page_;rebuild();return -1;}
        return row;
    }

    std::string_view text()const{return pages_[page_];}
    std::string_view selectedLabel()const{return choices_.empty()?std::string_view{}:choices_[selected_].label;}
    std::string position()const{
        if(pages_.size()<=1)return {};
        return std::to_string(page_+1)+"/"+std::to_string(pages_.size());
    }
    bool multipleChoices()const{return choices_.size()>1;}
    std::string_view code()const{return code_;}

    void draw(Framebuffer& screen)const{
        drawTrainerLcd(screen,text(),selectedLabel(),multipleChoices(),code(),position(),"RECEIVE POKEMON");
    }

private:
    static constexpr int nextPage=-2,prevPage=-3;
    struct Choice { std::string label; int row; };
    static std::vector<std::string> paginate(std::string_view message){
        std::vector<std::string> pages;std::string page;unsigned lines=0;
        while(!message.empty()){
            while(!message.empty()&&(message.front()==' '||message.front()=='\n'||message.front()=='\r'))message.remove_prefix(1);
            if(message.empty())break;
            auto length=std::min<std::size_t>(22,message.size());
            const auto newline=message.find('\n');
            if(newline<length)length=newline;
            else if(length<message.size()&&message[length]!=' '&&message[length]!='\n'){
                const auto space=message.substr(0,length).find_last_of(' ');
                if(space!=std::string_view::npos&&space>0)length=space;
            }
            // There is always at least one non-whitespace character left.
            if(lines++)page+='\n';
            page.append(message.substr(0,length));message.remove_prefix(length);
            if(lines==2){pages.emplace_back(std::move(page));page.clear();lines=0;}
        }
        if(lines||pages.empty())pages.emplace_back(std::move(page));
        return pages;
    }
    void rebuild(){
        choices_.clear();
        if(page_+1<pages_.size())choices_.push_back({"Next page",nextPage});
        else for(std::size_t row=0;row<rows_.size()-(mayLeave_&&!rows_.empty()?1:0);++row)
            choices_.push_back({rows_[row],static_cast<int>(row)});
        if(page_)choices_.push_back({"Prev page",prevPage});
        if(mayLeave_&&!rows_.empty())choices_.push_back({rows_.back(),static_cast<int>(rows_.size()-1)});
        // Leave Back (or the only harmless navigation option) selected after
        // the last page. An extra press cannot authorize a receive.
        selected_=choices_.empty()||page_+1<pages_.size()?0:choices_.size()-1;
    }
    int state_=-999;
    bool mayLeave_=false;
    std::string message_,code_;
    std::vector<std::string> rows_,pages_{""};
    std::vector<Choice> choices_;
    std::size_t page_=0,selected_=0;
};

}
