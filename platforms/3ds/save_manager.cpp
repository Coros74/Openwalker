#include "save_manager.hpp"
#include "save_preview_board.hpp"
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
std::optional<unsigned> saveNumber(std::string_view name) {
    if(name.size()>4 && name.substr(name.size()-4)==".sav")return 0;
    if(name.size()>5 && name.substr(name.size()-5,4)==".sav" &&
       name.back()>='1' && name.back()<='9')return unsigned(name.back()-'0');
    return std::nullopt;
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
    explicit SaveManager(const BoxPreviewArt& art):art_(art){}
    bool run(const std::function<void(bool)>& music){
        refresh();
        while(aptMainLoop()){
            hidScanInput();
            const auto keys=hidKeysDown();
            if(keys&KEY_START)return false;
            if(keys&KEY_B){if(!back())return true;}
            else input(keys);
            if(music)music(page_==Page::Box||page_==Page::Course||page_==Page::Review);
            render();
            renderBoard();
            gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        }
        return false;
    }
private:
    std::string folder_=sdRoot,filename_,notice_,lastFrame_;
    std::vector<Entry> entries_;
    std::array<const host::BoxedPokemon*,30> slots_{};
    const BoxPreviewArt& art_;
    std::array<BoxPreviewPixels,30> boxArt_{};
    std::array<bool,30> hasArt_{};
    std::vector<std::size_t> courses_;
    std::optional<host::SavePreview> preview_;
    Page page_=Page::Browser;
    std::size_t entry_=0,slot_=0,course_=0;
    const host::BoxedPokemon* pokemon_=nullptr;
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
            if(!isFolder && !(S_ISREG(info.st_mode)&&saveNumber(order)))continue;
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
        slot_=preview_->pokemon.empty()?0:preview_->pokemon.front().position.slot-1;
        refreshBox();page_=Page::Summary;
    }
    void refreshBox(){
        slots_.fill(nullptr);
        for(const auto& p:preview_->pokemon)
            if(p.position.box==box_ && p.position.slot>=1 && p.position.slot<=slots_.size())
                slots_[p.position.slot-1]=&p;
        hasArt_.fill(false);
        if(art_)for(std::size_t i=0;i<slots_.size();++i){
            const auto* p=slots_[i];
            if(!p||p->egg)continue;
            Encounter key{};key.species=static_cast<std::uint16_t>(p->species);
            key.form=static_cast<std::uint8_t>(p->form);
            key.gender=static_cast<std::uint8_t>(p->gender);key.shiny=p->shiny;
            hasArt_[i]=art_(key,boxArt_[i]);
        }
        notice_.clear();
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
                if(keys&KEY_L){box_=box_>1?box_-1:pcBoxes;refreshBox();}
                else if(keys&KEY_R){box_=box_<pcBoxes?box_+1:1;refreshBox();}
                const auto prior=slot_;
                if((keys&KEY_DLEFT)&&slot_%6>0)--slot_;
                if((keys&KEY_DRIGHT)&&slot_%6<5)++slot_;
                if((keys&KEY_DUP)&&slot_>=6)slot_-=6;
                if((keys&KEY_DDOWN)&&slot_<24)slot_+=6;
                if(slot_!=prior)notice_.clear();
                if(!(keys&KEY_A))return;
                if(!slots_[slot_]){notice_="This slot is empty or invalid.";return;}
                if(slots_[slot_]->egg){notice_="Eggs cannot be selected.";return;}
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
    void renderBoard(){
        using namespace save_board;
        u16 rows=0,cols=0;
        const auto pixels=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,&rows,&cols);
        if(!pixels || cols!=400 || rows!=240)return;
        Canvas board{pixels,cols,rows};
        board.rect(0,0,400,240,deep);
        for(int y=48;y<240;y+=12)board.rect(0,y,400,3,stripe);
        board.rect(0,0,400,44,navy);
        board.rect(0,42,400,3,gold);
        board.text(20,14,"OPENWALKER",3,white);
        board.text(280,19,"READ ONLY",2,gold);
        if(page_==Page::Box){
            board.text(23,56,"PC BOX "+std::to_string(box_)+" / 18",2,white);
            for(std::size_t n=0;n<slots_.size();++n){
                const int x=23+int(n%6)*60, y=77+int(n/6)*29;
                board.rect(x,y,54,28,n==slot_?gold:stripe);
                board.rect(x+2,y+2,50,24,slots_[n]?paper:navy);
                if(hasArt_[n]){
                    constexpr std::array<Color,4> palette{{paper,{190,205,173},{112,146,122},ink}};
                    for(int sy=0;sy<kSmallHeight;++sy)for(int sx=0;sx<kSmallWidth;++sx){
                        const auto shade=static_cast<unsigned>(boxArt_[n][sy*kSmallWidth+sx]);
                        if(shade<palette.size())board.rect(x+11+sx,y+2+sy,1,1,palette[shade]);
                    }
                }else if(const auto* p=slots_[n])
                    board.text(x+6,y+8,p->egg?"EGG":"#"+std::to_string(p->species),2,ink);
                else board.text(x+8,y+8,std::to_string(n+1),2,muted);
            }
        }else{
            board.rect(23,67,354,133,gold);
            board.rect(26,70,348,127,paper);
            const auto heading=page_==Page::Browser?"MANAGE GAME SAVES":
                page_==Page::Summary?"WELCOME, TRAINER":
                page_==Page::Course?"CHOOSE A ROUTE":"STROLL PREVIEW";
            board.text(39,84,heading,3,ink);
            if(page_==Page::Browser){
                board.text(39,116,"OPEN AN HGSS SAVE FROM THE SD CARD.",2,ink);
                board.text(39,143,"FILES ARE NEVER MODIFIED HERE.",2,ink);
            }else if(page_==Page::Summary){
                board.text(39,116,display(preview_->trainerName,21),3,ink);
                board.text(39,147,display(preview_->game,41),2,ink);
                board.text(39,168,"SELECT A POKEMON FROM YOUR PC BOX.",2,ink);
            }else if(!courses_.empty()){
                const auto& route=preview_->routes[courses_[course_]];
                board.text(39,117,display(route.name,40),2,ink);
                if(pokemon_)board.text(39,147,display(pokemon_->name,28)+"  LV "+std::to_string(pokemon_->level),2,ink);
                board.text(39,171,page_==Page::Review?"PREVIEW ONLY. NO TRANSFER.":"PICK AN UNLOCKED COURSE.",2,ink);
            }
        }
    }
    void render(){
        std::string frame="\x1b[33mManage Game Saves / Read-only\x1b[0m\n\n";
        if(page_==Page::Browser){
            frame+=display(folder_,38,true)+"\n\n";
            for(auto n=topRow(entry_);n<std::min(entries_.size(),topRow(entry_)+visibleRows);++n){
                const auto& item=entries_[n];
                frame+=(n==entry_?"> ":"  ");
                frame+=item.folder?"[Dir] ":"[S"+std::to_string(*saveNumber(item.order))+"] ";
                frame+=display(item.name,30)+'\n';
            }
            if(entries_.empty()&&notice_.empty())frame+="No folders or saves here.\n";
            if(truncated_)frame+="Listing limited in this folder.\n";
            frame+="\nUp/Down: Select   A: Open\nB: Parent/Back   X: SD root   Y: Reload\nS0: .sav   S1-S9: TWiLight save slot\n";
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
            frame+="Slot "+std::to_string(slot_+1)+" / 30\n";
            if(const auto* p=slots_[slot_]){
                frame+=display(p->name,29)+(p->egg?" [Egg]":" Lv "+std::to_string(p->level))+'\n';
                frame+="Species "+std::to_string(p->species)+'\n';
            }else frame+="Empty or invalid slot\n";
            frame+="\nD-pad: Move   L/R: Change box\nA: Choose   B: Save details\n";
        }else if(page_==Page::Course){
            frame+="Unlocked courses\n\n";
            for(auto n=topRow(course_);n<std::min(courses_.size(),topRow(course_)+visibleRows);++n)
                frame+=(n==course_?"> ":"  ")+display(preview_->routes[courses_[n]].name,36)+'\n';
            frame+="\nUp/Down: Course   A: Preview   B: PC\n";
        }else{
            const auto& p=*pokemon_;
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
bool runSaveManager(const BoxPreviewArt& art,const std::function<void(bool)>& music){return SaveManager{art}.run(music);}
}
