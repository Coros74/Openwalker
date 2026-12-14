#include "local_profile.hpp"
#include "pwx/hgss/routes.hpp"
#include <string_view>
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if(argc!=3) return 1;
    pwx::platform::ProfileStore store(std::string(argv[1])+"/walker");
    pwx::platform::LocalProfile p;
    const std::string_view action=argv[2];
    if(action=="prepare-encounter"){
        if(store.load(p)!=pwx::platform::LoadProfile::Missing)return 1;
        auto entries=pwx::hgss::refreshingFieldEncounters(0);
        entries[2]=pwx::hgss::refreshingFieldPairs()[4]; // actual Pidgey record
        const auto document=pwx::makeDemoSessionJson("hgss","0",
            pwx::hgss::refreshingField(),entries,pwx::placeholderBackground(1));
        const auto base=std::string(argv[1])+"/walker";
        std::string error;
        auto session=pwx::platform::prepareSession(p,false,base.c_str(),nullptr,true,document,error);
        if(!session)return 1;
        p.walker.walk.addSteps(200);
        p.walker.rng=9;
        p.walker.captures[0]=2; // capture already in the user's profile
        return store.save(p)?0:1;
    }
    if(store.load(p)!=pwx::platform::LoadProfile::Loaded) return 1;
    if(action=="verify-encounter")
        return p.walker.walk.steps==200 && p.walker.walk.watts==0 &&
            p.walker.captures[0]==2 && p.walker.captures[1]==2 && p.walker.captures[2]==pwx::kEmptyCapture?0:1;
    auto steps=static_cast<unsigned>(std::strtoul(argv[2],nullptr,10));
    std::printf("Steps: %u; Watts: %u\n",p.walker.walk.steps,p.walker.walk.watts);
    return p.walker.walk.steps==steps && p.walker.walk.watts==steps/20 &&
           p.systemSteps==(steps==40?6u:5020u)?0:1;
}
