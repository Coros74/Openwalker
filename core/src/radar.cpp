#include "pwx/radar.hpp"
#include <array>
namespace pwx {
namespace {
constexpr std::array<int,4> windows{64,48,32,24};
constexpr std::array<int,3> delayRanges{16,32,48};
}
RadarStart RadarGame::begin(WalkState& walk, const SessionEncounters& entries,
                            bool walkingPokemon, RandomSource& random) noexcept {
    if (phase_==RadarPhase::Searching || phase_==RadarPhase::Reveal)
        return RadarStart::AlreadyPlaying;
    if (walk.watts<kRadarCost) return RadarStart::NotEnoughWatts;
    if (!walkingPokemon) return RadarStart::NoPokemon;
    if (!validEncounters(entries)) return RadarStart::NoRoute;
    if (!walk.spendWatts(kRadarCost)) return RadarStart::NotEnoughWatts;
    group_=chooseEncounter(entries,walk.steps,random);
    encounter_=entries[group_];
    rounds_=3-group_+static_cast<int>((random.next()>>3)&1u);
    patch_=static_cast<int>((random.next()>>5)&3u);
    cursor_=round_=0; delay_=5; response_=windows[0]; reveal_=0; fraction_=0;
    phase_=RadarPhase::Searching;
    return RadarStart::Started;
}
int RadarGame::visiblePatch() const noexcept {
    return phase_==RadarPhase::Reveal || (phase_==RadarPhase::Searching && !delay_) ? patch_ : -1;
}
void RadarGame::press(Button button) noexcept {
    if (phase_==RadarPhase::Escaped) { phase_=RadarPhase::Complete; return; }
    if (phase_!=RadarPhase::Searching) return;
    if (button==Button::Left) cursor_=(cursor_+3)%4;
    else if (button==Button::Right) cursor_=(cursor_+1)%4;
    else if (cursor_==patch_) { phase_=RadarPhase::Reveal; reveal_=16; fraction_=0; }
    else if (round_>0) phase_=RadarPhase::Escaped;
}
void RadarGame::poll(RandomSource& random) noexcept {
    if (phase_==RadarPhase::Searching) {
        if (delay_) --delay_;
        else if (--response_==0) phase_=RadarPhase::Escaped;
    } else if (phase_==RadarPhase::Reveal && --reveal_==0) {
        if (round_+1==rounds_) { phase_=RadarPhase::Battle; return; }
        delay_=16+static_cast<std::uint8_t>(random.next()>>2)%delayRanges[round_];
        response_=windows[++round_];
        patch_=static_cast<int>((random.next()>>5)&3u);
        phase_=RadarPhase::Searching;
    }
}
void RadarGame::tick(std::uint32_t elapsedMs, RandomSource& random) noexcept {
    std::uint64_t units=static_cast<std::uint64_t>(elapsedMs)*32u+fraction_;
    while (units>=1000 && (phase_==RadarPhase::Searching || phase_==RadarPhase::Reveal)) {
        units-=1000; poll(random);
    }
    fraction_=static_cast<std::uint32_t>(units%1000);
}
}
