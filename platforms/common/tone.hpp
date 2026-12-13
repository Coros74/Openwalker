#pragma once
#include "pwx/sound_theme.hpp"
namespace pwx::platform {
constexpr unsigned kToneRate=kSoundRate, kToneSamples=800;
inline void makeTone(std::int16_t* samples, SoundCue cue, std::uint8_t volume) noexcept {
    if(!renderSound(samples,kToneSamples,cue,volume))
        for(unsigned i=0;i<kToneSamples;++i)samples[i]=0;
}
}
