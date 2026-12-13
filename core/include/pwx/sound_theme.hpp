#pragma once
#include "pwx/settings.hpp"
#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pwx {
constexpr unsigned kSoundRate=16000;
constexpr unsigned kSoundMaxSamples=kSoundRate*8;
constexpr std::size_t kMaxSoundThemeBytes=16384;
constexpr unsigned kSoundCueCount=16;
// Names match the extractor's native score directory. Move and Confirm retain
// their established enum values; score-8 is retained but has no known event.
inline constexpr std::array<std::string_view,kSoundCueCount> kSoundNames{{
    "move","confirm","back","radar-response","failure","found","completion","success",
    "score-8","peer-play","battle-encounter","hit","dodge","critical","escape","throw"
}};
struct SoundSegment { std::uint32_t clocks; std::uint16_t period; };
using SoundSequence=std::vector<SoundSegment>;
class SoundTheme {
public:
    const SoundSequence* sequence(SoundCue cue) const noexcept;
private:
    friend std::unique_ptr<SoundTheme> parseSoundTheme(std::string_view,std::string&);
    std::array<SoundSequence,kSoundCueCount> sequences_;
};
// Parse the extractor JSON directly. Missing named slots retain default sounds.
std::unique_ptr<SoundTheme> parseSoundTheme(std::string_view,std::string&);
bool decodeNativeScore(const std::vector<std::uint8_t>& bytes,SoundSequence& out);
// Writes bounded mono signed PCM; volume zero produces no samples.
std::size_t renderSound(std::int16_t* samples,std::size_t capacity,SoundCue cue,
                        std::uint8_t volume,const SoundTheme* theme=nullptr) noexcept;
}
