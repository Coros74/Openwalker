#include "asset_pack.hpp"
#include "asset_art.hpp"
#include "asset_music.hpp"
#include <iostream>
#include <string_view>
int main(int argc,char** argv){
    if(argc<2)return 2;
    const std::string_view command=argv[1];
    if(command=="template"){
        std::cout<<pwx::defaultUiThemeJson();return 0;
    }
    if(argc<3)return 2;
    pwx::platform::NativeAssetStore store(argv[2]);
    store.load();
    if(command=="inspect"){
        std::cout<<!store.current().icons.empty()<<" "<<!store.current().sounds.empty()
                 <<" "<<store.current().icons.size()<<" "<<store.current().sounds.size()<<'\n';
        return 0;
    }
    if(command=="art"){
        pwx::platform::NativeWalkArt art;
        pwx::Encounter companion{1,"Test",5};companion.form=1;
        const auto& assets=store.current();
        art.load(assets.sprites,assets.routes,1,companion,{});
        const auto selected=art.selected();
        const auto p=[](pwx::SpriteView view){
            return view.valid()?static_cast<int>(view.pixels[0]):-1;
        };
        std::cout<<p(selected.companion.large[0])<<' '<<p(selected.companion.large[1])<<' '
                 <<p(selected.companion.small[0])<<' '<<p(art.route())<<'\n';
        return 0;
    }
    if(command=="box"){
        pwx::Encounter companion{1,"Test",5};companion.form=1;
        pwx::platform::BoxPreviewPixels pixels{};
        for(unsigned n=0;n<2;++n){
            const bool found=pwx::platform::readNativeBoxIcon(store.current().boxes,companion,pixels,n);
            std::cout<<(found?static_cast<int>(pixels[0]):-1)<<" ";
        }
        std::cout<<'\n';return 0;
    }
    if(command=="install-music"&&argc==4){
        pwx::platform::NativeAssetPack pack;
        std::string error;
        const auto target=store.musicPath(),stage=target+".tmp";
        const auto hasAssets=[&]{return !pack.icons.empty()||!pack.sounds.empty()||
            !pack.sprites.empty()||!pack.routes.empty()||!pack.boxes.empty();};
        const bool ok=pwx::platform::readNativeAssetZip(argv[3],pack,error,stage)&&
            (!hasAssets()||store.install(pack,error))&&pack.stagedMusic&&
            pwx::platform::installPickerWave(stage,target);
        std::remove(stage.c_str());
        if(!ok){std::cerr<<error<<'\n';return 1;}
        auto* wave=std::fopen(target.c_str(),"rb");
        pwx::platform::WaveInfo info;
        const auto verified=pwx::platform::inspectPickerWave(wave,info);
        if(wave)std::fclose(wave);
        if(!verified)return 1;
        std::cout<<info.channels<<' '<<info.rate<<' '<<info.begin<<' '<<info.end<<'\n';
        return 0;
    }
    if(command!="install"||argc!=4)return 2;
    pwx::platform::NativeAssetPack pack;
    std::string error;
    if(!pwx::platform::readNativeAssetZip(argv[3],pack,error)||!store.install(pack,error)){
        std::cerr<<error<<'\n';return 1;
    }
    std::cout<<!pack.icons.empty()<<" "<<!pack.sounds.empty()<<" "<<pack.ignoredArt<<" "<<pack.ignoredMusic<<'\n';
}
