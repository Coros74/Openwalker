#include "picker_species.hpp"
#include "save_manager.hpp"
#include "save_preview_board.hpp"
#include "picker_font.hpp"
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
constexpr char pickerConfigDir[]="sdmc:/3ds/OpenWalker";
constexpr char pickerDirectoryFile[]="sdmc:/3ds/OpenWalker/last-save-directory.cfg";
std::string loadPickerDirectory() {
    auto* file=std::fopen(pickerDirectoryFile,"rb");
    if(!file)return sdRoot;
    char bytes[maxPath+2];
    const auto length=std::fread(bytes,1,sizeof(bytes),file);
    const bool complete=std::feof(file)&&!std::ferror(file);
    std::fclose(file);
    if(!complete||length<=1||bytes[length-1]!='\n')return sdRoot;
    std::string folder(bytes,length-1);
    if(folder.compare(0,sizeof(sdRoot)-1,sdRoot)!=0||
       folder.find_first_of(std::string_view("\\:\0\r\n",5),sizeof(sdRoot)-1)!=std::string::npos)
        return sdRoot;
    if(folder!=sdRoot){
        std::size_t start=sizeof(sdRoot)-1;
        while(start<=folder.size()){
            const auto end=folder.find('/',start);
            const auto name=folder.substr(start,end-start);
            if(name.empty()||name=="."||name=="..")return sdRoot;
            if(end==std::string::npos)break;
            start=end+1;
        }
    }
    return folder;
}
void rememberPickerDirectory(const std::string& folder) {
    if(folder.find_first_of("\r\n")!=std::string::npos)return;
    // This is a best-effort preference, not part of the save transaction.
    // A truncated record lacks its final newline and is ignored on next open.
    mkdir(pickerConfigDir,0777);
    if(auto* file=std::fopen(pickerDirectoryFile,"wb")){
        if(std::fwrite(folder.data(),1,folder.size(),file)==folder.size())
            std::fputc('\n',file);
        std::fclose(file);
    }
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
constexpr int gridX=8, gridY=39, cellW=36, cellH=33;
class SaveManager {
public:
    explicit SaveManager(const BoxPreviewArt& art,const SaveSelection& selected,SaveSource source={},const std::function<void()>& cue={}):art_(art),selected_(selected),cue_(cue),sourceCallback_(std::move(source)){}
    ~SaveManager(){setBoxDisplay(false);}
    bool run(const std::function<void(bool)>& music){
        folder_=loadPickerDirectory();
        if(!refresh()&&folder_!=sdRoot){folder_=sdRoot;refresh();}
        while(aptMainLoop()){
            hidScanInput();
            const auto keys=hidKeysDown();
            if(keys&KEY_START)return false;
            if(keys&KEY_B){if(!back())return true;}
            else if((keys&KEY_TOUCH)&&graphicalPage())handleTouch();
            else input(keys);
            if(done_)return true;
            if(music)music(page_==Page::Box||page_==Page::Course||page_==Page::Review);
            setBoxDisplay(graphicalPage());
            if(page_==Page::Box)renderBox();
            else if(boxDisplay_)renderRoutePanel();
            else render();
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
    const SaveSelection& selected_;
    std::function<void()> cue_;
    bool header_=false,confirming_=false,yes_=true;
    void tick(){if(cue_)cue_();}
    SaveSource sourceCallback_;
    std::vector<std::uint8_t> reviewed_;
    std::string source_;
    bool done_=false;
    std::array<BoxPreviewPixels,30> boxArt_{};
    std::array<bool,30> hasArt_{};
    std::vector<std::size_t> courses_;
    std::optional<host::SavePreview> preview_;
    Page page_=Page::Browser;
    std::size_t entry_=0,slot_=0,course_=0;
    const host::BoxedPokemon* pokemon_=nullptr;
    unsigned box_=1;
    bool truncated_=false;

    bool refresh(const std::string& regain={}) {
        entries_.clear();entry_=0;truncated_=false;notice_.clear();
        DIR* dir=opendir(folder_.c_str());
        if(!dir){notice_="Could not open this folder.";return false;}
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
        return true;
    }
    void openSave(const std::string& name,const std::string& path) {
        std::string error;
        auto bytes=host::readHgssSaveFile(path,error);
        if(!bytes){notice_=error.empty()?"Could not read the save.":error;return;}
        preview_=host::previewHgss(bytes->data(),bytes->size(),error);
        if(!preview_){notice_=error.empty()?"Not a supported HGSS save.":error;return;}
        rememberPickerDirectory(folder_);
        filename_=name;source_=path;reviewed_=std::move(*bytes);notice_.clear();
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
            case Page::Box:if(confirming_){confirming_=false;tick();break;}return false; // Cancel selection and return directly to the walker.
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
            case Page::Summary:if(keys&KEY_A){
                if(sourceCallback_){done_=sourceCallback_(source_,reviewed_,notice_);lastFrame_.clear();}
                else page_=Page::Box;
            }break;
            case Page::Box:{
                if(confirming_){
                    if(keys&(KEY_DLEFT|KEY_DUP)){if(!yes_){yes_=true;tick();}}
                    else if(keys&(KEY_DRIGHT|KEY_DDOWN)){if(yes_){yes_=false;tick();}}
                    else if(keys&KEY_A){tick();confirming_=false;if(yes_){pokemon_=slots_[slot_];course_=0;page_=Page::Course;}}
                    return;
                }
                if((keys&KEY_L)||(header_&&(keys&KEY_DLEFT))){
                    box_=box_>1?box_-1:pcBoxes;refreshBox();tick();return;
                }
                if((keys&KEY_R)||(header_&&(keys&KEY_DRIGHT))){
                    box_=box_<pcBoxes?box_+1:1;refreshBox();tick();return;
                }
                if(header_){if(keys&KEY_DDOWN){header_=false;tick();}return;}
                const auto prior=slot_;
                if((keys&KEY_DLEFT)&&slot_%6>0)--slot_;
                else if((keys&KEY_DRIGHT)&&slot_%6<5)++slot_;
                else if(keys&KEY_DUP){if(slot_>=6)slot_-=6;else{header_=true;tick();return;}}
                else if((keys&KEY_DDOWN)&&slot_<24)slot_+=6;
                if(slot_!=prior){notice_.clear();tick();return;}
                if(!(keys&KEY_A))return;
                if(!slots_[slot_]){notice_="This slot is empty or invalid.";return;}
                if(slots_[slot_]->egg){notice_="Eggs cannot be selected.";return;}
                if(courses_.empty()){notice_="No unlocked courses in this save.";return;}
                notice_.clear();confirming_=true;yes_=true;tick();
                break;
            }
            case Page::Course:{
                const auto prior=course_;
                moveChoice(course_,courses_.size(),keys);
                if(course_!=prior){tick();break;}
                if((keys&KEY_A)&&course_<courses_.size()){tick();page_=Page::Review;}
                break;
            }
            case Page::Review:
                if((keys&KEY_A)&&selected_&&!preview_->nativeCompanionPresent&&preview_->nativeState<=1){
                    tick();setBoxDisplay(false);
                    done_=selected_(source_,reviewed_,pokemon_->position.box,pokemon_->position.slot,preview_->routes[courses_[course_]].id,notice_);
                }
                break;
        }
    }
    bool boxDisplay_=false;
    void setBoxDisplay(bool enabled){
        if(enabled==boxDisplay_)return;
        boxDisplay_=enabled;
        if(enabled){
            // Draw the complete RGB8 frame into the back buffer. A console
            // uses one buffer, but drawing a graphical screen into that
            // displayed buffer can expose partially painted frames.
            gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
            gfxSetDoubleBuffering(GFX_BOTTOM,true);
        }
        else consoleInit(GFX_BOTTOM,nullptr);
        lastFrame_.clear();
    }
    bool graphicalPage() const {return page_==Page::Box||page_==Page::Course||page_==Page::Review;}
    static constexpr std::size_t routeRows=6;
    std::size_t routeStart()const{return course_>=routeRows?course_-routeRows+1:0;}
    void handleTouch(){
        touchPosition touch{};
        hidTouchRead(&touch);
        const int x=touch.px,y=touch.py;
        if(page_!=Page::Box){
            if(y>=192&&y<235){
                if(x>=10&&x<110){if(!back())done_=true;}
                else if(x>=210&&x<310)input(KEY_A);
            }else if(page_==Page::Course){
                if(y<35&&x<53)input(KEY_DUP);
                else if(y<35&&x>=267)input(KEY_DDOWN);
                else if(x>=10&&x<310&&y>=38&&y<182&&(y-38)%24<22){
                    const auto n=routeStart()+std::size_t((y-38)/24);
                    if(n<courses_.size()&&course_!=n){course_=n;tick();}
                }
            }
            return;
        }
        if(confirming_){
            if(x>=245&&x<315){
                if(y>=151&&y<187){yes_=true;input(KEY_A);}
                else if(y>=193&&y<229){yes_=false;input(KEY_A);}
            }
            return;
        }
        if(y>=4&&y<33){
            if(x>=5&&x<43)input(KEY_L);
            else if(x>=192&&x<230)input(KEY_R);
            else if(x>=43&&x<192&&!header_){header_=true;tick();}
            return;
        }
        if(y>=210){
            if(x>=243){if(!back())done_=true;}
            return;
        }
        if(x>=245&&x<303&&y>=151&&y<184){header_=false;input(KEY_A);return;}
        const int dx=x-gridX,dy=y-gridY;
        if(dx<0||dy<0||dx>=6*cellW||dy>=5*cellH)return;
        const auto selected=std::size_t(dy/cellH*6+dx/cellW);
        if(slot_!=selected||header_)tick();
        slot_=selected;header_=false;notice_.clear();
    }
    void drawBoxIcon(const save_board::Canvas& board,const BoxPreviewPixels& icon,int x,int y,int size){
        for(int dy=0;dy<size;++dy)for(int dx=0;dx<size;++dx){
            const auto pixel=icon[(dy*kBoxIconSize/size)*kBoxIconSize+dx*kBoxIconSize/size];
            if(pixel&0x8000)board.rect(x+dx,y+dy,1,1,{
                static_cast<std::uint8_t>(boxChannel((pixel>>10)&31)),
                static_cast<std::uint8_t>(boxChannel((pixel>>5)&31)),
                static_cast<std::uint8_t>(boxChannel(pixel&31))});
        }
    }
    static void boxCard(const save_board::Canvas& board,int x,int y,int w,int h,
                        save_board::Color fill){
        board.rect(x+2,y,w-4,h,{221,235,234});
        board.rect(x,y+2,w,h-4,{221,235,234});
        board.rect(x+2,y+2,w-4,h-4,{62,85,88});
        board.rect(x+5,y+5,w-10,h-10,fill);
    }
    static void boxCursor(const save_board::Canvas& board,int x,int y){
        constexpr std::array<std::string_view,11> arrow{{
            "........###", ".......#W#.", "......#W#..",
            ".....#W#...", "....#W#....", "####W#.....",
            "#WWW#......", "#WW#.......", "#W#........",
            "#W#........", "##........."}};
        for(int row=0;row<int(arrow.size());++row)
            for(int col=0;col<int(arrow[row].size());++col){
                const char c=arrow[row][col];
                if(c!='.')board.rect(x+col,y+row,1,1,c=='#'?save_board::Color{40,57,66}:save_board::Color{255,255,255});
            }
    }
    void renderBox(){
        using namespace save_board;
        constexpr Color teal{33,145,149},lightTeal{60,170,172},blue{32,111,229},
            blueLight{76,153,249},surface{247,249,248},shelf{151,160,166};
        u16 rows=0,cols=0;
        const auto pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&rows,&cols);
        if(!pixels || cols!=320 || rows!=240)return;
        Canvas board{pixels,cols,rows};
        board.rect(0,0,320,240,teal);
        for(int y=0;y<240;y+=4)board.rect(0,y,320,1,lightTeal);
        const auto button=[&](int x,int y,int w,int h,std::string_view label){
            boxCard(board,x,y,w,h,blue);
            board.rect(x+5,y+5,w-10,3,blueLight);
            if(label=="<"||label==">"){
                // Solid arrow pictograms like the original box navigation.
                const int cx=x+w/2,cy=y+h/2;
                for(int dx=0;dx<10;++dx){
                    const int half=dx*7/9;
                    board.rect(label=="<"?cx-5+dx:cx+4-dx,cy-half,1,2*half+1,white);
                }
            }else menuText(board,x+(w-int(label.size())*menuAdvance)/2,y+(h-14)/2,label,white);
        };
        button(5,4,38,29,"<");
        button(192,4,38,29,">");
        boxCard(board,42,4,151,29,surface);
        const auto title="BOX "+std::to_string(box_);
        menuText(board,117-int(title.size())*menuAdvance/2,12,title,ink);
        boxCard(board,2,34,228,176,surface);
        boxCard(board,230,35,88,175,blue);
        boxCard(board,245,49,58,44,surface);
        boxCard(board,245,105,58,33,shelf);
        button(245,151,58,33,"TAKE");
        for(std::size_t n=0;n<slots_.size();++n){
            const int x=gridX+int(n%6)*cellW,y=gridY+int(n/6)*cellH;
            if(hasArt_[n]) drawBoxIcon(board,boxArt_[n],x+2,y+1,kBoxIconSize);
            else if(const auto* p=slots_[n])
                menuText(board,x+2,y+9,p->egg?"EGG":"#"+std::to_string(p->species),ink);
        }
        if(confirming_){
            if(hasArt_[slot_])drawBoxIcon(board,boxArt_[slot_],258,55,kBoxIconSize);
            else if(const auto* p=slots_[slot_])menuText(board,253,63,display(hgssSpeciesName(p->species),7),ink);
            boxCursor(board,283,43);
        }else if(header_)boxCursor(board,160,8);
        else boxCursor(board,gridX+int(slot_%6)*cellW+25,gridY+int(slot_/6)*cellH-6);
        boxCard(board,2,210,239,29,surface);
        const auto prompt=notice_.empty()?"Which Pokemon will you take?":display(notice_,28);
        menuText(board,9,217,prompt,ink);
        button(242,210,76,29,"CANCEL");
        if(confirming_){
            // As on the original picker, dim the box view and replace the
            // bottom prompt, leaving the selected creature visible in its
            // destination slot. The two confirmation choices are vertically
            // aligned to the right and use the same coordinates as hit testing.
            for(int i=0;i<320*240*3;++i)pixels[i]=static_cast<std::uint8_t>(pixels[i]*3/5);
            boxCard(board,2,210,239,29,surface);
            menuText(board,9,217,"Is this Pokemon OK?",ink);
            const auto choice=[&](int y,bool focused,std::string_view label){
                board.rect(245,y,70,36,focused?Color{213,52,51}:Color{51,72,82});
                board.rect(248,y+3,64,30,surface);
                board.rect(249,y+21,62,11,{203,211,211});
                menuText(board,280-int(label.size())*menuAdvance/2,y+11,label,ink);
            };
            choice(151,yes_,"YES");
            choice(193,!yes_,"NO");
        }
    }
    void renderRoutePanel(){
        using namespace save_board;
        constexpr Color grass{26,206,135},dot{231,226,116},green{40,104,63},blue{43,111,187};
        u16 rows=0,cols=0;
        const auto pixels=gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,&rows,&cols);
        if(!pixels || cols!=320 || rows!=240)return;
        Canvas board{pixels,cols,rows};
        board.rect(0,0,320,240,grass);
        for(int y=4;y<240;y+=8)
            for(int x:{2,316})board.rect(x,y,3,3,dot);
        const auto button=[&](int x,int y,int w,int h,std::string_view label){
            board.rect(x+2,y+2,w,h,navy);
            board.rect(x,y,w,h,blue);
            board.text(x+(w-int(label.size())*8)/2,y+(h-10)/2,label,2,white);
        };
        board.rect(54,5,212,27,green);
        board.text(68,14,page_==Page::Course?"UNLOCKED COURSES":"STROLL PREVIEW",2,white);
        if(page_==Page::Course){
            button(10,5,42,27,"UP");
            button(268,5,42,27,"DOWN");
            for(auto n=routeStart();n<std::min(courses_.size(),routeStart()+routeRows);++n){
                const int y=38+int(n-routeStart())*24;
                board.rect(10,y,300,22,n==course_?Color{218,70,52}:green);
                board.rect(12,y+2,296,18,{32,142,115});
                board.rect(13,y+3,294,2,{114,206,156});
                board.text(18,y+6,display(preview_->routes[courses_[n]].name,35),2,white);
            }
            button(210,192,100,43,"PREVIEW");
        }else{
            board.rect(10,38,300,144,paper);
            if(selected_&&!preview_->nativeCompanionPresent&&preview_->nativeState<=1){
                board.text(17,56,"CLOSE YOUR GAME FIRST.",2,ink);
                board.text(17,78,"USE A DISPOSABLE SAVE COPY.",2,ink);
                board.text(17,100,"A VERIFIED BACKUP IS MADE",2,ink);
                board.text(17,118,"BEFORE THE SAVE CHANGES.",2,ink);
                if(!notice_.empty())board.text(17,149,display(notice_,44),1,{165,57,45});
                button(210,192,100,43,"START");
            }else{
            board.text(17,57,"YOUR SAVE WILL NOT CHANGE.",2,ink);
            board.text(17,86,"THIS IS A PREVIEW OF THE",2,ink);
            board.text(17,104,"SELECTED POKEMON AND ROUTE.",2,ink);
            if(preview_->nativeCompanionPresent||preview_->nativeState>1){
                board.text(17,123,"NATIVE WALKER SLOT IN USE",2,{165,57,45});
                board.text(17,138,"OR UNKNOWN.",2,{165,57,45});
            }
            board.text(17,162,"PREVIEW ONLY. NO TRANSFER.",2,green);
            }
        }
        button(10,192,100,43,"BACK");
    }
    void renderBoard(){
        using namespace save_board;
        u16 rows=0,cols=0;
        const auto pixels=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,&rows,&cols);
        if(!pixels || cols!=400 || rows!=240)return;
        Canvas board{pixels,cols,rows};
        if(page_==Page::Course||page_==Page::Review){
            board.rect(0,0,400,240,{26,206,135});
            for(int y=52;y<240;y+=8)
                for(int x:{4,12,386,394})board.rect(x,y,3,3,{231,226,116});
        }else{
            board.rect(0,0,400,240,deep);
            for(int y=48;y<240;y+=12)board.rect(0,y,400,3,stripe);
        }
        board.rect(0,0,400,44,navy);
        board.rect(0,42,400,3,gold);
        board.text(20,14,"OPENWALKER",3,white);
        board.text(280,19,selected_||sourceCallback_?"SAVE TEST":"READ ONLY",2,gold);
        if(page_==Page::Box){
            constexpr Color pcField{103,161,147},pcLine{123,179,162},surface{249,250,249};
            board.rect(0,0,400,240,pcField);
            for(int y=0;y<240;y+=4)board.rect(0,y,400,1,pcLine);
            if(hasArt_[slot_])drawBoxIcon(board,boxArt_[slot_],48,81,64);
            const auto* p=slots_[slot_];
            boxCard(board,157,55,218,29,surface);
            boxCard(board,157,87,218,29,surface);
            boxCard(board,157,119,218,48,surface);
            menuText(board,170,62,p?display(p->name,18):"Empty slot",ink);
            if(p&&!p->egg)menuText(board,312,62,"Lv. "+std::to_string(p->level),ink);
            menuText(board,170,94,p?(p->egg?"Egg":std::string(hgssSpeciesName(p->species))):"No Pokemon",ink);
            board.rect(162,124,208,17,{181,204,207});
            menuText(board,170,125,"Item",ink);
            menuText(board,170,147,p?(p->heldItem?"#"+std::to_string(p->heldItem):"None"):"-",ink);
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
                if(page_==Page::Review){
                    board.text(39,147,display(pokemon_->name,28)+"  LV "+std::to_string(pokemon_->level),2,ink);
                    board.text(39,171,"BOX "+std::to_string(pokemon_->position.box)+
                        " / SLOT "+std::to_string(pokemon_->position.slot),2,ink);
                }else{
                    std::string lines;
                    appendWrapped(lines,route.description,3);
                    std::string_view rest=lines;
                    for(int y=143;!rest.empty()&&y<=179;y+=17){
                        const auto end=rest.find('\n');
                        board.text(39,y,rest.substr(0,end),2,ink);
                        if(end==rest.npos)break;
                        rest.remove_prefix(end+1);
                    }
                }
            }
        }
    }
    void render(){
        std::string frame=selected_||sourceCallback_?"\x1b[33mManage Game Saves / Test\x1b[0m\n\n":"\x1b[33mManage Game Saves / Read-only\x1b[0m\n\n";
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
            frame+=sourceCallback_?"\nA: Choose this save   B: Files\n":"\nA: Browse PC boxes   B: Files\n";
        }
        if(!notice_.empty()){frame+='\n';appendWrapped(frame,notice_,3);}
        frame+="\nSTART: Exit app\n";
        if(frame!=lastFrame_){consoleClear();std::printf("%s",frame.c_str());lastFrame_=std::move(frame);}
    }
};
}
bool runSaveSourcePicker(const SaveSource& source){return SaveManager{{},{},source}.run({});}
bool runSaveManager(const BoxPreviewArt& art,const std::function<void(bool)>& music,const SaveSelection& selected,const std::function<void()>& cue){
    const bool keepRunning=SaveManager{art,selected,{},cue}.run(music);
    if(music)music(false);
    return keepRunning;
}
}
