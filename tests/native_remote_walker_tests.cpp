// Compile the real native adapter against a minimal keycode shim. Only the
// foreground UI is mocked; this exercises its actual persistence helpers.
#include "../platforms/3ds/native_remote_walker.cpp"
#include <fstream>
#include <cstdlib>
#include <iostream>
#include <filesystem>
using namespace pwx;
using namespace pwx::platform;
using namespace pwx::transport;
namespace pwx::platform {
bool runNativeWireless(ReceivePurpose,PairSide,const NativeWirelessFactory&,std::string){std::abort();}
}
void check(bool yes,const char* what){if(!yes){std::cerr<<what<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    check(argc==2,"fixture path required");
    auto temporary=(std::filesystem::temp_directory_path()/"openwalker-native-XXXXXX").string();
    auto* created=mkdtemp(temporary.data());
    check(created!=nullptr,"create distinctive temporary fixture directory");
    const std::string root=created;
    struct Cleanup {
        std::string directory;
        ~Cleanup(){std::error_code e;std::filesystem::remove_all(directory,e);}
    } cleanup{root};
    std::string e;
    std::ifstream file(argv[1]);
    std::string doc((std::istreambuf_iterator<char>(file)),{});
    auto end=doc.rfind('}');check(end!=std::string::npos,"read session fixture");
    doc.insert(end,",\"transfer\":{\"schema\":1,\"walk_id\":\"0123456789abcdef0123456789abcdef\","
        "\"departure_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}");
    HandoffFileStore store(chain(root),PairSide::Receiver);
    check(load(store,e),"load journal");
    LocalProfile idle;idle.systemSteps=100;
    StrollHandoff host(PairSide::Sender,[](const auto&){return true;});
    StrollHandoff device(PairSide::Receiver,[&](const HandoffRecord& r){
        return (r.phase!=HandoffPhase::WalkerActive||prepareProfile(root,r,idle))&&store.save(r);
    });
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Idle,"initial idle");
    check(host.startHost(doc),"offer");
    const auto prepared=device.prepareWalker(*host.offer());
    check(prepared&&host.acceptPrepared(*prepared),"receive prepared");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Prepared,"restart prepared");
    check(!openNativeRemoteWalker(root,e),"prepared not playable");
    check(host.authorizeCommit()&&host.commit([](auto&,auto&){return true;}),"commit");
    const auto ack=device.applyDecision(*host.decision());
    check(ack&&host.acceptAcknowledgment(*ack),"acknowledged");
    auto session=openNativeRemoteWalker(root,e);
    check(session&&session->profile.systemSteps==100,"restart active, step baseline retained");
    session->profile.walker.walk.totalSteps=10;session->profile.walker.walk.watts=1;
    check(session->store->save(session->profile),"save checkpoint");
    check(prepareProfile(root,*device.record(),idle),"activation profile replay");
    auto resumed=openNativeRemoteWalker(root,e);
    check(resumed&&resumed->profile.walker.walk.totalSteps==10,"replay did not reset checkpoint");
    const auto returnOffer=makeReturnOffer(*device.record(),ReturnResults{10,1,{},{},{}});
    check(returnOffer.has_value(),"return offer");
    check(persist(folder(root,returnOffer->walkId)+"/return.offer",*encodeReturn(*returnOffer)),"frozen persisted");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Frozen,"restart frozen");
    auto frozen=interval(root,*device.record(),e);
    check(frozen&&frozen->offer&&frozen->offer->proof==returnOffer->proof,"exact freeze replay");
    const auto receipt=makeReturnReceipt(*host.record(),*returnOffer,[](auto&){return true;});
    check(receipt.has_value(),"matching receipt constructed");
    auto bad=*receipt;bad.proof[0]^=1;
    check(!completeReturn(root,*device.record(),*returnOffer,bad,e),"bad receipt doesn't activate empty interval");
    check(completeReturn(root,*device.record(),*returnOffer,*receipt,e),"verified receipt activates empty interval");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Registered,"restart registered empty");
    auto empty=openNativeRemoteWalker(root,e);
    check(empty&&!empty->session->transfer()&&!empty->session->view().walkingPokemon&&
        empty->session->view().trainerName=="ISAAC"&&empty->profile.systemSteps==100&&
        cleanEmptyInterval(*empty->session,empty->profile),"retained trainer, art and baseline after return");
    check(suspendNativeRemoteRegistration(root,e),"clean registration retained in fallback for new receive");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Registered,"cancelled/no new receive retains registration");
    empty=openNativeRemoteWalker(root,e);
    WalkerGame walker(empty->session->view());check(walker.restore(empty->profile.walker),"restore registered empty");
    walker.addSteps(200);empty->profile.walker=*walker.checkpoint();
    check(empty->store->save(empty->profile),"persist actual empty stroll");
    check(!suspendNativeRemoteRegistration(root,e),"pending rewards prevent replacement");
    auto current=interval(root,*device.record(),e);
    check(current&&current->sequence==1&&!current->offer,"new interval identity");
    auto result=checkpointOffer(root,*device.record(),*current,*empty,e);
    check(result&&result->results.steps==200&&!result->results.joined,"no-join return uses only new steps");
    ReturnFileHistory history(returnDirectory(root,*device.record()),PairSide::Receiver);
    check(history.remember(*device.record(),*result,e),"freeze registered result");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::RegisteredFrozen,"registered result frozen across restart");
    const auto emptyReceipt=makeEmptyReturnReceipt(*host.record(),*receipt,*result,[](auto&){return true;});
    check(emptyReceipt.has_value(),"second receipt constructed");
    // Simulate receipt recorded immediately before a power loss. Startup
    // reconstructs the successor without exposing old rewards twice.
    check(history.remember(*device.record(),*emptyReceipt,e),"store receipt but interrupt before successor");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Registered,"startup recovers unfinished successor");
    auto next=openNativeRemoteWalker(root,e);
    check(next&&next->profile.walker.walk.totalSteps==0&&cleanEmptyInterval(*next->session,next->profile),"receipt consumed exactly once");
    WalkerGame joined(next->session->view());check(joined.restore(next->profile.walker),"restore second empty interval");
    joined.addSteps(300);
    for(unsigned seed=0;;++seed){WalkerRandom random(seed);if(random.next()%100<40){joined.seedRandom(seed);break;}}
    joined.tick(kWakeDisplayMs);joined.tick(kWakeHoldMs,true);
    check(joined.socialOffer()==SocialEvent::Join,"wild joins retained last route");
    joined.press(Button::Confirm);next->profile.walker=*joined.checkpoint();
    check(next->store->save(next->profile),"joined companion persisted");
    auto reopened=openNativeRemoteWalker(root,e);
    check(reopened&&reopened->profile.walker.companion.generated&&reopened->profile.walker.walkingPokemon,
        "wild companion survives restart");
    current=interval(root,*device.record(),e);
    auto joinedOffer=checkpointOffer(root,*device.record(),*current,*reopened,e);
    check(joinedOffer&&joinedOffer->results.joined&&joinedOffer->results.steps==300,"wild companion distinct from catches");
    check(history.remember(*device.record(),*joinedOffer,e),"freeze joined companion");
    const auto joinedReceipt=makeEmptyReturnReceipt(*host.record(),*emptyReceipt,*joinedOffer,[](auto&){return true;});
    check(joinedReceipt&&completeReturn(root,*device.record(),*joinedOffer,*joinedReceipt,e),"joined companion returned");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Registered,"registered again after wild return");
    auto clean=openNativeRemoteWalker(root,e);
    check(clean&&cleanEmptyInterval(*clean->session,clean->profile),"clean after joined return");
    check(retireNativeRemoteFallback(root,e)&&inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Idle,
        "only a clean superseded registration can be archived");
    std::cout<<"Native wireless walker preparation, frozen receipts, registered empty lifecycle and recovery passed.\n";
}
