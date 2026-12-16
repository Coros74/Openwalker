#pragma once
#include "pwx/sound_theme.hpp"
#include "pwx/ui_theme.hpp"
#include <utility>

namespace pwx::platform {
struct NativeAssetPack {
    std::string icons, sounds, sprites, routes, boxes;
    bool ignoredArt=false, ignoredMusic=false, stagedMusic=false;
};
// Read bounded native components directly, never unpacking paths to disk.
// Sprite PNG and text frames are compiled to a validated indexed catalog.
bool readNativeAssetZip(const std::string& path,NativeAssetPack& pack,std::string& error,const std::string& waveStage={});

// Device-local appearance data, separate from the walk profile. Slots are
// alternated and validated after write; a truncated slot cannot shadow the
// previous valid version. Missing categories retain their prior documents.
class NativeAssetStore {
public:
    explicit NativeAssetStore(std::string base):base_(std::move(base)) {}
    std::string musicPath()const{return base_+".picker.wav";}
    bool load();
    bool install(const NativeAssetPack& pack,std::string& error);
    const NativeAssetPack& current()const noexcept{return active_;}
private:
    std::string base_;
    NativeAssetPack active_;
    std::uint32_t generation_=0;
    unsigned slot_=0;
};
}
