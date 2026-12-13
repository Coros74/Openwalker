#pragma once
#include <cstdint>
namespace pwx {
struct WalkerSettings {
    std::uint8_t volume=2;
    std::uint8_t contrast=4;
    constexpr bool valid() const noexcept { return volume<=2 && contrast<=9; }
};
enum class SettingsPage { Select, Volume, Contrast };
enum class SoundCue { Move, Confirm, Back, RadarResponse, Failure, Found, Completion, Success, Reserved8, PeerPlay, BattleEncounter, Hit, Dodge, Critical, Escape, Throw };
class AudioOutput {
public:
    virtual ~AudioOutput() = default;
    virtual void play(SoundCue cue, std::uint8_t volume) noexcept = 0;
};
constexpr std::uint32_t kWakeDisplayMs=60000;
constexpr std::uint32_t kInputDisplayMs=90000;
constexpr std::uint32_t kWakeHoldMs=500;
}
