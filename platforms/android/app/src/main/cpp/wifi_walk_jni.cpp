#include <jni.h>
#include "wifi_walk_store.hpp"
#include "ble_stream.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/transport/departure_exchange.hpp"
#include "pwx/transport/stroll_return.hpp"
#include "local_profile.hpp"
#include "local_registration.hpp"
#include <cstdint>

using namespace pwx;
using namespace pwx::transport;
namespace {
using ow::wifi::Saved;
using ow::wifi::State;
using ow::wifi::Bytes;
std::string string(JNIEnv* env,jstring value){
    if(!value)return {};
    const auto* chars=env->GetStringUTFChars(value,nullptr);
    if(!chars)return {};
    std::string out(chars);
    env->ReleaseStringUTFChars(value,chars);return out;
}
struct Flow {
    std::string root,document,error,summary;
    const bool returning;
    ConnectionPilot pilot;
    HandoffFileStore store;
    StrollHandoff handoff;
    std::unique_ptr<DepartureExchange> departure;
    std::unique_ptr<ReturnChannel> returningChannel;
    std::optional<ReturnMessage> frozen;
    bool retrying=false;
    unsigned phase=0; // 10 exchanging, 11 review, 12 complete, 13 cancelled
    std::uint64_t sentAt=0;
    Flow(std::string path,bool send,std::string result):
        root(std::move(path)),document(std::move(result)),returning(send),
        pilot(send?ReceivePurpose::Return:ReceivePurpose::Walk),
        store(ow::wifi::live(root),PairSide::Receiver),
        handoff(PairSide::Receiver,[this](const HandoffRecord& r){
            std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
            if(platform::profileFilePresent(root+"/active-local-walk"))return false;
            const auto p=ow::wifi::folder(root,r.offer.walkId);
            if(p.empty()||!ow::wifi::persistSession(root,r))return false;
            std::string error;
            if(r.phase==HandoffPhase::WalkerPrepared){
                const auto cancelled=ow::wifi::read(p+"/cancelled",1,error);
                if(cancelled||!error.empty())return false;
                // Preserve all prior cancelled IDs after archiving this live
                // chain, not just the ID of the finally returned Pokémon.
                if(store.current()&&store.current()->phase==HandoffPhase::WalkerCancelled&&
                   store.current()->offer.walkId!=r.offer.walkId&&
                   !ow::wifi::writeOnce(ow::wifi::folder(root,store.current()->offer.walkId)+"/cancelled",Bytes{1}))
                    return false;
            }
            if(r.phase==HandoffPhase::WalkerActive&&!ow::wifi::prepareActivation(root,r,error))return false;
            return store.save(r);
        }){}
    void fail(std::string why){error=std::move(why);phase=9;}
    bool loadReturn(const Saved& saved){
        retrying=saved.offer.has_value();
        std::string error;
        frozen=saved.offer?saved.offer:ow::wifi::checkpointOffer(root,saved,error);
        if(!frozen){fail(error.empty()?"No settled walk result.":error);return false;}
        return true;
    }
    bool prepare(){
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        if(platform::profileFilePresent(root+"/active-local-walk")){
            fail("Return your local Pokémon before using wireless transfers.");return false;
        }
        auto saved=ow::wifi::inspect(root,true);
        if(saved.state==State::Error||saved.state==State::Recovery){fail(saved.error);return false;}
        if(returning){
            if(saved.state!=State::Active&&saved.state!=State::Frozen&&
               saved.state!=State::Registered&&saved.state!=State::RegisteredFrozen){
                fail("There is no wireless walk to return.");return false;
            }
            if(!loadReturn(saved)||!handoff.restore(*saved.record))return false;
            return true;
        }
        if(!ow::local::clean(root,error)&&!ow::local::replaceableResult(root,error)){
            fail("Return the local Pokemon or recover an unfinished transfer first.");return false;
        }
        if(saved.state==State::Registered){
            if(!ow::wifi::suspendRegistration(root,error,true)){fail(error);return false;}
        }else if(saved.state==State::Frozen||saved.state==State::RegisteredFrozen||saved.state==State::Active){
            fail("Finish the current return before receiving another Pokémon.");return false;
        }
        auto loaded=store.load();
        if(loaded!=HandoffStoreStatus::Ready&&loaded!=HandoffStoreStatus::Empty){
            fail(store.error());return false;
        }
        if(store.current()&&!handoff.restore(*store.current())){
            fail("Unable to restore the wireless handoff.");return false;
        }
        return true;
    }
    bool start(std::uint32_t ip,std::uint32_t mask,std::uint32_t broadcast,std::uint64_t now){
        if(!prepare())return false;
        return returning?pilot.startBrowse(ip,mask,now):pilot.startReceive(ip,mask,broadcast,"OpenWalker Android",now);
    }
    bool startBle(JNIEnv* env,jobject adapter,std::uint64_t now){
        if(!prepare())return false;
        return pilot.startConnected(std::make_unique<ow::ble::Stream>(env,adapter),
            returning?PairSide::Sender:PairSide::Receiver,now);
    }
    void approve(std::uint64_t now){
        if(phase==static_cast<unsigned>(PilotState::Confirm)){pilot.approve(now);return;}
        if(phase!=11&&phase!=18)return;
        if(!returning){
            std::string issue;
            auto next=departure?departure->offeredSession(issue):nullptr;
            {
                std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
                if(!next||!ow::wifi::approveIncoming(root,*next,phase==18,issue)){
                    fail(issue.empty()?"Could not protect the previous walk rewards.":issue);return;
                }
            }
            if(!departure->acceptOffer(now)){
                fail("Could not safely prepare this Pokémon. Open Receive again to reconnect.");return;
            }
        }else{
            if(!handoff.record()||!returningChannel){fail("Return session is not ready.");return;}
            const auto& record=*handoff.record();
            {
                std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
                const auto current=ow::wifi::inspect(root,true);
                std::string error;
                auto exact=current.offer?current.offer:ow::wifi::checkpointOffer(root,current,error);
                ReturnFileHistory history(ow::wifi::returnDirectory(root,record),PairSide::Receiver);
                if(!exact||!frozen||encodeReturn(*exact)!=encodeReturn(*frozen)||
                    !history.remember(record,*frozen,error)){
                    fail("Could not freeze the exact return journal. Nothing was sent.");return;
                }
            }
            // From this point the walk is frozen even if the socket closes.
            if(!returningChannel->queue(*frozen,now)){
                fail("Could not send results. Reconnect to continue this return.");return;
            }
            sentAt=now;
        }
        phase=10;summary.clear();
    }
    void tick(std::uint64_t now){
        if(phase==9||phase==12||phase==13)return;
        const auto state=pilot.tick(now);
        if(state!=PilotState::Paired){
            if(departure||returningChannel){
                fail("Connection closed. Reconnect on both devices to continue the transfer.");return;
            }
            phase=static_cast<unsigned>(state);
            if(phase==9)error=pilot.message();
            return;
        }
        auto* link=pilot.pairedLink();
        if(!link){fail("Pairing was not verified.");return;}
        if(!returning){
            if(!departure)departure=std::make_unique<DepartureExchange>(*link,PairSide::Receiver,handoff);
            switch(departure->tick(now)){
            case DepartureState::ReviewOffer:{
                if(phase==11||phase==18)break;
                std::string e;auto offered=departure->offeredSession(e);
                if(!offered||!offered->transfer()){
                    fail("Invalid walking Pokémon offer.");break;
                }
                const auto view=offered->view();
                summary=std::string(view.companion.name)+"\nTrainer: "+std::string(view.trainerName)+
                    "\nRoute: "+std::string(view.route.name);
                {
                    std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
                    auto review=ow::wifi::reviewIncoming(root,*offered);
                    using R=pwx::host::HgssReplacement;
                    if(review.decision==R::Blocked){fail(review.message);break;}
                    if(!review.message.empty())summary+="\n"+review.message;
                    phase=review.decision==R::Discard?18:11;
                }
                break;
            }
            case DepartureState::Complete:phase=12;break;
            case DepartureState::Aborted:phase=13;break;
            case DepartureState::Error:fail("Transfer interrupted. Open Receive again to reconnect; your files are preserved.");break;
            default:phase=10;break;
            }
            return;
        }
        if(!returningChannel){
            returningChannel=std::make_unique<ReturnChannel>(*link,PairSide::Sender);
            summary=retrying?"Resend the same journal to finish the interrupted return.":
                "Send your walk results to the original game device. Keep the game closed.";
            phase=11;
        }
        auto receipt=returningChannel->tick(now);
        if(returningChannel->failed()||(phase==10&&now-sentAt>=180000)){
            fail("Return interrupted or timed out. Reconnect to resend the same results.");return;
        }
        if(!receipt)return;
        if(phase!=10||!frozen||!handoff.record()){
            fail("The game device did not return a matching receipt. Your walk is preserved.");return;
        }
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        const auto saved=ow::wifi::inspect(root,true);std::string error;
        if(!saved.offer||encodeReturn(*saved.offer)!=encodeReturn(*frozen)||
           !ow::wifi::completeReturn(root,saved,*receipt,error)){
            fail("Could not verify the receipt. Reopen Return to recover.");return;
        }
        phase=12;
    }
};
Flow& flow(jlong handle){return *reinterpret_cast<Flow*>(static_cast<std::uintptr_t>(handle));}
}
extern "C" {
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeSuspendRegistered(JNIEnv* env,jclass,jstring root){
    try{std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());std::string error;
        return ow::wifi::suspendRegistration(string(env,root),error);
    }catch(...){return JNI_FALSE;}
}
JNIEXPORT jobjectArray JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeReviewLocalTarget(JNIEnv* env,jclass,jstring root,jstring document){
    try{
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        std::string error;auto next=pwx::parseWalkSession(string(env,document),error);
        if(!next)return nullptr;
        auto review=ow::wifi::reviewLocalTarget(string(env,root),*next);
        auto cls=env->FindClass("java/lang/String");
        auto result=cls?env->NewObjectArray(3,cls,nullptr):nullptr;
        if(!result)return nullptr;
        const std::string fields[]={std::to_string(static_cast<int>(review.decision)),review.message,review.token};
        for(int i=0;i<3;++i){
            auto item=env->NewStringUTF(fields[i].c_str());
            if(!item)return nullptr;
            env->SetObjectArrayElement(result,i,item);env->DeleteLocalRef(item);
        }
        return result;
    }catch(...){return nullptr;}
}
JNIEXPORT jbyteArray JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeApproveLocalTarget(JNIEnv* env,jclass,
    jstring root,jstring document,jstring token){
    try{
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        std::string error;auto next=pwx::parseWalkSession(string(env,document),error);
        Bytes carried;
        if(!next||!ow::wifi::approveLocalTarget(string(env,root),*next,string(env,token),carried,error))return nullptr;
        auto result=env->NewByteArray(static_cast<jsize>(carried.size()));
        if(result&&!carried.empty())env->SetByteArrayRegion(result,0,static_cast<jsize>(carried.size()),
            reinterpret_cast<const jbyte*>(carried.data()));
        return result;
    }catch(...){return nullptr;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeFinishLocalTarget(JNIEnv* env,jclass,jstring root,jstring document){
    try{
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        std::string error;auto next=pwx::parseWalkSession(string(env,document),error);
        return next&&ow::wifi::finishLocalTarget(string(env,root),*next,error);
    }catch(...){return JNI_FALSE;}
}
JNIEXPORT jint JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeState(JNIEnv* env,jclass,jstring root){
    try {
        std::lock_guard<std::mutex> lock(ow::wifi::storageMutex());
        return static_cast<jint>(ow::wifi::inspect(string(env,root)).state);
    } catch(...) {return static_cast<jint>(State::Error);}
}
JNIEXPORT jlong JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeStart(JNIEnv* env,jclass,
    jstring root,jboolean returning,jstring result,jint ip,jint mask,jint broadcast,jlong now){
    try {
        auto f=std::make_unique<Flow>(string(env,root),returning,string(env,result));
        f->start(ip,mask,broadcast,now);
        return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(f.release()));
    } catch(...) {return 0;}
}
JNIEXPORT jlong JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeStartBle(JNIEnv* env,jclass,
    jstring root,jboolean returning,jstring result,jobject adapter,jlong now){
    try{
        auto f=std::make_unique<Flow>(string(env,root),returning,string(env,result));
        f->startBle(env,adapter,now);
        return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(f.release()));
    }catch(...){return 0;}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeClose(JNIEnv*,jclass,jlong handle){
    delete &flow(handle);
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeConnect(JNIEnv* env,jclass,jlong handle,jstring ip,jlong now){
    try {auto& f=flow(handle);if(f.phase==2)f.pilot.connect(string(env,ip),now);}
    catch(...) {flow(handle).fail("Could not open the connection.");}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeApprove(JNIEnv*,jclass,jlong handle,jlong now){
    try {flow(handle).approve(now);}
    catch(...) {flow(handle).fail("Could not continue transfer; original files preserved.");}
}
JNIEXPORT jobjectArray JNICALL Java_org_openwalker_app_WifiWalkActivity_nativeTick(JNIEnv* env,jclass,jlong handle,jlong now){
    auto& f=flow(handle);
    try {
        f.tick(now);
        auto candidates=f.phase==2?f.pilot.candidates(now):std::vector<Candidate>{};
        auto endpoint=f.pilot.receiverEndpoint();
        auto code=f.pilot.pairingCode();
        auto cls=env->FindClass("java/lang/String");
        if(!cls)return nullptr;
        auto arr=env->NewObjectArray(static_cast<jsize>(5+2*candidates.size()),cls,nullptr);
        if(!arr)return nullptr;
        const auto put=[&](jsize at,const std::string& text){
            auto value=env->NewStringUTF(text.c_str());
            if(value){env->SetObjectArrayElement(arr,at,value);env->DeleteLocalRef(value);}
        };
        put(0,std::to_string(f.phase));put(1,f.phase==9?f.error:f.phase<10?f.pilot.message():"");
        put(2,endpoint?formatEndpoint(*endpoint):"");put(3,code?formatPairingCode(*code):"");
        put(4,f.summary);
        jsize i=5;
        for(const auto& device:candidates){
            auto address=endpointFor(device);
            put(i++,device.beacon.deviceName);put(i++,address?formatEndpoint(*address):"");
        }
        return arr;
    } catch(...) {f.fail("Could not continue transfer; original files preserved.");return nullptr;}
}
}
