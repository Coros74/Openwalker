#include "asset_import.hpp"
#include "asset_music.hpp"
#include <3ds.h>
#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#include <vector>

namespace pwx::platform {
namespace {
constexpr char root[]="sdmc:/";
constexpr unsigned maxScan=4096,maxRows=256,visibleRows=9;
struct Row {std::string name,lower;bool folder;};
std::string lowercase(std::string value) {
    for(auto& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    return value;
}
std::string display(std::string value,std::size_t max=37) {
    for(auto& c:value)if(static_cast<unsigned char>(c)<32||static_cast<unsigned char>(c)>126)c='?';
    if(value.size()>max)value=value.substr(0,max-3)+"...";
    return value;
}
void wrapped(std::string& frame,std::string message) {
    while(message.size()>38){
        auto end=message.rfind(' ',38);
        if(end==std::string::npos||!end)end=38;
        frame+=display(message.substr(0,end),38)+'\n';
        message.erase(0,end+(message[end]==' '?1:0));
    }
    frame+=display(message,38)+'\n';
}
class Browser {
public:
    Browser(std::string folder,NativeAssetStore& store):folder_(std::move(folder)),store_(store){}
    ImportExit run() {
        refresh();
        while(aptMainLoop()){
            hidScanInput();
            const auto keys=hidKeysDown();
            if(keys&KEY_START)return ImportExit::ExitApp;
            if(keys&KEY_B){
                if(applied_)return ImportExit::Applied;
                if(!pending_.empty()){pending_.clear();notice_.clear();}
                else if(folder_==root)return ImportExit::Back;
                else {const auto last=folder_.rfind('/');folder_.resize(last<=5?6:last);refresh();}
            }else if(keys&KEY_A){
                if(applied_)return ImportExit::Applied;
                if(!pending_.empty())install();
                else if(selected_<rows_.size()){
                    const auto& row=rows_[selected_];
                    auto path=join(row.name);
                    if(row.folder){folder_=std::move(path);refresh();}
                    else {pending_=std::move(path);notice_.clear();}
                }
            }else if(pending_.empty()&&!applied_){
                if((keys&KEY_DUP)&&selected_>0)--selected_;
                if((keys&KEY_DDOWN)&&selected_+1<rows_.size())++selected_;
                if(keys&KEY_X){folder_=root;refresh();}
                if(keys&KEY_Y)refresh();
            }
            draw();
            gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        }
        return ImportExit::ExitApp;
    }
private:
    std::string folder_,pending_,notice_,previous_;
    NativeAssetStore& store_;
    std::vector<Row> rows_;
    std::size_t selected_=0;
    bool applied_=false;
    std::string join(const std::string& name) const {
        return folder_+(folder_.back()=='/'?"":"/")+name;
    }
    void refresh(){
        selected_=0;rows_.clear();notice_.clear();
        auto* dir=opendir(folder_.c_str());
        if(!dir){notice_="Cannot open folder. Press X for SD root.";return;}
        unsigned scanned=0;
        while(scanned++<maxScan&&rows_.size()<maxRows){
            const auto* entry=readdir(dir);
            if(!entry)break;
            std::string name=entry->d_name;
            if(name.empty()||name=="."||name==".."||name.find_first_of("/\\:")!=std::string::npos)continue;
            auto path=join(name);
            if(path.size()>900)continue;
            struct stat info{};
            if(stat(path.c_str(),&info)!=0)continue;
            const auto isDir=S_ISDIR(info.st_mode);
            auto lower=lowercase(name);
            if(!isDir&&!(S_ISREG(info.st_mode)&&lower.size()>4&&lower.compare(lower.size()-4,4,".zip")==0))continue;
            rows_.push_back({std::move(name),std::move(lower),isDir});
        }
        closedir(dir);
        std::sort(rows_.begin(),rows_.end(),[](const Row& a,const Row& b){
            return a.folder!=b.folder?a.folder>b.folder:a.lower<b.lower;
        });
        if(scanned>=maxScan||rows_.size()>=maxRows)notice_="Folder listing is limited.";
        else if(rows_.empty())notice_="No folders or ZIPs here.";
    }
    void install(){
        consoleClear();std::printf("Validating asset ZIP...\n");
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        NativeAssetPack pack;
        std::string error;
        const auto path=store_.musicPath(),stage=path+".tmp";
        const auto hasAssets=[&]{return !pack.icons.empty()||!pack.sounds.empty()||!pack.sprites.empty()||!pack.routes.empty()||!pack.boxes.empty();};
        if(!readNativeAssetZip(pending_,pack,error,stage)||(hasAssets()&&!store_.install(pack,error))){
            std::remove(stage.c_str());
            notice_=error;pending_.clear();previous_.clear();return;
        }
        const bool music=pack.stagedMusic&&installPickerWave(stage,path);
        std::remove(stage.c_str());
        if(!hasAssets()&&!music){notice_="Could not save picker music to SD.";pending_.clear();return;}
        applied_=true;
        notice_="Imported:";
        const auto add=[&](const char* category){
            if(notice_.size()>9)notice_+=",";
            notice_+=" ";notice_+=category;
        };
        if(!pack.icons.empty())add("icons");
        if(!pack.sounds.empty())add("sounds");
        if(!pack.sprites.empty())add("Pokemon sprites");
        if(!pack.boxes.empty())add("color PC box icons");
        if(!pack.routes.empty())add("route backgrounds");
        if(music)add("picker music");
        notice_+=".";
        if(pack.ignoredMusic)notice_+=" Music skipped: use 16-bit PCM WAV.";
        if(pack.stagedMusic&&!music)notice_+=" Could not save picker music.";
        if(pack.ignoredArt)notice_+=" Host-only art data was skipped.";
        pending_.clear();
    }
    void draw(){
        std::string frame="OpenWalker / Import asset pack\n\n";
        if(applied_) {
            wrapped(frame,notice_);
            frame+="\nA/B: Return to walker\n";
        }else if(!pending_.empty()){
            frame+="Import this ZIP?\n"+display(pending_.substr(pending_.rfind('/')+1))+"\n\n"
                   "Updates walker appearance/audio.\nDoes not change your stroll.\n\nA: Import     B: Cancel\n";
        }else {
            frame+=display(folder_)+"\n\n";
            const auto first=selected_>=visibleRows?selected_-visibleRows+1:0;
            for(auto i=first;i<std::min(rows_.size(),first+visibleRows);++i){
                frame+=i==selected_?"> ":"  ";
                frame+=rows_[i].folder?"[+] ":"    ";
                frame+=display(rows_[i].name,31)+'\n';
            }
            frame+="\n";
            if(!notice_.empty())wrapped(frame,notice_);
            frame+="\nA: Open    B: Back\nX: SD root    Y: Reload\n";
        }
        if(frame!=previous_){consoleClear();std::printf("%s",frame.c_str());previous_=std::move(frame);}
    }
};
}
ImportExit runAssetImport(std::string folder,NativeAssetStore& store) {
    return Browser(std::move(folder),store).run();
}
}
