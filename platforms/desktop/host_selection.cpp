#include "host_selection.hpp"
#include "../common/hgss_save_name.hpp"
#include "pwx/host/save_file.hpp"
#include <algorithm>

namespace pwx::desktop {
namespace fs=std::filesystem;
namespace {
std::optional<fs::path> safeDirectory(const fs::path& dir,std::string& error) {
    std::error_code ec;
    auto path=fs::absolute(dir,ec);
    if(ec||dir.empty()){error="No writable OpenWalker data folder.";return {};}
    fs::create_directories(path,ec);
    if(ec||!fs::is_directory(fs::symlink_status(path,ec))||ec){
        error="Cannot create the OpenWalker data folder.";return {};
    }
    return path;
}
}
std::optional<DesktopHostPaths> DesktopHostPaths::create(const fs::path& root,std::string& error){
    error.clear();
    auto paths=safeDirectory(root,error);
    if(!paths)return {};
    auto transfers=safeDirectory(*paths/"remote-host",error);
    auto journal=safeDirectory(*paths/"remote-journal",error);
    auto backups=safeDirectory(*paths/"backup",error);
    if(!transfers||!journal||!backups)return {};
    return DesktopHostPaths{transfers->string(),journal->string(),backups->string()};
}
std::optional<HgssSelection> HgssSelection::open(const fs::path& path,std::string& error){
    error.clear();
    if(!platform::nativeSaveSlot(path.filename().string())){
        error="Choose a HeartGold or SoulSilver .sav or numbered .sav file.";return {};
    }
    std::error_code ec;
    auto absolute=fs::absolute(path,ec);
    if(ec||!fs::is_regular_file(fs::symlink_status(absolute,ec))||ec){
        error="Choose a regular save file, not a folder or shortcut.";return {};
    }
    const auto resolved=fs::canonical(absolute,ec);
    if(ec){error="Cannot resolve that save file.";return {};}
    auto source=resolved.string();
    auto bytes=host::readHgssSaveFile(source,error);if(!bytes)return {};
    auto preview=host::previewHgss(bytes->data(),bytes->size(),error);if(!preview)return {};
    HgssSelection state;
    state.source_=std::move(source);state.filename_=path.filename().string();
    state.preview_=std::move(*preview);state.bytes_=std::move(*bytes);
    return state;
}
const host::BoxedPokemon* HgssSelection::choosePokemon(host::BoxSlot slot,std::string& error){
    error.clear();selected_.reset();
    if(preview_.nativeCompanionPresent||preview_.nativeState>1){
        error="A Pokemon is already away from this save. Return or recover that stroll first.";return nullptr;
    }
    auto i=std::find_if(preview_.pokemon.begin(),preview_.pokemon.end(),[&](const auto& m){
        return m.position.box==slot.box&&m.position.slot==slot.slot;
    });
    if(i==preview_.pokemon.end()||i->egg){error="Choose a Pokemon from the PC Box, not an egg or empty slot.";return nullptr;}
    selected_=slot;return &*i;
}
const host::RoutePreview* HgssSelection::chooseRoute(unsigned id,std::string& error){
    error.clear();route_.reset();
    if(std::find(preview_.unlockedRoutes.begin(),preview_.unlockedRoutes.end(),id)==preview_.unlockedRoutes.end()){
        error="This route has not been unlocked on this save.";return nullptr;
    }
    auto i=std::find_if(preview_.routes.begin(),preview_.routes.end(),[&](const auto& r){return r.id==id;});
    if(i==preview_.routes.end()){error="This route is not available.";return nullptr;}
    route_=id;return &*i;
}
std::optional<host::HgssCompanion> HgssSelection::reviewDeparture(std::string& error) const{
    error.clear();
    if(!selected_||!route_){error="Choose a Pokemon and route first.";return {};}
    auto departure=host::stageHgssDeparture(bytes_.data(),bytes_.size(),*selected_,*route_,error);
    if(!departure)return {};
    return std::move(departure->companion);
}
std::optional<host::NativeDeparture> HgssSelection::prepareApprovedDeparture(const DesktopHostPaths& paths,
    host::NativeDepartureOptions options,std::string& error) const{
    if(!selected_||!route_){error="Choose a Pokemon and route first.";return {};}
    options.selected=*selected_;options.course=*route_;
    return host::prepareNativeDeparture(source_,paths.journal,paths.backups,bytes_,options,error);
}
std::optional<host::NativeReturnReview> HgssSelection::reviewReturn(const DesktopHostPaths& paths,
    const transport::HandoffRecord& record,const transport::ReturnMessage& offer,
    const transport::ReturnMessage* previous,host::NativeReturnDate date,std::string& error) const{
    return previous?host::reviewNativeEmptyReturn(record,*previous,offer,paths.journal,source_,bytes_,date,error):
        host::reviewNativeReturn(record,offer,paths.journal,source_,bytes_,date,error);
}
}
