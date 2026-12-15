#pragma once
#include <cstdint>
using u8=std::uint8_t; using u16=std::uint16_t; using u32=std::uint32_t;
constexpr int KEY_A=1,KEY_B=2,KEY_X=4,KEY_Y=8,KEY_DUP=16,KEY_DDOWN=32,KEY_DLEFT=64,KEY_DRIGHT=128,KEY_L=256,KEY_R=512,KEY_START=1024,GFX_TOP=0,GFX_LEFT=0;
bool aptMainLoop(); void hidScanInput(); u32 hidKeysDown(); void gfxFlushBuffers();void gfxSwapBuffers();void gspWaitForVBlank();void consoleClear();u8* gfxGetFramebuffer(int,int,u16*,u16*);
constexpr int KEY_TOUCH=2048,GFX_BOTTOM=1,GSP_BGR8_OES=0;
struct touchPosition {u16 px,py;};
void hidTouchRead(touchPosition*);
void gfxSetScreenFormat(int,int);
void* consoleInit(int,void*);
void gfxSetDoubleBuffering(int,bool);
