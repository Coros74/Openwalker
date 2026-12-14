#include <jni.h>
#include <memory>
#include "pwx/host/save_preview.hpp"

extern "C" JNIEXPORT jstring JNICALL
Java_org_openwalker_app_SavePreviewNative_previewHgssSave(JNIEnv* env,jclass,jbyteArray data) {
    using namespace pwx::host;
    if(!data || env->GetArrayLength(data)!=static_cast<jsize>(kHgssSaveSize)) {
        return env->NewStringUTF("{\"ok\":false,\"error\":\"Expected a raw 512 KiB HeartGold or SoulSilver save (.sav), not a save state.\"}");
    }
    try {
        auto bytes=std::make_unique<std::uint8_t[]>(kHgssSaveSize);
        env->GetByteArrayRegion(data,0,static_cast<jsize>(kHgssSaveSize),
                               reinterpret_cast<jbyte*>(bytes.get()));
        if(env->ExceptionCheck())return nullptr;
        return env->NewStringUTF(previewHgssJson(bytes.get(),kHgssSaveSize).c_str());
    } catch(...) {
        return env->NewStringUTF("{\"ok\":false,\"error\":\"Unable to preview this save.\"}");
    }
}
