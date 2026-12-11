#pragma once
#include "pwx/random.hpp"
#include <array>
#include <cstdint>
#include <string_view>

namespace pwx {
// IDs belong to the content pack. No game-save layout is implied.
struct Encounter {
    std::uint16_t species = 0;
    std::string_view name;
    std::uint16_t level = 0, heldItem = 0;
    std::uint8_t form = 0, gender = 0;
    std::array<std::uint16_t,4> moves{};
    std::uint32_t minimumSteps = 0;
    std::uint8_t chance = 0;
    bool shiny = false;
    bool fixedFacing = false; // do not mirror small walking art
};
using SessionEncounters = std::array<Encounter,3>;
using EncounterPairs = std::array<Encounter,6>;
bool sameEncounter(const Encounter& a,const Encounter& b) noexcept;
int encounterIndex(const SessionEncounters& entries,const Encounter& entry) noexcept;
bool validEncounters(const SessionEncounters& entries) noexcept;
int chooseEncounter(const SessionEncounters& entries, std::uint32_t steps,
                    RandomSource& random) noexcept;

// A capture is a content record, not a generated save-file Pokémon.
class CaptureInventory {
public:
    const std::array<Encounter,3>& slots() const noexcept { return slots_; }
    std::size_t count() const noexcept;
    bool add(Encounter entry) noexcept;
    bool replace(std::size_t slot, Encounter entry) noexcept;
private:
    std::array<Encounter,3> slots_{};
};
}
