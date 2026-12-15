#include "asset_pack.hpp"
#include "asset_art.hpp"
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
    if(command!="install"||argc!=4)return 2;
    pwx::platform::NativeAssetPack pack;
    std::string error;
    if(!pwx::platform::readNativeAssetZip(argv[3],pack,error)||!store.install(pack,error)){
        std::cerr<<error<<'\n';return 1;
    }
    std::cout<<!pack.icons.empty()<<" "<<!pack.sounds.empty()<<" "<<pack.ignoredArt<<" "<<pack.ignoredMusic<<'\n';
}
