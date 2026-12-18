#undef NDEBUG
#include "native_local.hpp"
#include "pwx/host/save_file.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace pwx;
using namespace pwx::platform;
int main(int argc,char** argv){
    assert(argc==5);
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
    assert(b.busy()&&b.registered()&&b.cleanRegistered());
    assert(host::readHgssSaveFile(save,error)==preview->image);
    assert(host::readHgssSaveFile(original,error)==initial);
    assert(b.read(error)&&b.registered()&&b.cleanRegistered());
    assert(!b.finish(save,*staged,*checkpoint,details,error));
    auto empty=b.session(error);assert(empty&&!empty->view().walkingPokemon&&empty->view().noSleep);
    assert(b.suspendRegistration(error)); // cancelled replacement must not orphan the route
    assert(b.read(error)&&b.fallbackRegistration()&&b.cleanRegistered());
    ProfileStore emptyStore(b.profilePath());LocalProfile e;
    assert(emptyStore.load(e)==LoadProfile::Loaded);
    WalkerGame emptyWalker(empty->view());assert(emptyWalker.restore(e.walker));
    emptyWalker.addSteps(200);
    auto ecp=emptyWalker.checkpoint();assert(ecp);
    e.walker=*ecp;assert(emptyStore.save(e));
    assert(!b.cleanRegistered()&&!b.suspendRegistration(error));
    auto emptyPreview=b.previewReturn(preview->image,*ecp,details,error);
    assert(emptyPreview&&emptyPreview->xpAdded==0&&emptyPreview->captures.empty());
    assert(!b.finish(save,preview->image,*ecp,details,error,[](host::HgssWriteBoundary boundary){
        return boundary!=host::HgssWriteBoundary::ImageFlushed;
    }));
    assert(b.returning()&&b.read(error)&&b.returning()&&!b.cleanRegistered());
    assert(b.resume(error));
    assert(b.read(error)&&b.registered()&&b.cleanRegistered());
    assert(host::readHgssSaveFile(save,error)==emptyPreview->image);
    auto next=b.session(error);
    ProfileStore nextStore(b.profilePath());LocalProfile n;
    assert(next&&next->view().noSleep&&nextStore.load(n)==LoadProfile::Loaded);
    WalkerGame joining(next->view());assert(joining.restore(n.walker));
    joining.addSteps(300);
    for(unsigned seed=0;;++seed){WalkerRandom random(seed);if(random.next()%100<40){joining.seedRandom(seed);break;}}
    joining.resumeNoSleep(kWakeDisplayMs);
    assert(joining.socialOffer()==SocialEvent::Join);
    joining.press(Button::Confirm);
    auto jcp=joining.checkpoint();assert(jcp&&jcp->companion.generated);
    auto joinedPreview=b.previewReturn(emptyPreview->image,*jcp,details,error);
    assert(joinedPreview&&joinedPreview->captures.size()==1&&joinedPreview->xpAdded==0);
    assert(b.finish(save,emptyPreview->image,*jcp,details,error));
    assert(b.read(error)&&b.cleanRegistered());
    assert(host::readHgssSaveFile(save,error)==joinedPreview->image);
    // A clean registered walker may receive another local companion. The
    // superseded registration is archived only after successful departure.
    ProfileStore cleanStore(b.profilePath());LocalProfile clean;
    assert(cleanStore.load(clean)==LoadProfile::Loaded);
    assert(b.depart(save,joinedPreview->image,preview->companion,0,2000,82,clean,{},error));
    assert(b.active()&&!b.registered());
    auto fresh=b.session(error);ProfileStore freshStore(b.profilePath());LocalProfile f;
    assert(fresh&&fresh->view().walkingPokemon&&freshStore.load(f)==LoadProfile::Loaded);
    WalkerGame second(fresh->view());assert(second.restore(f.walker));
    second.addSteps(40);details.encounterSeed=2000;
    auto current=host::readHgssSaveFile(save,error);assert(current);
    auto scp=second.checkpoint();assert(scp&&b.finish(save,*current,*scp,details,error));
    assert(b.read(error)&&b.cleanRegistered());
    const auto idleSession=b.session(error);assert(idleSession);
    ProfileStore idleStore(b.profilePath());LocalProfile idleAgain;assert(idleStore.load(idleAgain)==LoadProfile::Loaded);
    WalkerGame pending(idleSession->view());assert(pending.restore(idleAgain.walker));pending.addSteps(200);
    auto pendingCheckpoint=pending.checkpoint();assert(pendingCheckpoint);idleAgain.walker=*pendingCheckpoint;
    assert(idleStore.save(idleAgain));
    auto other=host::readHgssSaveFile(argv[4],error);assert(other);
    auto same=host::readHgssSaveFile(save,error);assert(same);
    assert(b.reviewReplacement(*other,{18,30},0,error)==LocalReplacement::Discard);
    assert(!b.depart(argv[4],*other,{18,30},0,3000,83,idleAgain,{},error));
    assert(b.replaceableRegistration()&&!b.cleanRegistered());
    assert(host::readHgssSaveFile(argv[4],error)==other);
    assert(b.reviewReplacement(*same,preview->companion,0,error)==LocalReplacement::Carry);
    assert(b.depart(save,*same,preview->companion,0,3000,84,idleAgain,{},error));
    NativeLocal resumed(root);assert(resumed.read(error)&&!resumed.registered());
    auto occupied=resumed.session(error);assert(occupied);
    LocalProfile o;ProfileStore occupiedStore(resumed.profilePath());assert(occupiedStore.load(o)==LoadProfile::Loaded);
    WalkerGame third(occupied->view());assert(third.restore(o.walker));
    assert(third.walkState().totalSteps==0&&third.walkState().watts==0);
    third.addSteps(60);
    auto tcp=third.checkpoint();assert(tcp);
    details.encounterSeed=3000;current=host::readHgssSaveFile(save,error);assert(current);
    auto combined=resumed.previewReturn(*current,*tcp,details,error);
    assert(combined&&combined->wattsAdded==13&&combined->xpAdded==60);
    assert(!resumed.finish(save,*current,*tcp,details,error,[](auto boundary){
        return boundary!=host::HgssWriteBoundary::ImageFlushed;
    }));
    assert(resumed.read(error)&&resumed.returning()&&resumed.resume(error));
    assert(resumed.read(error)&&resumed.cleanRegistered());
    assert(host::readHgssSaveFile(save,error)==std::optional<std::vector<std::uint8_t>>(combined->image));
    // Explicit switch discards only on successful activation.
    auto againEmpty=resumed.session(error);assert(againEmpty);
    LocalProfile e2;ProfileStore e2Store(resumed.profilePath());assert(e2Store.load(e2)==LoadProfile::Loaded);
    WalkerGame undesired(againEmpty->view());assert(undesired.restore(e2.walker));undesired.addSteps(40);
    auto cp=undesired.checkpoint();assert(cp);e2.walker=*cp;assert(e2Store.save(e2));
    assert(!resumed.depart(argv[4],*same,{18,30},0,4000,85,e2,{},error,{},true));
    assert(resumed.replaceableRegistration()&&!resumed.cleanRegistered());
    assert(resumed.depart(argv[4],*other,{18,30},0,4000,86,e2,{},error,{},true));
    assert(resumed.read(error)&&resumed.active()&&!resumed.registered());
    assert(host::readHgssSaveFile(original,error)==initial);
}
