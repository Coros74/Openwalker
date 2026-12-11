#pragma once
#include "pwx/controller.hpp"
#include "pwx/encounter.hpp"
#include "pwx/walk_state.hpp"

namespace pwx {
constexpr std::uint32_t kRadarCost = 10;
// Nominal 32 Hz polling; actual device audio pauses and rendering cadence
// still need hardware timing verification. Accumulate in units of 1/1000 poll.
enum class RadarPhase { Idle, Searching, Reveal, Escaped, Battle, Complete };
enum class RadarStart { Started, NoPokemon, NoRoute, NotEnoughWatts, AlreadyPlaying };
class RadarGame {
public:
    RadarStart begin(WalkState& walk, const SessionEncounters& encounters,
                     bool walkingPokemon, RandomSource& random) noexcept;
    void press(Button button) noexcept;
    void tick(std::uint32_t elapsedMs, RandomSource& random) noexcept;
    RadarPhase phase() const noexcept { return phase_; }
    int cursor() const noexcept { return cursor_; }
    int visiblePatch() const noexcept;
    int round() const noexcept { return round_; }
    int rounds() const noexcept { return rounds_; }
    int group() const noexcept { return group_; }
    const Encounter& encounter() const noexcept { return encounter_; }
private:
    void poll(RandomSource& random) noexcept;
    RadarPhase phase_ = RadarPhase::Idle;
    Encounter encounter_{};
    int cursor_=0, patch_=0, group_=0, round_=0, rounds_=0;
    int delay_=0, response_=0, reveal_=0;
    std::uint32_t fraction_=0;
};
}
