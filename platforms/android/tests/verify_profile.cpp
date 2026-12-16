#include "local_profile.hpp"
#include "pwx/walker.hpp"
#include "pwx/hgss/routes.hpp"
#include <string_view>
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if(argc!=3) return 1;
    const auto base=std::string(argv[1])+"/walker";
    const std::string_view action=argv[2];
    pwx::platform::ProfileStore store(action=="verify-idle"?base+".idle":base);
    pwx::platform::LocalProfile p;
    if(action=="prepare-legacy"){
        if(store.load(p)!=pwx::platform::LoadProfile::Missing)return 1;
        const auto* course=pwx::hgss::course(p.courseId);
        if(!course)return 1;
        const auto document=pwx::makeDemoSessionJson("hgss",std::to_string(course->id),course->route(),
            pwx::hgss::selectEncounters(*course,p.seed,p.type1,p.type2),pwx::placeholderBackground(course->backgroundId));
        std::string error;
        auto session=pwx::platform::prepareSession(p,false,base.c_str(),nullptr,true,document,error);
        if(!session)return 1;
        pwx::WalkerGame game(session->view());
        if(!game.checkpoint())return 1;
        p.walker=*game.checkpoint();
        p.sessionFingerprint=0; // retained prototype profile before the cache fingerprint was recorded
        p.walker.walk.addSteps(200);p.walker.settings.volume=1;
        return store.save(p)?0:1;
    }
    if(action!="verify-idle"||store.load(p)!=pwx::platform::LoadProfile::Loaded)return 1;
    return !p.walker.walkingPokemon&&!p.sessionFingerprint&&!p.systemSteps&&
        p.walker.walk.steps==0&&p.walker.walk.watts==0?0:1;
}
