#include <SDL.h>
#include "host_ui.hpp"
#include "host_departure.hpp"
#include "host_return.hpp"
#include "lan_interfaces.hpp"
#include "../common/hgss_save_name.hpp"
#include "../common/system_clock.hpp"
#include "pwx/framebuffer.hpp"
#include "pwx/host/hgss_species.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include <algorithm>
#include <array>
#include <ctime>
#include <fstream>
#include <functional>
#include <sstream>

namespace pwx::desktop {
namespace {
namespace fs=std::filesystem;
using namespace transport;

constexpr int width=480,height=320, rowY=111,rowH=24,rowsVisible=7;
constexpr SDL_Color ink{32,48,62,255}, pale{237,246,220,255}, paper{255,255,238,255},
    green{86,137,100,255}, mint{190,226,169,255}, nav{51,64,102,255}, white{255,255,255,255},
    ochre{252,218,138,255}, muted{81,95,105,255}, danger{146,62,43,255};

void color(SDL_Renderer* r,SDL_Color c){SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);}
void box(SDL_Renderer* r,int x,int y,int w,int h,SDL_Color c){color(r,c);const SDL_Rect b{x,y,w,h};SDL_RenderFillRect(r,&b);}
void outline(SDL_Renderer* r,int x,int y,int w,int h,SDL_Color c){color(r,c);const SDL_Rect b{x,y,w,h};SDL_RenderDrawRect(r,&b);}
std::string clipped(std::string_view text,std::size_t limit){
    if(text.size()<=limit)return std::string(text);
    return std::string(text.substr(0,limit>3?limit-3:limit))+(limit>3?"...":"");
}
// GCC 16 defaults to C++20: filesystem U8 output is char8_t, while SDL
// and our renderer use UTF-8 bytes in char strings. Keep both modes valid.
std::string shownPath(const fs::path& path){
    const auto bytes=path.u8string();
    return std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size());
}
fs::path utf8Path(std::string_view bytes){
#if defined(__cpp_char8_t)
    std::u8string units;
    units.reserve(bytes.size());
    for(unsigned char c:bytes)units.push_back(static_cast<char8_t>(c));
    return fs::path(units);
#else
    return fs::u8path(bytes.begin(),bytes.end());
#endif
}
std::string joinError(std::string error){return error.empty()?"The operation was not completed.":error;}
void text(SDL_Renderer* r,int x,int y,std::string_view words,int scale,SDL_Color c){
    // Borrow the walker's authored pixel alphabet; rasterize in short
    // segments instead of requiring a font file or a second SDL library.
    Framebuffer line;
    for(std::size_t start=0;start<words.size();start+=24){
        auto part=words.substr(start,24);
        line.clear();
        line.text(0,0,part);
        color(r,c);
        std::array<SDL_Rect,360> pixels{};
        int count=0;
        for(int dy=0;dy<5;++dy) for(int dx=0;dx<int(part.size())*4;++dx)
            if(line.at(dx,dy)==Shade::Ink)
                pixels[count++]={x+(int(start)*4+dx)*scale,y+dy*scale,scale,scale};
        if(count)SDL_RenderFillRects(r,pixels.data(),count);
    }
}
void wrapped(SDL_Renderer* r,int x,int y,std::string_view msg,int maxCols,int maxLines,SDL_Color c){
    std::istringstream lines{std::string(msg)};
    std::string paragraph;
    int drawn=0;
    while(drawn<maxLines&&std::getline(lines,paragraph)){
        std::string_view line=paragraph;
        do{
            auto end=line.size()<=std::size_t(maxCols)?line.size():line.rfind(' ',maxCols);
            if((!end&&!line.empty())||end==std::string_view::npos)end=std::size_t(maxCols);
            text(r,x,y+12*drawn,line.substr(0,end),2,c);
            line.remove_prefix(end);
            while(!line.empty()&&line.front()==' ')line.remove_prefix(1);
            ++drawn;
        }while(!line.empty()&&drawn<maxLines);
    }
}
std::uint64_t now(){return SDL_GetTicks64();}
host::NativeReturnDate today(){
    auto t=std::time(nullptr);auto* d=std::localtime(&t);
    return d?host::NativeReturnDate{unsigned(d->tm_year+1900),unsigned(d->tm_mon+1),unsigned(d->tm_mday)}:
        host::NativeReturnDate{};
}

class Ui {
public:
    explicit Ui(SDL_Renderer* renderer):r(renderer){
        SDL_RenderGetLogicalSize(r,&priorW,&priorH);
        previousTarget=SDL_GetRenderTarget(r);
        canvas=SDL_CreateTexture(r,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,width,height);
        if(canvas)SDL_SetTextureScaleMode(canvas,SDL_ScaleModeNearest);
        priorInteger=SDL_RenderGetIntegerScale(r);
        SDL_RenderSetIntegerScale(r,canvas?SDL_FALSE:SDL_TRUE);
        SDL_RenderSetLogicalSize(r,width,height);
        for(int i=0;i<SDL_NumJoysticks();++i)if(SDL_IsGameController(i)){
            pad=SDL_GameControllerOpen(i); if(pad)break;
        }
    }
    ~Ui(){
        if(pad)SDL_GameControllerClose(pad);
        if(canvas){SDL_SetRenderTarget(r,previousTarget);SDL_DestroyTexture(canvas);}
        SDL_RenderSetLogicalSize(r,priorW,priorH);
        SDL_RenderSetIntegerScale(r,priorInteger);
    }
    enum class Key { None, Up, Down, Left, Right, Ok, Back, Previous, Next, Mouse, Text, Erase, Paste, Drop };
    struct Event {Key key;int x=0,y=0;std::string value={};};
    Event input(int ms=16){
        SDL_Event e{};
        if(!SDL_WaitEventTimeout(&e,ms))return {Key::None};
        if(e.type==SDL_QUIT){closed=true;return {Key::Back};}
        if(e.type==SDL_DROPFILE){
            const std::string path=e.drop.file?e.drop.file:""; SDL_free(e.drop.file);
            return {Key::Drop,0,0,path};
        }
        if(e.type==SDL_TEXTINPUT)return {Key::Text,0,0,e.text.text};
        if(e.type==SDL_MOUSEWHEEL)return {e.wheel.y>0?Key::Up:Key::Down};
        if(e.type==SDL_MOUSEBUTTONDOWN&&e.button.button==SDL_BUTTON_LEFT){
            float x=0,y=0;SDL_RenderWindowToLogical(r,e.button.x,e.button.y,&x,&y);
            return {Key::Mouse,int(x),int(y)};
        }
        if(e.type==SDL_CONTROLLERDEVICEADDED&&!pad&&SDL_IsGameController(e.cdevice.which))
            pad=SDL_GameControllerOpen(e.cdevice.which);
        if(e.type==SDL_CONTROLLERDEVICEREMOVED&&pad&&
           SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))==e.cdevice.which){
            SDL_GameControllerClose(pad);pad=nullptr;
        }
        if(e.type==SDL_CONTROLLERBUTTONDOWN){
            switch(e.cbutton.button){
            case SDL_CONTROLLER_BUTTON_A:return {Key::Ok};
            case SDL_CONTROLLER_BUTTON_B:return {Key::Back};
            case SDL_CONTROLLER_BUTTON_DPAD_UP:return {Key::Up};
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN:return {Key::Down};
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT:return {Key::Left};
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:return {Key::Right};
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:return {Key::Previous};
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:return {Key::Next};
            default:break;
            }
        }
        if(e.type==SDL_KEYDOWN){
            switch(e.key.keysym.sym){
            case SDLK_UP:return {Key::Up};
            case SDLK_DOWN:return {Key::Down};
            case SDLK_LEFT:return {Key::Left};
            case SDLK_RIGHT:return {Key::Right};
            case SDLK_RETURN:case SDLK_KP_ENTER:return {Key::Ok};
            case SDLK_ESCAPE:return {Key::Back};
            case SDLK_BACKSPACE:return {Key::Erase};
            case SDLK_PAGEUP:return {Key::Previous};
            case SDLK_PAGEDOWN:return {Key::Next};
            case SDLK_v:if(e.key.keysym.mod&(KMOD_CTRL|KMOD_GUI))return {Key::Paste};break;
            default:break;
            }
        }
        return {Key::None};
    }
    void base(std::string_view title,std::string_view detail,std::string_view hint="Arrows / D-Pad   Enter / A   Esc / B"){
        if(canvas)SDL_SetRenderTarget(r,canvas);
        box(r,0,0,width,height,pale);
        for(int y=52;y<height-19;y+=13)
            for(int x=6+(y%2)*6;x<width;x+=15)box(r,x,y,2,2,ochre);
        box(r,0,0,width,47,nav);
        box(r,0,44,width,3,mint);
        text(r,17,11,clipped(title,35),3,white);
        text(r,18,31,"OPENWALKER  /  GAME SAVES",1,mint);
        wrapped(r,18,58,detail,55,4,ink);
        box(r,0,height-20,width,20,nav);
        text(r,15,height-14,clipped(hint,56),2,white);
    }
    void present(){
        if(canvas){
            SDL_SetRenderTarget(r,previousTarget);
            SDL_RenderSetLogicalSize(r,width,height);
            color(r,nav);SDL_RenderClear(r);
            SDL_RenderCopy(r,canvas,nullptr,nullptr);
        }
        SDL_RenderPresent(r);
    }
    void list(std::string_view title,std::string_view detail,const std::vector<std::string>& choices,
        int current,std::string_view hint="Arrows / D-Pad   Enter / A   Esc / B"){
        base(title,detail,hint);
        const auto offset=first(current,choices.size());
        for(int i=offset;i<std::min(offset+rowsVisible,int(choices.size()));++i){
            const auto y=rowY+(i-offset)*rowH;
            const bool focus=i==current;
            box(r,18,y,435,rowH-4,focus?mint:paper);
            outline(r,18,y,435,rowH-4,focus?green:muted);
            if(focus)box(r,18,y,5,rowH-4,green);
            text(r,28,y+5,clipped(choices[i],51),2,ink);
        }
        if(choices.size()>rowsVisible){
            box(r,459,rowY,4,rowsVisible*rowH-4,nav);
            const int thumb=std::max(8,rowsVisible*(rowsVisible*rowH-4)/int(choices.size()));
            const auto y=rowY+(rowsVisible*rowH-4-thumb)*offset/(int(choices.size())-rowsVisible);
            box(r,458,y,6,thumb,ochre);
        }
        present();
    }
    int navigate(const Event& e,int& current,int count) {
        if(e.key==Key::Back)return -1;
        if(count<=0)return -2;
        current=std::clamp(current,0,count-1);
        if(e.key==Key::Up)current=(current+count-1)%count;
        if(e.key==Key::Down)current=(current+1)%count;
        if(e.key==Key::Previous)current=std::max(0,current-rowsVisible);
        if(e.key==Key::Next)current=std::min(count-1,current+rowsVisible);
        if(e.key==Key::Ok)return current;
        if(e.key==Key::Mouse&&e.x>=18&&e.x<453&&e.y>=rowY&&e.y<rowY+rowsVisible*rowH){
            const auto i=first(current,count)+(e.y-rowY)/rowH;
            if(i<count&&(e.y-rowY)%rowH<rowH-4){current=i;return i;}
        }
        return -2;
    }
    int menu(std::string_view title,std::string_view detail,const std::vector<std::string>& choices,
        const std::function<std::string(int)>& activeDetail={}){
        int current=0;
        while(!closed){
            const auto msg=activeDetail?activeDetail(current):std::string(detail);
            list(title,msg,choices,current);
            const auto a=navigate(input(),current,static_cast<int>(choices.size()));
            if(a!=-2)return a;
        }
        return -1;
    }
    void notice(std::string_view title,std::string_view detail){menu(title,detail,{"Back"});}
    void progress(std::string_view title,std::string_view detail){base(title,detail,"Please wait");present();}
    std::optional<std::string> entry(std::string_view title,std::string_view hint,std::size_t cap){
        std::string value;
        SDL_StartTextInput();
        while(!closed){
            list(title,hint,{value.empty()?"Type or paste here":value.substr(value.size()>50?value.size()-50:0),"Use this value","Back"},0,
                "Ctrl+V / Cmd+V paste   Enter confirm   Esc back");
            auto e=input();
            if(e.key==Key::Back||(e.key==Key::Mouse&&e.y>=rowY+2*rowH&&e.y<rowY+3*rowH))break;
            if((e.key==Key::Ok||(e.key==Key::Mouse&&e.y>=rowY+rowH&&e.y<rowY+2*rowH))&&!value.empty()){
                SDL_StopTextInput();return value;
            }
            if(e.key==Key::Erase&&!value.empty()){
                do { const auto last=static_cast<unsigned char>(value.back());value.pop_back();
                    if((last&0xc0)!=0x80)break;
                }while(!value.empty());
            }
            if(e.key==Key::Paste){
                auto* raw=SDL_GetClipboardText();e.value=raw?raw:"";SDL_free(raw);e.key=Key::Text;
            }
            if(e.key==Key::Text&&e.value.size()<=cap-value.size()&&e.value.find_first_of("\r\n")==std::string::npos)value+=e.value;
            if(e.key==Key::Drop&&e.value.size()<=cap){
                SDL_StopTextInput();return e.value;
            }
        }
        SDL_StopTextInput();return {};
    }
    SDL_Renderer* r;
    bool closed=false;
private:
    static int first(int current,std::size_t count){return std::clamp(current-rowsVisible+1,0,std::max(0,int(count)-rowsVisible));}
    SDL_GameController* pad=nullptr;
    SDL_Texture* canvas=nullptr;
    SDL_Texture* previousTarget=nullptr;
    SDL_bool priorInteger=SDL_FALSE;
    int priorW=0,priorH=0;
};
using Key=Ui::Key;

class HostLock {
public:
    explicit HostLock(const fs::path& root):path(root/"save-manager.lock"){
        std::error_code ec;owned=fs::create_directory(path,ec)&&!ec;
    }
    ~HostLock(){if(owned){std::error_code ec;fs::remove(path,ec);}}
    fs::path path; bool owned=false;
};

fs::path initialDirectory(const fs::path& preference){
    std::ifstream in(preference,std::ios::binary);
    std::array<char,4097> buf{};
    in.read(buf.data(),buf.size());
    std::error_code ec;
    if(in.eof()&&in.gcount()>0){
        const auto last=utf8Path(std::string(buf.data(),static_cast<std::size_t>(in.gcount())));
        if(fs::is_directory(last,ec)&&!ec)return last;
    }
    if(const auto* home=SDL_getenv(
#ifdef _WIN32
        "USERPROFILE"
#else
        "HOME"
#endif
        )){auto p=utf8Path(home);if(fs::is_directory(p,ec)&&!ec)return p;}
    return fs::current_path(ec);
}
void rememberDirectory(const fs::path& preference,const fs::path& path){
    std::error_code ec;
    if(fs::is_symlink(fs::symlink_status(preference,ec)))return;
    std::ofstream out(preference,std::ios::binary|std::ios::trunc);
    out<<shownPath(path);
}
bool supportedSave(const fs::path& path){return bool(platform::nativeSaveSlot(shownPath(path.filename())));}

std::optional<HgssSelection> chooseFile(Ui& ui,const fs::path& pref,std::string_view title,const char* smoke){
    if(smoke){
        std::string error;return HgssSelection::open(utf8Path(smoke),error);
    }
    auto dir=initialDirectory(pref);
    while(!ui.closed){
        std::vector<std::pair<fs::path,bool>> entries;
        std::error_code ec;
        for(fs::directory_iterator i(dir,fs::directory_options::skip_permission_denied,ec),end;
            !ec&&i!=end&&entries.size()<4096;i.increment(ec)){
            std::error_code detail;
            if(i->is_directory(detail)&&!detail)entries.emplace_back(i->path(),true);
            else if(supportedSave(i->path())&&i->is_regular_file(detail)&&!detail)entries.emplace_back(i->path(),false);
        }
        std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){
            return a.second!=b.second?a.second>b.second:a.first.filename()<b.first.filename();
        });
        std::vector<std::string> choices{"Enter file or folder path","Up one folder","Back"};
        for(const auto& a:entries)choices.push_back((a.second?"[Folder] ":"")+shownPath(a.first.filename()));
        int current=entries.empty()?0:3;
        while(!ui.closed){
            ui.list(title,"Choose a HeartGold or SoulSilver save. You can also drop a .sav file here.\n"+shownPath(dir),choices,current);
            const auto e=ui.input();
            const auto chosen=ui.navigate(e,current,int(choices.size()));
            if(chosen==-1||chosen==2)return {};
            if(chosen==-2&&e.key!=Key::Drop)continue;
            fs::path path;
            if(e.key==Key::Drop)path=utf8Path(e.value);
            else if(chosen==0){
                auto entry=ui.entry("Open a save","Paste a .sav path, or a folder to browse.",4096);
                if(!entry)continue;
                path=utf8Path(*entry);
                if(path.is_relative())path=dir/path;
            }else if(chosen==1){auto parent=dir.parent_path();if(!parent.empty())dir=parent;break;}
            else path=entries[std::size_t(chosen-3)].first;
            ec.clear();
            if(fs::is_directory(path,ec)&&!ec){dir=path;break;}
            std::string error;
            auto save=HgssSelection::open(path,error);
            if(!save){ui.notice("Couldn't open save",joinError(error));continue;}
            const auto absolute=fs::absolute(path,ec);
            if(!ec)rememberDirectory(pref,absolute.parent_path());
            return save;
        }
    }
    return {};
}

bool choosePokemon(Ui& ui,HgssSelection& save,unsigned& page,unsigned& cursor){
    using K=Ui::Key;
    std::string error;
    const auto& p=save.preview();
    if(p.nativeCompanionPresent||p.nativeState>1){
        ui.notice("Pokemon already away","Return your current stroll before choosing another Pokemon.");
        return false;
    }
    while(!ui.closed){
        std::array<const host::BoxedPokemon*,30> cells{};
        for(const auto& m:p.pokemon)if(m.position.box==page&&m.position.slot>=1&&m.position.slot<=30)
            cells[m.position.slot-1]=&m;
        const auto* chosen=cells[cursor];
        ui.base(p.game+"  /  "+p.trainerName,
            error.empty()?(chosen?chosen->name+"  /  "+
                std::string(host::hgssSpeciesName(chosen->species))+"  /  Lv "+std::to_string(chosen->level):
                "Welcome! Choose a Pokemon from your PC Box to take on a stroll."):error,
            "D-Pad move   L/R or PgUp/PgDn boxes   A take   B back");
        const auto label="PC Box "+std::to_string(page)+" / 18";
        box(ui.r,18,109,444,24,green);outline(ui.r,18,109,444,24,ink);
        text(ui.r,34,116,"<",2,white);text(ui.r,436,116,">",2,white);
        text(ui.r,184,116,label,2,white);
        for(unsigned i=0;i<30;++i){
            const int x=18+int(i%6)*74,y=139+int(i/6)*30;
            box(ui.r,x,y,70,27,i==cursor?ochre:(cells[i]?paper:pale));
            outline(ui.r,x,y,70,27,i==cursor?danger:green);
            if(cells[i]){
                text(ui.r,x+5,y+4,clipped(cells[i]->egg?"Egg":cells[i]->name,7),2,ink);
                if(!cells[i]->egg)text(ui.r,x+5,y+18,"Lv "+std::to_string(cells[i]->level),1,muted);
            }else text(ui.r,x+32,y+11,".",1,muted);
        }
        ui.present();
        auto e=ui.input();
        bool take=e.key==K::Ok;
        if(e.key==K::Back)return false;
        if(e.key==K::Mouse&&e.y>=109&&e.y<133){
            if(e.x<110)e.key=K::Previous;
            if(e.x>370)e.key=K::Next;
        }else if(e.key==K::Mouse&&e.y>=139&&e.y<289&&e.x>=18&&e.x<462){
            const auto n=unsigned((e.y-139)/30*6+(e.x-18)/74);
            if(n<30&&n==cursor)take=true;
            else if(n<30)cursor=n;
        }
        if(e.key==K::Previous)page=page==1?18:page-1;
        if(e.key==K::Next)page=page==18?1:page+1;
        if(e.key==K::Up)cursor=(cursor+24)%30;
        if(e.key==K::Down)cursor=(cursor+6)%30;
        if(e.key==K::Left)cursor=cursor%6?cursor-1:cursor+5;
        if(e.key==K::Right)cursor=cursor%6==5?cursor-5:cursor+1;
        if(take){
            if(const auto* m=save.choosePokemon({page,cursor+1},error)){
                if(ui.menu("Is this Pokemon OK?",m->name+"  /  "+std::string(host::hgssSpeciesName(m->species))+
                    "  /  Lv "+std::to_string(m->level),{"Yes, choose a route","No, back to the box"})==0)return true;
                error.clear();
            }
        }else if(e.key!=K::None)error.clear();
    }
    return false;
}

bool chooseCourse(Ui& ui,HgssSelection& save){
    std::vector<const host::RoutePreview*> routes;
    for(const auto& r:save.preview().routes)if(std::find(save.preview().unlockedRoutes.begin(),
        save.preview().unlockedRoutes.end(),r.id)!=save.preview().unlockedRoutes.end())routes.push_back(&r);
    std::vector<std::string> names;
    for(auto* r:routes)names.push_back(r->name);
    names.push_back("Back to your PC Box");
    auto i=ui.menu("Choose a route","",names,[&](int j){
        return j>=0&&std::size_t(j)<routes.size()?routes[j]->description:std::string("Choose one of your unlocked courses.");
    });
    if(i<0||std::size_t(i)>=routes.size())return false;
    std::string error;
    if(save.chooseRoute(routes[i]->id,error))return true;
    ui.notice("Route unavailable",joinError(error));return false;
}

std::optional<host::NativeDepartureOptions> chooseRules(Ui& ui){
    host::NativeDepartureOptions options{};
    for(;;){
        const auto label=[](const char* name,bool selected){return std::string(selected?"[ON]  ":"[OFF] ")+name;};
        auto i=ui.menu("Stroll options","Enhancements are off by default. Choose only the changes you want.",
            {label("Keep the walker awake",options.noSleep),label("Uncapped walking EXP",options.uncappedXp),
             label("Walking friendship",options.walkingFriendship),"Continue","Back"});
        if(i==0)options.noSleep=!options.noSleep;
        if(i==1)options.uncappedXp=!options.uncappedXp;
        if(i==2)options.walkingFriendship=!options.walkingFriendship;
        if(i==3){options.encounterSeed=platform::localSeconds();return options;}
        if(i<0||i==4)return {};
    }
}

std::optional<LanInterface> chooseInterface(Ui& ui){
    const auto interfaces=localLanInterfaces();
    if(interfaces.empty()){
        ui.notice("No local network","Connect this computer and the walker to the same Wi-Fi network or hotspot. Ethernet also works.");
        return {};
    }
    if(interfaces.size()==1)return interfaces.front();
    std::vector<std::string> labels;
    for(const auto& i:interfaces)labels.push_back(i.name+"  /  "+formatEndpoint({i.address,kStreamPort}));
    labels.push_back("Back");
    auto i=ui.menu("Choose a network","Choose the network shared by your computer and the walker.",labels);
    return i<0||std::size_t(i)>=interfaces.size()?std::nullopt:std::optional<LanInterface>(interfaces[i]);
}

bool connect(Ui& ui,ConnectionPilot& pilot,PairSide side,const LanInterface& net){
    const auto alias="OpenWalker computer";
    const bool started=side==PairSide::Sender?pilot.startBrowse(net.address,net.mask,now()):
        pilot.startReceive(net.address,net.mask,net.broadcast,alias,now());
    if(!started){ui.notice("Connection unavailable",pilot.message());return false;}
    int selected=0;auto last=PilotState::Idle;
    while(!ui.closed){
        const auto s=pilot.tick(now());
        if(s!=last){selected=0;last=s;}
        if(s==PilotState::Paired)return true;
        if(s==PilotState::Error){ui.notice("Connection closed",pilot.message());return false;}
        int choice=-2;
        if(s==PilotState::Browsing){
            const auto candidates=pilot.candidates(now());
            std::vector<std::string> devices;
            for(const auto& c:candidates){
                if(devices.size()>=24)break;
                auto endpoint=endpointFor(c);
                devices.push_back(c.beacon.deviceName+"  /  "+(endpoint?formatEndpoint(*endpoint):"Unavailable"));
            }
            const auto count=devices.size();devices.push_back("Enter IP address");devices.push_back("Back");
            selected=std::clamp(selected,0,int(devices.size())-1);
            ui.list("Find your walker",pilot.message(),devices,selected);
            choice=ui.navigate(ui.input(),selected,int(devices.size()));
            if(choice==int(count)){
                auto address=ui.entry("Direct connect","Enter the address on the other walker's Receive screen, including port if shown.",64);
                if(address)pilot.connect(*address,now());
            }else if(choice>=0&&std::size_t(choice)<count){
                const auto endpoint=endpointFor(candidates[choice]);
                if(endpoint)pilot.connect(*endpoint,now());
            }else if(choice==int(count)+1||choice==-1)return false;
        }else if(s==PilotState::Confirm){
            auto code=pilot.pairingCode();
            ui.list(code?"Check code  "+formatPairingCode(*code):"Check pairing code",
                "Does this six-digit code match the other device? Confirm on both only if it matches.",
                {"Yes, codes match","Cancel connection"},selected);
            choice=ui.navigate(ui.input(),selected,2);
            if(choice==0)pilot.approve(now());
            if(choice==1||choice==-1)return false;
        }else{
            std::string detail=pilot.message();
            if(auto endpoint=pilot.receiverEndpoint();s==PilotState::ReceiveWaiting&&endpoint)
                detail="Select Return Pokemon on your walker.\nThis computer: "+formatEndpoint(*endpoint);
            if(auto code=pilot.pairingCode();s==PilotState::WaitingPeer&&code)detail+="\nCode: "+formatPairingCode(*code);
            ui.list(s==PilotState::ReceiveWaiting?"Waiting for your walker":"Connecting",detail,{"Cancel"},0);
            if(ui.navigate(ui.input(),selected,1)!=-2)return false;
        }
    }
    return false;
}

void runDeparture(Ui& ui,HostDeparture& handoff,const LanInterface& network){
    ConnectionPilot pilot(ReceivePurpose::Walk);
    if(!connect(ui,pilot,PairSide::Sender,network))return;
    if(!handoff.attach(*pilot.pairedLink())){ui.notice("Departure not ready","Reopen the transfer from Save Manager.");return;}
    struct Detach{HostDeparture& h;~Detach(){h.detach();}} detach{handoff};
    std::string error;int cursor=0;
    while(!ui.closed){
        auto link=pilot.tick(now());
        if(link!=PilotState::Paired){ui.notice("Departure paused","Reconnect from Resume transfer. Keep both devices' stroll data.");return;}
        const auto state=handoff.tick(now());
        if(state==DepartureState::Complete){ui.notice("Pokemon sent","The walker accepted your Pokemon. Your game save stayed on this computer.");return;}
        if(state==DepartureState::Aborted){ui.notice("Departure cancelled","No Pokemon was removed from your save.");return;}
        if(!state||state==DepartureState::Error){ui.notice("Departure paused",error.empty()?"Use Resume transfer to reconnect.":error);return;}
        if(state==DepartureState::ReviewCommit){
            const bool resuming=handoff.record()&&handoff.record()->phase==HandoffPhase::HostCommitIntent;
            auto choices=std::vector<std::string>{resuming?"Resume the approved write":"Save and send Pokemon",
                resuming?"Disconnect":"Cancel departure on both devices"};
            cursor=std::clamp(cursor,0,1);
            ui.list(resuming?"Resume departure":"Ready to send?",
                "Your walker accepted the stroll. Your backup is ready. Close the game or emulator before saving.",
                choices,cursor);
            const auto selected=ui.navigate(ui.input(),cursor,int(choices.size()));
            if(selected==-1||(selected==1&&resuming))return;
            if(selected==1&&!handoff.cancelDeparture(now())){
                ui.notice("Departure paused","Disconnect and reopen the transfer to retry.");return;
            }
            if(selected==0){
                ui.progress("Sending your Pokemon","Updating the game save and verifying the result.");
                if(!handoff.approveSaveWrite(now(),error)){ui.notice("Departure paused",joinError(error));return;}
            }
        }else{
            ui.list("Sending a stroll","Waiting for the other device to review the stroll. You can reconnect if interrupted.",
                {"Disconnect"},0);
            cursor=0;if(ui.navigate(ui.input(),cursor,1)!=-2)return;
        }
    }
}

std::string returnSummary(const HostReturn& transfer){
    const auto* r=transfer.review();const auto* o=transfer.offer();
    if(!r||!o)return "Close the game or emulator first. Only a previously approved write can be resumed.";
    const auto& s=r->summary;
    const auto levels=s.newLevel>=s.oldLevel?s.newLevel-s.oldLevel:0;
    return "Steps "+std::to_string(o->results.steps)+"  /  Watts +"+std::to_string(s.wattsAdded)+
        "  /  EXP +"+std::to_string(s.xpAdded)+"  /  Levels +"+std::to_string(levels)+
        "\nCaught "+std::to_string(s.capturedSpecies.size())+"  /  Items "+std::to_string(o->results.items.size())+
        "  /  Gifts "+std::to_string(o->results.friendGifts.size())+
        "\nClose the game or emulator before saving.";
}
void runReturn(Ui& ui,const DesktopHostPaths& paths,std::optional<HgssSelection> target,const LanInterface& network){
    ConnectionPilot pilot(ReceivePurpose::Return);
    if(!connect(ui,pilot,PairSide::Receiver,network))return;
    HostReturn transfer(paths,*pilot.pairedLink(),std::move(target),today());
    int cursor=0;
    while(!ui.closed){
        if(pilot.tick(now())!=PilotState::Paired){
            ui.notice("Return paused","Reconnect to finish the same return. Keep the walker data.");return;
        }
        transfer.tick(now());
        const auto s=transfer.state();
        if(s==HostReturnState::Complete){ui.notice("Return complete","Your game save was verified and the receipt was sent back to the walker.");return;}
        if(s==HostReturnState::Failed){ui.notice("Return paused",joinError(transfer.error()));return;}
        if(s==HostReturnState::Review||s==HostReturnState::Resume){
            ui.list("Stroll journal",returnSummary(transfer),
                {s==HostReturnState::Review?"Back up and save results":"Resume the approved write","Keep the stroll on the walker"},cursor);
            const auto a=ui.navigate(ui.input(),cursor,2);
            if(a==-1||a==1)return;
            if(a==0){ui.progress("Saving stroll results","Backing up and verifying the game save.");transfer.approveSaveWrite(now());}
        }else{
            ui.list("Receiving stroll results","Waiting for the walker to finish the connection.",{"Disconnect"},0);
            cursor=0;if(ui.navigate(ui.input(),cursor,1)!=-2)return;
        }
    }
}

void sendFromSave(Ui& ui,const DesktopHostPaths& paths,const fs::path& pref){
    auto source=chooseFile(ui,pref,"Send to walker",nullptr);
    if(!source)return;
    unsigned boxIndex=1,cursor=0;
    while(choosePokemon(ui,*source,boxIndex,cursor)){
        if(!chooseCourse(ui,*source))continue;
        auto options=chooseRules(ui);
        if(!options)continue;
        std::string error;
        auto review=source->reviewDeparture(error);
        if(!review){ui.notice("Can't prepare stroll",joinError(error));continue;}
        if(ui.menu("Ready for a stroll?",review->display.name+
            " will go to your walker. Close the game or emulator before continuing. OpenWalker will verify a backup first.",
            {"Prepare backup and continue","Back"})!=0)return;
        auto net=chooseInterface(ui);if(!net)return;
        ui.progress("Preparing the stroll","Creating a verified backup. Your game save is not being changed.");
        auto draft=source->prepareApprovedDeparture(paths,*options,error);
        if(!draft){ui.notice("Couldn't prepare",joinError(error));return;}
        auto departure=HostDeparture::start(paths,*draft,error);
        if(!departure){ui.notice("Couldn't start transfer",joinError(error));return;}
        runDeparture(ui,*departure,*net);
        return;
    }
}

void resumeDeparture(Ui& ui,const DesktopHostPaths& paths){
    std::vector<std::string> labels,ids;
    std::error_code ec;
    for(fs::directory_iterator i(fs::path(paths.transfers),fs::directory_options::skip_permission_denied,ec),end;
        !ec&&i!=end&&ids.size()<512;i.increment(ec)){
        auto id=shownPath(i->path().filename());
        if(id.size()!=32||id.find_first_not_of("0123456789abcdef")!=std::string::npos)continue;
        if(host::nativeRecoveryState(paths.journal,id)!=host::NativeRecoveryState::None)continue;
        HandoffFileStore store(paths.transfers+"/"+id,PairSide::Sender);
        const auto status=store.load();
        if(store.current()&&status==HandoffStoreStatus::Ready){
            const auto& r=*store.current();
            if(r.phase==HandoffPhase::HostDone||r.phase==HandoffPhase::HostCancelDone)continue;
            std::string why;
            auto p=parseWalkSession(r.offer.document,why);
            labels.push_back((p?std::string(p->view().companion.name):"Stroll")+"  /  "+id.substr(0,8));
        }else if(status==HandoffStoreStatus::NeedsRecovery)labels.push_back("Interrupted stroll  /  "+id.substr(0,8));
        else continue;
        ids.push_back(std::move(id));
    }
    labels.push_back("Back");
    auto i=ui.menu("Resume a departure",ids.empty()?"There are no departures waiting to finish.":
        "Keep the emulator closed. Choose the same stroll you started earlier.",labels);
    if(i<0||std::size_t(i)>=ids.size())return;
    std::string error;
    auto departure=HostDeparture::reopen(paths,ids[i],error);
    if(!departure){ui.notice("Couldn't resume",joinError(error));return;}
    auto net=chooseInterface(ui);
    if(net)runDeparture(ui,*departure,*net);
}

void recoverLostWalker(Ui& ui,const DesktopHostPaths& paths,const fs::path& pref){
    std::vector<std::string> walks;
    std::vector<std::string> labels;
    std::error_code ec;
    for(fs::directory_iterator i(utf8Path(paths.transfers),ec),end;!ec&&i!=end&&walks.size()<128;i.increment(ec)){
        const auto id=shownPath(i->path().filename());
        if(id.size()!=32||id.find_first_not_of("0123456789abcdef")!=std::string::npos)continue;
        HandoffFileStore store(paths.transfers+"/"+id,PairSide::Sender);
        if(store.load()!=HandoffStoreStatus::Ready||!store.current()||store.current()->offer.walkId!=id)continue;
        std::string reason;
        if(!host::mayRecoverNativeWalk(*store.current(),paths.journal,paths.transfers+"/"+id+"-returns",reason))continue;
        auto session=parseWalkSession(store.current()->offer.document,reason);
        std::string name=session?std::string(session->view().companion.name):"Stroll";
        if(host::nativeRecoveryState(paths.journal,id)==host::NativeRecoveryState::Pending)name="Resume recovery: "+name;
        labels.push_back(name+"  /  "+id.substr(0,8));walks.push_back(id);
    }
    labels.push_back("Back");
    const auto choice=ui.menu("Recover Pokémon",walks.empty()?"No committed walks can be recovered. An already authorized return must be resumed.":
        "Choose the Pokémon to bring back without the other walker.",labels);
    if(choice<0||std::size_t(choice)>=walks.size())return;
    const auto& id=walks[choice];
    HandoffFileStore selected(paths.transfers+"/"+id,PairSide::Sender);
    if(selected.load()!=HandoffStoreStatus::Ready||!selected.current()||selected.current()->offer.walkId!=id){
        ui.notice("Recovery unavailable","The departure journal could not be reopened.");return;
    }
    const auto& walk=*selected.current();
    std::optional<HgssSelection> save;
    if(host::nativeRecoveryState(paths.journal,id)==host::NativeRecoveryState::None){
        save=chooseFile(ui,pref,"Choose the matching game save",nullptr);
        if(!save)return;
    }
    if(ui.menu("Recover without the walker?",
        "Close the game or emulator. The original Pokémon will return with no walk rewards. The old walk can no longer return.",
        {"Back up and recover Pokémon","Back"})!=0)return;
    std::string error;
    const auto result=host::recoverNativeWalk(walk,paths.journal,paths.transfers+"/"+id+"-returns",paths.backups,
        save?save->source():"",save?&save->snapshot():nullptr,error);
    const bool done=result==host::HgssPublication::Committed||result==host::HgssPublication::AlreadyCommitted;
    ui.notice(done?"Pokémon recovered":"Recovery did not finish",
        done?"The original Pokémon is back in its PC Box. No stroll rewards were applied.":joinError(error));
}
void backupBesideExecutable(DesktopHostPaths& paths){
    // Prefer an adjacent backup folder for a portable build. Installed apps
    // and mounted AppImages may not be writable; keep their verified backup
    // in the per-user app folder instead.
    fs::path base;
#if defined(__linux__)
    if(const auto* app=SDL_getenv("APPIMAGE");app&&*app){
        auto image=utf8Path(app);
        if(image.is_absolute()&&image.extension()==".AppImage")base=image.parent_path();
    }
#endif
    if(base.empty()){
        auto* p=SDL_GetBasePath();
        if(p)base=utf8Path(p);
        SDL_free(p);
    }
    if(base.empty()||!base.is_absolute())return;
    auto backup=base/"backup";
    std::error_code ec;
    fs::create_directory(backup,ec);
    if(ec||!fs::is_directory(fs::symlink_status(backup,ec))||ec)return;
    // Test writability with an exclusive empty directory; never truncate a
    // file or choose a remotely supplied path.
    auto token=newHandoffWalkId();if(!token)return;
    const auto probe=backup/(".openwalker-write-test-"+*token);
    if(fs::create_directory(probe,ec)&&!ec){
        fs::remove(probe,ec);
        if(!ec)paths.backups=backup.string();
    }
}

bool pushPad(Uint8 k){
    SDL_Event e{};e.type=SDL_CONTROLLERBUTTONDOWN;e.cbutton.button=k;
    return SDL_PushEvent(&e)==1;
}
bool smokeUi(Ui& ui,const char* sample){
    auto save=chooseFile(ui,{},"Send to walker",sample);
    if(!save)return false;
    unsigned page=1,cursor=0;
    // Navigate to the last box and last slot, using the same controller
    // events as the interactive picker, and confirm its displayed Pokemon.
    for(const auto k:{SDL_CONTROLLER_BUTTON_LEFTSHOULDER,SDL_CONTROLLER_BUTTON_DPAD_UP,
        SDL_CONTROLLER_BUTTON_DPAD_LEFT,SDL_CONTROLLER_BUTTON_A,SDL_CONTROLLER_BUTTON_A})
        if(!pushPad(static_cast<Uint8>(k)))return false;
    if(!choosePokemon(ui,*save,page,cursor)||page!=18||cursor!=29)return false;
    if(!pushPad(SDL_CONTROLLER_BUTTON_A)||!chooseCourse(ui,*save))return false;
    std::string error;
    auto p=save->reviewDeparture(error);
    if(!p||p->display.species!=25)return false;
    // Esc on the final confirmation must leave the write preparation
    // boundary untouched. No journal is even constructed in this smoke.
    return pushPad(SDL_CONTROLLER_BUTTON_B)&&ui.menu("Ready for a stroll?","Close the emulator before continuing.",
        {"Prepare backup and continue","Back"})==-1&&!ui.closed;
}
}

bool showSaveManager(SDL_Window*,SDL_Renderer* renderer,const std::string& preferredRoot,const char* smokeSave){
    Ui ui(renderer);
    try{
    if(smokeSave)return smokeUi(ui,smokeSave);
    if(preferredRoot.empty()){ui.notice("Save Manager","Can't locate your OpenWalker data folder.");return !ui.closed;}
    const fs::path root=utf8Path(preferredRoot)/"save-manager";
    std::error_code ec;
    fs::create_directories(root,ec);
    if(ec||!fs::is_directory(fs::symlink_status(root,ec))||ec){
        ui.notice("Save Manager","Can't create your OpenWalker data folder.");return !ui.closed;
    }
    HostLock lock(root);
    if(!lock.owned){
        ui.notice("Save Manager is busy","Close the other OpenWalker Save Manager. If the app crashed, see the recovery notes.");
        return !ui.closed;
    }
    std::string error;
    auto paths=DesktopHostPaths::create(root,error);
    if(!paths){ui.notice("Save Manager",joinError(error));return !ui.closed;}
    backupBesideExecutable(*paths);
    const auto pref=root/"last-save-folder";
    while(!ui.closed){
        const auto choice=ui.menu("Manage Game Saves","Send a Pokemon to a walker or bring its stroll results back. The game save stays here.",
            {"Send to walker","Receive from walker","Resume a departure","Resume an authorized return","Recover Pokémon","Back to walker"});
        if(choice<0||choice==5)break;
        if(choice==4){recoverLostWalker(ui,*paths,pref);continue;}
        if(choice==0){sendFromSave(ui,*paths,pref);continue;}
        if(choice==2){resumeDeparture(ui,*paths);continue;}
        std::optional<HgssSelection> target;
        if(choice==1){
            target=chooseFile(ui,pref,"Receive from walker",nullptr);
            if(!target)continue;
        }else if(ui.menu("Resume return","Close the emulator. This can finish or acknowledge a previously authorized return only.",
                        {"Continue","Back"})!=0)continue;
        auto net=chooseInterface(ui);
        if(net)runReturn(ui,*paths,std::move(target),*net);
    }
    return !ui.closed;
    }catch(const fs::filesystem_error&){
        if(smokeSave)return false;
        ui.notice("Save path unavailable","This file or folder could not be opened. Check its location and try again.");
        return !ui.closed;
    }
}
}
