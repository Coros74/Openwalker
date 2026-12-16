#pragma once
#include "../3ds_save_ui/3ds.h"
#include <cstddef>
struct ndspWaveBuf {const void* data_vaddr=nullptr; unsigned nsamples=0; bool looping=false; int status=0;};
constexpr int NDSP_WBUF_FREE=0,NDSP_WBUF_DONE=1;
constexpr int NDSP_FORMAT_STEREO_PCM16=1,NDSP_FORMAT_MONO_PCM16=2;
void* linearAlloc(std::size_t);
void linearFree(void*);
void DSP_FlushDataCache(void*,std::size_t);
void ndspChnReset(int);
void ndspChnSetFormat(int,int);
void ndspChnSetRate(int,float);
void ndspChnSetMix(int,float*);
void ndspChnWaveBufAdd(int,ndspWaveBuf*);
void ndspChnWaveBufClear(int);
