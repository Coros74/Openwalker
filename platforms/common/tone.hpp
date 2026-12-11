#pragma once
#include "pwx/settings.hpp"
#include <cstdint>
#include <cstddef>
namespace pwx::platform {
constexpr unsigned kToneRate=16000, kToneSamples=800;
// Original, brief navigation tones; not extracted device audio.
inline void makeTone(std::int16_t* samples, SoundCue cue, std::uint8_t volume) noexcept {
    const unsigned frequency=cue==SoundCue::Confirm?1040:740;
    const int amplitude=volume==0?0:volume==1?1600:4200;
    for(unsigned i=0;i<kToneSamples;++i) {
        const int envelope=(i<64?static_cast<int>(i):i>kToneSamples-64?static_cast<int>(kToneSamples-i):64);
        const int value=amplitude*envelope/64;
        samples[i]=static_cast<std::int16_t>(((i*frequency*2/kToneRate)&1u)?value:-value);
    }
}
}
