#pragma once

#include <3ds.h>
#include "asset_music.hpp"
#include <algorithm>
#include <array>
#include <utility>

namespace pwx::platform {

// Queue the intro and the exact looping region in linear memory before any
// backup starts. NDSP repeats the latter without asking the CPU or SD card
// for more samples. There is no worker performing concurrent SD reads.
class PickerMusic {
public:
    PickerMusic(std::string path,bool enabled):path_(std::move(path)),enabled_(enabled){}
    ~PickerMusic(){stop();}
    PickerMusic(const PickerMusic&)=delete;
    PickerMusic& operator=(const PickerMusic&)=delete;
    void update(bool playing){
        if(!enabled_)return;
        if(!playing){stop();attempted_=false;return;}
        if(!attempted_){attempted_=true;start();}
        if(file_)pump();
    }
private:
    static constexpr int channel=1;
    static constexpr std::size_t limit=12*1024*1024;
    std::string path_;
    bool enabled_,attempted_=false;
    std::uint8_t* pcm_=nullptr;
    std::array<ndspWaveBuf,3> buffers_{};
    static constexpr unsigned blockFrames=4096;
    std::FILE* file_=nullptr;
    WaveInfo streamInfo_{};
    unsigned next_=0;
    std::uint32_t frame_=0;
    void stop(){
        if(pcm_){
            ndspChnWaveBufClear(channel);
            linearFree(pcm_);pcm_=nullptr;
        }
        if(file_){std::fclose(file_);file_=nullptr;}
    }
    bool load(const std::string& path,WaveInfo& info,std::size_t& loopOffset){
        auto* file=std::fopen(path.c_str(),"rb");
        if(!file)return false;
        bool ok=inspectPickerWave(file,info);
        if(ok){
            const auto frameBytes=info.channels*2u;
            const auto introBytes=std::size_t(info.begin)*frameBytes;
            const auto loopBytes=std::size_t(info.end-info.begin)*frameBytes;
            // Keep both DMA buffer starts aligned, including odd mono cues.
            loopOffset=(introBytes+31u)&~std::size_t(31u);
            const auto size=loopOffset+loopBytes;
            if(size<=limit)pcm_=static_cast<std::uint8_t*>(linearAlloc(size));
            ok=pcm_&&std::fseek(file,info.offset,SEEK_SET)==0&&
                std::fread(pcm_,1,introBytes,file)==introBytes&&
                std::fread(pcm_+loopOffset,1,loopBytes,file)==loopBytes;
            if(ok)DSP_FlushDataCache(pcm_,size);
        }
        std::fclose(file);
        if(!ok&&pcm_){linearFree(pcm_);pcm_=nullptr;}
        return ok;
    }
    void configure(const WaveInfo& info){
        buffers_={};next_=0;frame_=0;
        ndspChnReset(channel);
        ndspChnSetFormat(channel,info.channels==2?NDSP_FORMAT_STEREO_PCM16:NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(channel,static_cast<float>(info.rate));
        float mix[12]={0.55f,0.55f};ndspChnSetMix(channel,mix);
    }
    bool openStream(const std::string& path){
        auto* source=std::fopen(path.c_str(),"rb");
        if(!source)return false;
        if(!inspectPickerWave(source,streamInfo_)||std::fseek(source,streamInfo_.offset,SEEK_SET)){
            std::fclose(source);return false;
        }
        pcm_=static_cast<std::uint8_t*>(linearAlloc(blockFrames*2*2*buffers_.size()));
        if(!pcm_){std::fclose(source);return false;}
        file_=source;configure(streamInfo_);return true;
    }
    void pump(){
        const auto& info=streamInfo_;
        const auto stride=info.channels*2u;
        for(unsigned j=0;j<buffers_.size();++j){
            auto& buffer=buffers_[next_];
            if(buffer.status!=NDSP_WBUF_FREE&&buffer.status!=NDSP_WBUF_DONE)break;
            auto* out=pcm_+next_*blockFrames*4;
            unsigned filled=0;
            while(filled<blockFrames){
                if(frame_==info.end){
                    frame_=info.begin;
                    if(std::fseek(file_,info.offset+frame_*stride,SEEK_SET)){stop();return;}
                }
                const auto frames=std::min<unsigned>(blockFrames-filled,info.end-frame_);
                if(std::fread(out+filled*stride,stride,frames,file_)!=frames){stop();return;}
                filled+=frames;frame_+=frames;
            }
            buffer={};buffer.data_vaddr=out;buffer.nsamples=filled;
            DSP_FlushDataCache(out,filled*stride);
            ndspChnWaveBufAdd(channel,&buffer);
            next_=(next_+1)%buffers_.size();
        }
    }
    void start(){
        WaveInfo info;
        std::size_t loopOffset=0;
        const auto fallback=path_+".previous";
        if(!load(path_,info,loopOffset)){
            // Prefer streaming the selected file over playing stale backup
            // artwork/music. Only queue reads from ordinary UI frames.
            if(openStream(path_))return;
            if(!load(fallback,info,loopOffset)){openStream(fallback);return;}
        }
        configure(info);
        if(info.begin){
            auto& intro=buffers_[0];
            intro.data_vaddr=pcm_;intro.nsamples=info.begin;
            ndspChnWaveBufAdd(channel,&intro);
        }
        auto& loop=buffers_[1];
        loop.data_vaddr=pcm_+loopOffset;loop.nsamples=info.end-info.begin;loop.looping=true;
        ndspChnWaveBufAdd(channel,&loop);
    }
};

} // namespace pwx::platform
