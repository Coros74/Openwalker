#pragma once
#include <jni.h>
#include <algorithm>
#include <memory>
#include "pwx/transport/byte_stream.hpp"

// The Java GATT transport and native transfer state machine both live on
// WifiWalkActivity's single HandlerThread. The JNI global ref keeps the
// adapter alive for the lifetime of SecureLink. No platform JNI callbacks
// enter the native connection asynchronously.
namespace ow::ble {
class Stream final : public pwx::transport::ByteStream {
    using ConnectStatus=pwx::transport::ConnectStatus;
    using IoResult=pwx::transport::IoResult;
    using IoStatus=pwx::transport::IoStatus;
    JNIEnv* env_;
    jobject peer_=nullptr;
    jmethodID ready_=nullptr,read_=nullptr,write_=nullptr,close_=nullptr;
    bool closed_=false;
    bool clearException() const noexcept {
        if(!env_->ExceptionCheck())return false;
        env_->ExceptionClear();return true;
    }
    IoResult io(std::uint8_t* dest,const std::uint8_t* source,std::size_t n){
        if(closed_||!peer_||!n||(!dest&&!source))return {IoStatus::Error,0};
        const auto count=static_cast<jsize>(std::min(n,source?std::size_t(512):std::size_t(16384)));
        auto bytes=env_->NewByteArray(count);
        if(clearException()||!bytes){if(bytes)env_->DeleteLocalRef(bytes);return {IoStatus::Error,0};}
        if(source){
            env_->SetByteArrayRegion(bytes,0,count,reinterpret_cast<const jbyte*>(source));
            if(clearException()){env_->DeleteLocalRef(bytes);return {IoStatus::Error,0};}
        }
        const auto result=env_->CallIntMethod(peer_,source?write_:read_,bytes);
        bool bad=clearException()||result<0||result>count;
        if(!bad&&dest&&result>0){
            env_->GetByteArrayRegion(bytes,0,result,reinterpret_cast<jbyte*>(dest));
            bad=clearException();
        }
        env_->DeleteLocalRef(bytes);
        if(bad)return {IoStatus::Error,0};
        return result?IoResult{IoStatus::Progress,static_cast<std::size_t>(result)}:IoResult{IoStatus::WouldBlock,0};
    }
public:
    Stream(JNIEnv* env,jobject adapter):env_(env){
        if(!adapter)return;
        auto cls=env_->GetObjectClass(adapter);
        if(clearException()||!cls)return;
        ready_=env_->GetMethodID(cls,"ready","()Z");clearException();
        read_=env_->GetMethodID(cls,"read","([B)I");clearException();
        write_=env_->GetMethodID(cls,"write","([B)I");clearException();
        close_=env_->GetMethodID(cls,"close","()V");clearException();
        env_->DeleteLocalRef(cls);
        if(ready_&&read_&&write_&&close_){peer_=env_->NewGlobalRef(adapter);clearException();}
    }
    ~Stream() override{close();if(peer_)env_->DeleteGlobalRef(peer_);}
    ConnectStatus status() const noexcept override{
        if(!peer_||closed_)return ConnectStatus::Closed;
        const auto ready=env_->CallBooleanMethod(peer_,ready_);
        if(clearException())return ConnectStatus::Error;
        return ready?ConnectStatus::Connected:ConnectStatus::Closed;
    }
    IoResult read(std::uint8_t* data,std::size_t n) override{return io(data,nullptr,n);}
    IoResult write(const std::uint8_t* data,std::size_t n) override{return io(nullptr,data,n);}
    void close() noexcept override{
        if(closed_)return;
        closed_=true;
        if(peer_){env_->CallVoidMethod(peer_,close_);clearException();}
    }
};
}
