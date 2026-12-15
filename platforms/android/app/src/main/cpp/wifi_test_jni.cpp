#include <jni.h>
#include "pwx/transport/connection_pilot.hpp"
#include <cstdint>
#include <string>

using namespace pwx::transport;
namespace {
ConnectionPilot& pilot(jlong handle) {
    return *reinterpret_cast<ConnectionPilot*>(static_cast<std::uintptr_t>(handle));
}
}
extern "C" {
JNIEXPORT jboolean JNICALL Java_org_openwalker_app_WifiTestActivity_nativeAvailable(JNIEnv*, jclass) {
    return JNI_TRUE;
}
JNIEXPORT jlong JNICALL Java_org_openwalker_app_WifiTestActivity_createPilot(JNIEnv*, jclass) {
    return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(new ConnectionPilot));
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiTestActivity_destroyPilot(JNIEnv*, jclass, jlong handle) {
    delete &pilot(handle);
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiTestActivity_startPilot(
    JNIEnv*, jclass, jlong handle, jboolean receive, jint ip, jint mask, jint broadcast, jlong now) {
    if(receive) pilot(handle).startReceive(ip,mask,broadcast,"OpenWalker Android",now);
    else pilot(handle).startBrowse(ip,mask,now);
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiTestActivity_connectPilot(
    JNIEnv* env, jclass, jlong handle, jstring endpoint, jlong now) {
    if(!endpoint) return;
    const char* text=env->GetStringUTFChars(endpoint,nullptr);
    if(!text) return;
    pilot(handle).connect(text,now);
    env->ReleaseStringUTFChars(endpoint,text);
}
JNIEXPORT void JNICALL Java_org_openwalker_app_WifiTestActivity_approvePilot(
    JNIEnv*, jclass, jlong handle, jlong now) {
    pilot(handle).approve(now);
}
JNIEXPORT jobjectArray JNICALL Java_org_openwalker_app_WifiTestActivity_snapshotPilot(
    JNIEnv* env, jclass, jlong handle, jlong now) {
    auto& p=pilot(handle);
    const auto state=p.tick(now);
    const auto endpoint=p.receiverEndpoint();
    const auto code=p.pairingCode();
    const auto candidates=p.candidates(now);
    const auto stringClass=env->FindClass("java/lang/String");
    if(!stringClass) return nullptr;
    auto result=env->NewObjectArray(static_cast<jsize>(4+2*candidates.size()),stringClass,nullptr);
    if(!result) return nullptr;
    const auto put=[&](jsize index,const std::string& value){
        const auto text=env->NewStringUTF(value.c_str());
        if(text){env->SetObjectArrayElement(result,index,text);env->DeleteLocalRef(text);}
    };
    put(0,std::to_string(static_cast<int>(state)));
    put(1,p.message());
    put(2,endpoint?formatEndpoint(*endpoint):"");
    put(3,code?formatPairingCode(*code):"");
    jsize index=4;
    for(const auto& candidate:candidates) {
        const auto address=endpointFor(candidate);
        put(index++,candidate.beacon.deviceName);
        put(index++,address?formatEndpoint(*address):"");
    }
    return result;
}
}
