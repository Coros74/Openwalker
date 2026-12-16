#include <jni.h>
#include "wifi_walk_store.hpp"
#include "pwx/transport/connection_pilot.hpp"
#include "pwx/transport/departure_exchange.hpp"
#include "pwx/transport/stroll_return.hpp"
#include <sys/stat.h>
#include <cerrno>

using namespace pwx::transport;
namespace {
using ow::wifi::Bytes;
bool validId(const std::string& id){return id.size()==32&&id.find_first_not_of("0123456789abcdef")==std::string::npos;}
std::string value(JNIEnv* env,jstring s){
    if(!s)return {};
    auto p=env->GetStringUTFChars(s,nullptr);if(!p)return {};
    std::string out(p);env->ReleaseStringUTFChars(s,p);return out;
}
std::string folder(const std::string& root,const std::string& id){return root+"/wifi-host-walks/"+id;}
bool isUnexposed(const std::string& root,const std::string& id){
    if(!validId(id))return false;
    const auto dir=folder(root,id);std::string error;
    auto fresh=ow::wifi::read(dir+"/draft.fresh",1,error);
    if(!error.empty()||fresh!=Bytes{1})return false;
    auto exposed=ow::wifi::read(dir+"/draft.exposed",1,error);
    return error.empty()&&!exposed;
}
std::string list(const std::vector<unsigned>& a){
    std::string out="[";
    for(auto n:a){if(out.size()>1)out+=",";out+=std::to_string(n);}
    return out+"]";
}
struct Host {
    std::string root,id,document,error,detail;
    bool returning;int phase=0;std::uint64_t returnDeadline=0;
    ConnectionPilot pilot;
    HandoffFileStore store;
    StrollHandoff machine;
    std::unique_ptr<DepartureExchange> send;
    std::unique_ptr<ReturnChannel> receive;
    std::optional<ReturnMessage> offered;
    std::optional<Bytes> frozen;
    jobject owner; // shared only via this worker
    Host(std::string path,std::string walk,std::string doc,bool r,jobject o):
        root(std::move(path)),id(std::move(walk)),document(std::move(doc)),returning(r),
        pilot(r?ReceivePurpose::Return:ReceivePurpose::Walk),
        store(folder(root,id)+"/handoff",PairSide::Sender),machine(PairSide::Sender,store.persistence()),owner(o){}
    void fail(std::string e){error=std::move(e);phase=9;}
    bool callback(JNIEnv* env,const char* method,const std::string& a,const std::string* b=nullptr){
        const auto cls=env->GetObjectClass(owner);
        auto fn=env->GetMethodID(cls,method,b?"(Ljava/lang/String;Ljava/lang/String;)Z":"(Ljava/lang/String;)Z");
        auto first=env->NewStringUTF(a.c_str());auto second=b?env->NewStringUTF(b->c_str()):nullptr;
        const bool result=fn&&first&&(b?second&&env->CallBooleanMethod(owner,fn,first,second):env->CallBooleanMethod(owner,fn,first));
        if(env->ExceptionCheck()){env->ExceptionClear();return false;}return result;
    }
    void start(int ip,int mask,int broadcast,std::uint64_t t){
        if(returning){pilot.startReceive(ip,mask,broadcast,"OpenWalker Android save",t);return;}
        auto state=store.load();
        if(state==HandoffStoreStatus::NeedsRecovery)state=store.recoverTail();
        if((state!=HandoffStoreStatus::Ready&&state!=HandoffStoreStatus::Empty)||
           (store.current()&&!machine.restore(*store.current()))||
           (!store.current()&&!machine.startHost(document))){
            fail("Cannot verify saved departure; no data was sent.");return;
        }
        if(machine.record()->offer.document!=document){fail("The journal does not match the selected departure.");return;}
        pilot.startBrowse(ip,mask,t);
    }
    void confirm(JNIEnv* env,std::uint64_t t,bool cancel){
        if(phase==5){if(!cancel)pilot.approve(t);return;}
        if(phase!=11&&(phase!=15||cancel))return;
        if(!returning){
            if(cancel){
                if(!send->abortDeparture(t)){fail("Cannot cancel after commit began; reconnect to finish.");return;}
                if(!callback(env,"discardDeparture",id)){fail("Cannot verify cancellation; reconnect to finish.");return;}
            }else if(!send->commitDeparture([&](const auto& w,const auto& d){
                return callback(env,"publishDeparture",w,&d);
            },t)){fail("Save was not verified. Reconnect to resume the exact departure.");return;}
            phase=10;return;
        }
        if(cancel||!offered||!frozen)return;
        const auto base=folder(root,offered->walkId);
        if(!ow::wifi::writeOnce(base+"/return.offer",*frozen)){fail("Cannot preserve the exact return results.");return;}
        auto receipt=makeReturnReceipt(*machine.record(),*offered,[&](const auto& m){
            return callback(env,"publishReturn",m.walkId);
        });
        auto bytes=receipt?encodeReturn(*receipt):std::nullopt;
        if(!bytes||!ow::wifi::writeOnce(base+"/return.receipt",*bytes)||!receive->queue(*receipt,t)){
            fail("Return not verified. Leave the walker intact and reconnect.");return;
        }
        phase=14;
    }
    void review(JNIEnv* env,ReturnMessage next,std::uint64_t t){
        if(!validId(next.walkId)){fail("Invalid walk identity.");return;}
        const auto base=folder(root,next.walkId);
        HandoffFileStore origin(base+"/handoff",PairSide::Sender);
        auto state=origin.load();if(state==HandoffStoreStatus::NeedsRecovery)state=origin.recoverTail();
        if(state!=HandoffStoreStatus::Ready||!origin.current()||!verifyReturnOffer(*origin.current(),next)){
            fail("These results do not belong to a committed walk from this device.");return;
        }
        auto encoded=encodeReturn(next);std::string issue;
        auto existing=ow::wifi::read(base+"/return.offer",kReturnFrameSize,issue);
        if(!issue.empty()||!encoded||(existing&&existing!=encoded)){
            fail("These results differ from the previous return.");return;
        }
        auto receipt=ow::wifi::read(base+"/return.receipt",kReturnFrameSize,issue);
        if(!issue.empty()){fail(issue);return;}
        if(receipt){
            auto exact=makeReturnReceipt(*origin.current(),next,[](const auto&){return true;});
            if(!existing||!exact||encodeReturn(*exact)!=receipt||!ow::wifi::writeOnce(base+"/return.receipt",*receipt)||
                !receive->queue(*exact,t)){fail("Saved return receipt did not verify.");return;}
            phase=14;return;
        }
        if(next.walkId!=id||!machine.restore(*origin.current())){fail("No open return matches these results.");return;}
        const auto& d=origin.current()->offer.departureHash;
        const auto& r=next.results;
        const std::string json="{\"schema\":1,\"kind\":\"walk_result\",\"walk_id\":\""+next.walkId+
            "\",\"departure_sha256\":\""+d+"\",\"total_steps\":"+std::to_string(r.steps)+
            ",\"watts\":"+std::to_string(r.watts)+",\"items\":"+list(r.items)+
            ",\"friend_gifts\":"+list(r.friendGifts)+",\"captures\":"+list(r.captures)+"}";
        auto cls=env->GetObjectClass(owner);
        auto fn=env->GetMethodID(cls,"reviewReturn","(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
        auto result=fn?static_cast<jstring>(env->CallObjectMethod(owner,fn,env->NewStringUTF(next.walkId.c_str()),
            env->NewStringUTF(d.c_str()),env->NewStringUTF(json.c_str()))):nullptr;
        if(env->ExceptionCheck()){env->ExceptionClear();result=nullptr;}
        if(!result){fail("Could not verify these results against the selected save.");return;}
        detail=value(env,result);offered=std::move(next);frozen=std::move(encoded);phase=11;
    }
    void poll(JNIEnv* env,std::uint64_t t){
        if(phase==9||phase==12||phase==13)return;
        auto state=pilot.tick(t);
        if(state!=PilotState::Paired){
            if(send||receive)fail("Connection lost. Reconnect to resume.");
            else {phase=static_cast<int>(state);if(phase==9)error=pilot.message();}
            return;
        }
        auto link=pilot.pairedLink();if(!link){fail("Pairing unavailable.");return;}
        if(!returning){
            if(!send){
                if(!ow::wifi::writeOnce(folder(root,id)+"/draft.exposed",Bytes{1})){
                    fail("Could not verify the departure exposure journal. Nothing was offered.");return;
                }
                send=std::make_unique<DepartureExchange>(*link,PairSide::Sender,machine);
            }
            switch(send->tick(t)){
                case DepartureState::ReviewCommit:
                    phase=machine.record()->phase==HandoffPhase::HostCommitIntent?15:11;
                    detail=phase==15?"Commit already began. Close the game or emulator and confirm to finish.":
                        "Close the game or emulator. Confirm to write the verified departure.";
                    break;
                case DepartureState::Complete:phase=12;break;
                case DepartureState::Aborted:
                    if(callback(env,"discardDeparture",id))phase=13;else fail("Cancellation is pending.");break;
                case DepartureState::Error:fail("Departure interrupted. Reconnect to resume.");break;
                default:phase=10;break;
            }
            return;
        }
        if(!receive){
            receive=std::make_unique<ReturnChannel>(*link,PairSide::Receiver);
            phase=10;returnDeadline=t+180000;
        }
        if(t>=returnDeadline){fail("Return timed out. Reconnect to resume.");return;}
        auto next=receive->tick(t);
        if(receive->failed()){fail("Return interrupted. Reconnect to resume.");return;}
        if(phase==14&&!receive->pending()){phase=12;return;}
        if(next){if(phase==10)review(env,std::move(*next),t);else fail("Unexpected duplicate return frame.");}
    }
};
Host& get(jlong h){return *reinterpret_cast<Host*>(static_cast<std::uintptr_t>(h));}
}
extern "C" {
JNIEXPORT jlong JNICALL Java_org_openwalker_app_WifiHost_create(JNIEnv* e,jclass,jobject owner,jstring root,jboolean returning,jstring id,jbyteArray session){
    try{
        auto walk=value(e,id);if(!validId(walk))return 0;
        std::string doc;
        if(session){
            auto n=e->GetArrayLength(session);if(n<=0||static_cast<std::size_t>(n)>pwx::kMaxSessionBytes)return 0;
            doc.resize(n);e->GetByteArrayRegion(session,0,n,reinterpret_cast<jbyte*>(doc.data()));
            if(e->ExceptionCheck())return 0;
        }
        auto o=e->NewGlobalRef(owner);if(!o)return 0;
        try{return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(new Host(value(e,root),std::move(walk),std::move(doc),returning,o)));}
        catch(...){e->DeleteGlobalRef(o);return 0;}
    }catch(...){return 0;}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiHost_destroy(JNIEnv* e,jclass,jlong h){e->DeleteGlobalRef(get(h).owner);delete &get(h);}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiHost_begin(JNIEnv*,jclass,jlong h,jint ip,jint mask,jint broadcast,jlong t){
    try{get(h).start(ip,mask,broadcast,t);}catch(...){get(h).fail("Cannot start this transfer.");}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiHost_dial(JNIEnv* e,jclass,jlong h,jstring dest,jlong t){
    try{get(h).pilot.connect(value(e,dest),t);}catch(...){get(h).fail("Cannot connect.");}
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiHost_approve(JNIEnv* e,jclass,jlong h,jlong t,jboolean cancel){
    try{get(h).confirm(e,t,cancel);}catch(...){get(h).fail("Cannot verify this transfer.");}
}
JNIEXPORT jobjectArray JNICALL Java_org_openwalker_app_WifiHost_poll(JNIEnv* e,jclass,jlong h,jlong t){
    try{
        auto& f=get(h);f.poll(e,t);
        auto peers=f.phase==2?f.pilot.candidates(t):std::vector<Candidate>{};
        auto cls=e->FindClass("java/lang/String");
        auto result=e->NewObjectArray(5+2*peers.size(),cls,nullptr);if(!result)return nullptr;
        const auto put=[&](jsize i,const std::string& s){auto v=e->NewStringUTF(s.c_str());if(v){e->SetObjectArrayElement(result,i,v);e->DeleteLocalRef(v);}};
        put(0,std::to_string(f.phase==14?10:f.phase));
        put(1,f.phase==9?f.error:f.phase<10?f.pilot.message():"");
        const auto addr=f.pilot.receiverEndpoint();put(2,addr?formatEndpoint(*addr):"");
        const auto code=f.pilot.pairingCode();put(3,code?formatPairingCode(*code):"");
        put(4,f.detail);jsize i=5;
        for(const auto& peer:peers){auto p=endpointFor(peer);put(i++,peer.beacon.deviceName);put(i++,p?formatEndpoint(*p):"");}
        return result;
    }catch(...){get(h).fail("Cannot verify this transfer.");return nullptr;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiHost_markFreshDraft(JNIEnv* e,jclass,jstring root,jstring id){
    try{const auto r=value(e,root),w=value(e,id);return validId(w)&&ow::wifi::writeOnce(folder(r,w)+"/draft.fresh",Bytes{1});}
    catch(...){return false;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiHost_isUnexposedDraft(JNIEnv* e,jclass,jstring root,jstring id){
    try{return isUnexposed(value(e,root),value(e,id));}catch(...){return false;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiHost_cancellationStored(JNIEnv* e,jclass,jstring root,jstring id){
    try{
        const auto r=value(e,root),w=value(e,id);if(!validId(w))return false;
        if(isUnexposed(r,w))return true;
        HandoffFileStore store(folder(r,w)+"/handoff",PairSide::Sender);
        return store.load()==HandoffStoreStatus::Ready&&store.current()&&
            store.current()->phase==HandoffPhase::HostCancelDone&&store.current()->offer.walkId==w;
    }catch(...){return false;}
}
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiHost_receiptStored(JNIEnv* e,jclass,jstring root,jstring id){
    try{
        const auto r=value(e,root),w=value(e,id);if(!validId(w))return false;
        const auto base=folder(r,w);std::string err;
        auto bytes=ow::wifi::read(base+"/return.receipt",kReturnFrameSize,err);
        if(!bytes)return false;
        auto receipt=decodeReturn(bytes->data(),bytes->size());if(!receipt)return false;
        auto offerBytes=ow::wifi::read(base+"/return.offer",kReturnFrameSize,err);
        if(!offerBytes)return false;
        auto offer=decodeReturn(offerBytes->data(),offerBytes->size());if(!offer)return false;
        HandoffFileStore store(base+"/handoff",PairSide::Sender);
        if(store.load()!=HandoffStoreStatus::Ready||!store.current())return false;
        auto expected=makeReturnReceipt(*store.current(),*offer,[](const auto&){return true;});
        return expected&&encodeReturn(*expected)==bytes&&ow::wifi::writeOnce(base+"/return.receipt",*bytes);
    }catch(...){return false;}
}
}
