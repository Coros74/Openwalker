#include "local_profile.hpp"
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if(argc!=3) return 1;
    pwx::platform::ProfileStore store(std::string(argv[1])+"/walker");
    pwx::platform::LocalProfile p;
    if(store.load(p)!=pwx::platform::LoadProfile::Loaded) return 1;
    auto steps=static_cast<unsigned>(std::strtoul(argv[2],nullptr,10));
    std::printf("Steps: %u; Watts: %u\n",p.walker.walk.steps,p.walker.walk.watts);
    return p.walker.walk.steps==steps && p.walker.walk.watts==steps/20 &&
           p.systemSteps==(steps==40?6u:5020u)?0:1;
}
