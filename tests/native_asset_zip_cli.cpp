#include "asset_pack.hpp"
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
    if(command!="install"||argc!=4)return 2;
    pwx::platform::NativeAssetPack pack;
    std::string error;
    if(!pwx::platform::readNativeAssetZip(argv[3],pack,error)||!store.install(pack,error)){
        std::cerr<<error<<'\n';return 1;
    }
    std::cout<<!pack.icons.empty()<<" "<<!pack.sounds.empty()<<" "<<pack.ignoredArt<<" "<<pack.ignoredMusic<<'\n';
}
