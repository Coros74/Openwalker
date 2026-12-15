#include "save_manager.hpp"
#include "pwx/host/save_file.hpp"

#include <3ds.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <sys/stat.h>
#include <vector>

namespace pwx::platform {
namespace {
constexpr char sdRoot[]="sdmc:/";
constexpr std::size_t maxPath=900,maxEntries=256,maxScanned=4096,visibleRows=8;
constexpr unsigned pcBoxes=18;
enum class Page { Browser, Summary, Box, Course, Review };
struct Entry { std::string name, order; bool folder; };

std::string display(std::string_view text,std::size_t width=38,bool tail=false) {
    std::string result;
    const bool clipped=text.size()>width;
    if(clipped && tail) { result="...";text.remove_prefix(text.size()-width+3); }
    else if(clipped) text=text.substr(0,width-3);
    for(const auto c:text) {
        const auto b=static_cast<unsigned char>(c);
        result+=b>=32 && b<127?c:'?';
    }
    if(clipped && !tail)result+="...";
    return result;
}
std::string lowercase(std::string value) {
    for(auto& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    return value;
}
std::optional<std::string> pathFor(const std::string& folder,const std::string& name) {
    if(name.empty()||name=="."||name==".."||name.find_first_of("/\\:")!=std::string::npos)
        return std::nullopt;
    const auto joined=folder+(folder.back()=='/'?"":"/")+name;
    if(joined.size()>maxPath)return std::nullopt;
    return joined;
}
bool savExtension(std::string_view name) {
    return name.size()>4 && name.substr(name.size()-4)==".sav";
}
std::size_t topRow(std::size_t selected) {return selected>=visibleRows?selected-visibleRows+1:0;}
void moveChoice(std::size_t& selected,std::size_t count,u32 keys) {
    if(!count){selected=0;return;}
    if((keys&KEY_DUP)&&selected>0)--selected;
    if((keys&KEY_DDOWN)&&selected+1<count)++selected;
}
void appendWrapped(std::string& frame,std::string_view text,std::size_t lines) {
    while(lines--&&!text.empty()) {
        if(text.size()<=38){frame+=display(text);frame+='\n';break;}
        auto end=text.rfind(' ',38);
        if(end==std::string_view::npos||!end)end=38;
        frame+=display(text.substr(0,end));frame+='\n';
        text.remove_prefix(end);
        while(!text.empty()&&text.front()==' ')text.remove_prefix(1);
    }
}
class SaveManager {
public:
    bool run(){
        refresh();
        while(aptMainLoop()){
            hidScanInput();
            const auto keys=hidKeysDown();
            if(keys&KEY_START)return false;
            if(keys&KEY_B){if(!back())return true;}
            else input(keys);
            render();
            gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        }
        return false;
    }
private:
    std::string folder_=sdRoot,filename_,notice_,lastFrame_;
    std::vector<Entry> entries_;
    std::vector<std::size_t> slots_,courses_;
    std::optional<host::SavePreview> preview_;
    Page page_=Page::Browser;
    std::size_t entry_=0,slot_=0,course_=0,pokemon_=0;
    unsigned box_=1;
    bool truncated_=false;

    void refresh(const std::string& regain={}) {
        entries_.clear();entry_=0;truncated_=false;notice_.clear();
        DIR* dir=opendir(folder_.c_str());
        if(!dir){notice_="Could not open this folder.";return;}
        std::size_t scanned=0;
        int failure=0;
        while(scanned<maxScanned){
            errno=0;
            const auto* next=readdir(dir);
            if(!next){failure=errno;break;}
            ++scanned;
            std::string name=next->d_name;
            const auto path=pathFor(folder_,name);
            if(!path)continue;
            struct stat info{};
            if(stat(path->c_str(),&info)!=0)continue;
            const bool isFolder=S_ISDIR(info.st_mode);
            auto order=lowercase(name);
            if(!isFolder && !(S_ISREG(info.st_mode)&&savExtension(order)))continue;
            entries_.push_back({std::move(name),std::move(order),isFolder});
            if(entries_.size()==maxEntries){truncated_=true;break;}
        }
        if(scanned==maxScanned)truncated_=true;
        closedir(dir);
        if(failure)notice_="Folder listing ended early.";
        std::sort(entries_.begin(),entries_.end(),[](const Entry& a,const Entry& b){
            if(a.folder!=b.folder)return a.folder;
            return a.order==b.order?a.name<b.name:a.order<b.order;
        });
        const auto old=std::find_if(entries_.begin(),entries_.end(),[&](const Entry& item){
            return item.name==regain;
        });
        if(old!=entries_.end())entry_=static_cast<std::size_t>(old-entries_.begin());
    }
    void openSave(const std::string& name,const std::string& path) {
        std::string error;
        const auto bytes=host::readHgssSaveFile(path,error);
        if(!bytes){notice_=error.empty()?"Could not read the save.":error;return;}
        preview_=host::previewHgss(bytes->data(),bytes->size(),error);
        if(!preview_){notice_=error.empty()?"Not a supported HGSS save.":error;return;}
        filename_=name;notice_.clear();
        courses_.clear();
        for(std::size_t n=0;n<preview_->routes.size();++n){
            const auto id=preview_->routes[n].id;
            if(std::find(preview_->unlockedRoutes.begin(),preview_->unlockedRoutes.end(),id)
               !=preview_->unlockedRoutes.end())courses_.push_back(n);
        }
        box_=preview_->pokemon.empty()?1:preview_->pokemon.front().position.box;
        refreshBox();page_=Page::Summary;
    }
    void refreshBox(){
        slots_.clear();slot_=0;
        for(std::size_t n=0;n<preview_->pokemon.size();++n)
            if(preview_->pokemon[n].position.box==box_)slots_.push_back(n);
    }
    bool back() {
        notice_.clear();
        switch(page_) {
            case Page::Review:page_=Page::Course;break;
            case Page::Course:page_=Page::Box;break;
            case Page::Box:page_=Page::Summary;break;
            case Page::Summary:preview_.reset();page_=Page::Browser;refresh(filename_);break;
            case Page::Browser:{
                if(folder_==sdRoot)return false;
                const auto split=folder_.rfind('/');
                const auto regain=folder_.substr(split+1);
                folder_.resize(split==sizeof(sdRoot)-2?split+1:split);
                refresh(regain);break;
            }
        }
        return true;
    }
    void input(u32 keys) {
        switch(page_) {
            case Page::Browser: {
                if(keys&KEY_X){folder_=sdRoot;refresh();return;}
                if(keys&KEY_Y){const auto keep=entry_<entries_.size()?entries_[entry_].name:std::string{};refresh(keep);return;}
                moveChoice(entry_,entries_.size(),keys);
                if(!(keys&KEY_A)||entry_>=entries_.size())return;
                const auto& selected=entries_[entry_];
                const auto path=pathFor(folder_,selected.name);
                if(!path)return;
                if(selected.folder){folder_=*path;refresh();}
                else openSave(selected.name,*path);
                break;
            }
            case Page::Summary:if(keys&KEY_A)page_=Page::Box;break;
            case Page::Box:{
                if(keys&(KEY_L|KEY_DLEFT)){box_=box_>1?box_-1:pcBoxes;refreshBox();}
                else if(keys&(KEY_R|KEY_DRIGHT)){box_=box_<pcBoxes?box_+1:1;refreshBox();}
                moveChoice(slot_,slots_.size(),keys);
                if(!(keys&KEY_A)||slot_>=slots_.size())return;
                if(preview_->pokemon[slots_[slot_]].egg){notice_="Eggs cannot be selected.";return;}
                if(courses_.empty()){notice_="No unlocked courses in this save.";return;}
                notice_.clear();pokemon_=slots_[slot_];course_=0;page_=Page::Course;
                break;
            }
            case Page::Course:
                moveChoice(course_,courses_.size(),keys);
                if((keys&KEY_A)&&course_<courses_.size())page_=Page::Review;
                break;
            case Page::Review:break;
        }
    }
    void render(){
        std::string frame="Manage Game Saves / Read-only\n\n";
        if(page_==Page::Browser){
            frame+=display(folder_,38,true)+"\n\n";
            for(auto n=topRow(entry_);n<std::min(entries_.size(),topRow(entry_)+visibleRows);++n){
                const auto& item=entries_[n];
                frame+=(n==entry_?"> ":"  ");
                frame+=item.folder?"[Dir] ":"[Sav] ";
                frame+=display(item.name,30)+'\n';
            }
            if(entries_.empty()&&notice_.empty())frame+="No folders or .sav files here.\n";
            if(truncated_)frame+="Listing limited in this folder.\n";
            frame+="\nUp/Down: Select   A: Open\nB: Parent/Back   X: SD root   Y: Reload\n";
        }else if(page_==Page::Summary){
            frame+=display(filename_)+"\n";
            frame+=display(preview_->game+" / "+preview_->trainerName)+"\n";
            frame+="Trainer ID: "+std::to_string(preview_->tid)+"\n";
            frame+="Boxed entries: "+std::to_string(preview_->pokemon.size())+"\n";
            frame+="Unlocked courses: "+std::to_string(courses_.size())+"\n";
            if(preview_->nativeCompanionPresent||preview_->nativeState>1)
                frame+="Native walker slot in use/unknown.\n";
            if(!preview_->invalidSlots.empty())
                frame+="Invalid PC slots omitted: "+std::to_string(preview_->invalidSlots.size())+"\n";
            frame+="\nA: Browse PC boxes   B: Files\n";
        }else if(page_==Page::Box){
            frame+="PC Box "+std::to_string(box_)+"/"+std::to_string(pcBoxes)+"\n\n";
            for(auto n=topRow(slot_);n<std::min(slots_.size(),topRow(slot_)+visibleRows);++n){
                const auto& p=preview_->pokemon[slots_[n]];
                auto suffix=p.egg?" [Egg]":" Lv "+std::to_string(p.level);
                frame+=(n==slot_?"> ":"  ")+std::to_string(p.position.slot)+": "+display(p.name,20)+suffix+'\n';
            }
            if(slots_.empty())frame+="No valid boxed Pokemon here.\n";
            frame+="\nL/R: Box   Up/Down: Slot   A: Preview\nB: Save details\n";
        }else if(page_==Page::Course){
            frame+="Unlocked courses\n\n";
            for(auto n=topRow(course_);n<std::min(courses_.size(),topRow(course_)+visibleRows);++n)
                frame+=(n==course_?"> ":"  ")+display(preview_->routes[courses_[n]].name,36)+'\n';
            frame+="\nUp/Down: Course   A: Preview   B: PC\n";
        }else{
            const auto& p=preview_->pokemon[pokemon_];
            const auto& route=preview_->routes[courses_[course_]];
            frame+=display(p.name)+" Lv "+std::to_string(p.level)+"\n";
            frame+="Box "+std::to_string(p.position.box)+", slot "+std::to_string(p.position.slot)+"\n\n";
            frame+=display(route.name)+'\n';appendWrapped(frame,route.description,6);
            if(preview_->nativeCompanionPresent||preview_->nativeState>1)
                frame+="\nNative walker slot in use/unknown.\n";
            frame+="\nPreview only. No transfer or backup.\nB: Courses\n";
        }
        if(!notice_.empty()){frame+='\n';appendWrapped(frame,notice_,3);}
        frame+="\nSTART: Exit app\n";
        if(frame!=lastFrame_){consoleClear();std::printf("%s",frame.c_str());lastFrame_=std::move(frame);}
    }
};
}
bool runSaveManager(){return SaveManager{}.run();}
}
