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
bool runNativeWireless(ReceivePurpose,PairSide,const NativeWirelessFactory&){std::abort();}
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
    session->profile.walker.walk.totalSteps=10;
    check(session->store->save(session->profile),"save checkpoint");
    check(prepareProfile(root,*device.record(),idle),"activation profile replay");
    auto resumed=openNativeRemoteWalker(root,e);
    check(resumed&&resumed->profile.walker.walk.totalSteps==10,"replay did not reset checkpoint");
    const auto returnOffer=makeReturnOffer(*device.record(),ReturnResults{10,1,{},{},{}});
    check(returnOffer.has_value(),"return offer");
    check(persist(folder(root,returnOffer->walkId)+"/return.offer",*encodeReturn(*returnOffer)),"frozen persisted");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Frozen,"restart frozen");
    auto frozen=frozenOffer(root,*device.record());
    check(frozen&&frozen->proof==returnOffer->proof,"exact freeze replay");
    const auto receipt=makeReturnReceipt(*host.record(),*returnOffer,[](auto&){return true;});
    check(receipt.has_value(),"matching receipt constructed");
    auto bad=*receipt;bad.proof[0]^=1;
    check(!retire(root,*device.record(),*returnOffer,bad),"bad receipt doesn't retire");
    check(retire(root,*device.record(),*returnOffer,*receipt),"verified receipt retires");
    check(inspectNativeRemoteWalker(root,e)==RemoteWalkerState::Idle,"restart retired");
    std::cout<<"Native wireless walker preparation, replay, freeze and receipt retirement passed.\n";
}
