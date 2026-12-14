#pragma once
#include "pwx/route.hpp"
#include "pwx/encounter.hpp"
#include <array>
#include <optional>

namespace pwx::hgss {

constexpr std::size_t kCourseCount = 27;
constexpr std::size_t kCourseItems = 10;

// This is host-game content metadata, not the walker or save format.
// Special courses must be supplied/unlocked explicitly by a future adapter;
// their recorded zero watt gate does not make them starting courses.
enum class UnlockKind { Initial, Watts, NationalDexWatts, External };
struct Course {
    std::uint8_t id;
    std::string_view name;
    std::uint32_t unlockWatts;
    std::uint32_t backgroundId;
    UnlockKind unlockKind;
    std::array<std::uint8_t,3> favoredTypes;
    EncounterPairs encounters;
    std::array<ItemRule,kCourseItems> items;
    std::string_view description; // host picker text, never needed by the walker

    RouteData route() const noexcept {
        return {name, items.data(), items.size()};
    }
};
const std::array<Course,kCourseCount>& courses() noexcept;
const Course* course(std::size_t id) noexcept;

// Returns the first eligible as-yet-locked ordinary course, matching the
// original host's search. The caller owns unlock flags and total earned watts.
// No state is changed, and no special event course is automatically unlocked.
std::optional<std::uint8_t> nextWattUnlock(std::uint32_t unlockedMask,
    std::uint32_t cumulativeWatts, bool nationalDex) noexcept;

// One fixed candidate per pair for an entire walk. The host's RTC seconds
// seed the original HGSS LCRNG; a future adapter may instead supply entries.
SessionEncounters selectEncounters(const Course& course, std::uint32_t seed,
                                   std::uint8_t type1=255,
                                   std::uint8_t type2=255) noexcept;

// Compatibility shorthands for the original prototype and tests.
RouteData refreshingField() noexcept;
const EncounterPairs& refreshingFieldPairs() noexcept;
SessionEncounters refreshingFieldEncounters(std::uint32_t seed,
                                            std::uint8_t type1=255,
                                            std::uint8_t type2=255) noexcept;
} // namespace pwx::hgss
