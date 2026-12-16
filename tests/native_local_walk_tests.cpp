#undef NDEBUG
#include "native_local.hpp"
#include "pwx/host/save_file.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace pwx;
using namespace pwx::platform;
int main(int argc,char** argv){
    assert(argc==4);
    const std::string root=argv[1], original=argv[2], save=root+"/Twilight"+argv[3];
    const std::string malformed=root+"/Twilight.sav12x";
    std::string error;
    auto initial=host::readHgssSaveFile(original,error);
    assert(initial);
    {std::ofstream out(save,std::ios::binary);out.write(reinterpret_cast<const char*>(initial->data()),initial->size());}
    LocalProfile idle;
    NativeLocal a(root);
    assert(a.read(error)&&!a.busy());
    {std::ofstream out(malformed,std::ios::binary);out.write(reinterpret_cast<const char*>(initial->data()),initial->size());}
    assert(!a.depart(malformed,*initial,{18,30},0,1337,80,idle,{},error));
    assert(!a.busy()&&host::readHgssSaveFile(malformed,error)==initial);
    const LocalWalkRules rules{true,true,true};
    if(!a.depart(save,*initial,{18,30},0,1337,81,idle,{},error,rules)){
        std::cerr<<error<<"\n";return 1;
    }
    assert(a.active());
    auto staged=host::readHgssSaveFile(save,error);
    assert(staged&&staged!=initial);
    NativeLocal b(root);
    assert(b.read(error)&&b.active());
    assert(b.resume(error));
    assert(host::readHgssSaveFile(save,error)==staged);
    auto session=b.session(error);
    assert(session&&session->view().walkingPokemon&&session->view().companion.species!=0);
    assert(session->view().noSleep&&session->localRules().uncappedXp&&session->localRules().walkingFriendship);
    // The same local enhancement document cannot enter the generic receiver path.
    assert(!parseWalkSession(session->document(),error));
    ProfileStore store(b.profilePath());
    LocalProfile profile;
    assert(store.load(profile)==LoadProfile::Loaded);
    WalkerGame walker(session->view());
    assert(walker.restore(profile.walker));
    walker.tick(120000,false);
    assert(walker.awake());
    walker.addSteps(1800);
    auto checkpoint=walker.checkpoint();
    assert(checkpoint);
    host::HgssRewards details;
    details.encounterSeed=1337;
    details.year=2026;details.month=12;details.day=15;
    assert(!b.previewReturn(*initial,*checkpoint,details,error));
    auto preview=b.previewReturn(*staged,*checkpoint,details,error);
    assert(preview&&preview->xpAdded&&preview->wattsAdded);
    assert(preview->xpAdded==1800);
    auto before=host::previewHgss(initial->data(),initial->size(),error);
    auto returned=host::previewHgss(preview->image.data(),preview->image.size(),error);
    assert(before&&returned);
    auto outcome=host::stageHgssDeparture(preview->image.data(),preview->image.size(),preview->companion,0,error);
    auto originalCompanion=host::stageHgssDeparture(initial->data(),initial->size(),{18,30},0,error);
    assert(outcome&&originalCompanion&&outcome->companion.friendship>originalCompanion->companion.friendship);
    assert(!b.finish(malformed,*staged,*checkpoint,details,error));
    assert(b.active()&&host::readHgssSaveFile(malformed,error)==initial);
    assert(b.finish(save,*staged,*checkpoint,details,error));
    assert(!b.busy());
    assert(host::readHgssSaveFile(save,error)==preview->image);
    assert(host::readHgssSaveFile(original,error)==initial);
    assert(b.read(error)&&!b.busy());
    assert(!b.finish(save,*staged,*checkpoint,details,error));
}
