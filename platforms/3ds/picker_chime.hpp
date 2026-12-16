#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace pwx::platform {

// Same original synthesized trill as Android's PickerChime.
inline constexpr unsigned kPickerChimeRate=44100;
inline constexpr std::size_t kPickerChimeFrames=11466;

inline void synthesizePickerChime(std::int16_t* samples) noexcept {
    constexpr double pi=3.14159265358979323846;
    double phase=0;
    for(std::size_t i=0;i<kPickerChimeFrames;++i){
        const auto t=static_cast<double>(i)/kPickerChimeRate;
        const auto pitch=t<.015||(t>=.030&&t<.045)?2050:2750;
        phase+=2*pi*pitch/kPickerChimeRate;
        const auto envelope=std::min(1.,t/.0015)*std::exp(-std::max(0.,t-.065)/.065)*
            std::min(1.,(kPickerChimeFrames-1-i)/(kPickerChimeRate*.018));
        const auto pulse=.76*std::sin(phase)+.24*std::sin(3*phase)+
            .09*std::sin(5*phase)+.035*std::sin(7*phase);
        samples[i]=static_cast<std::int16_t>(std::floor(32767*.32*envelope*pulse+.5));
    }
}

inline constexpr float pickerChimeGain(unsigned volume) noexcept {
    return volume==0?0.f:volume==1?.4f:.8f;
}

} // namespace pwx::platform
