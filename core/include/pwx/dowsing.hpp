#pragma once

#include "pwx/controller.hpp"
#include "pwx/inventory.hpp"
#include "pwx/random.hpp"
#include "pwx/route.hpp"
#include "pwx/walk_state.hpp"
#include <cstdint>

namespace pwx {

constexpr std::uint32_t kDowsingCost = 3;
constexpr int kDowsingPatches = 6;
// The original reveal is four LCD updates, nominally quarter-second updates.
// Exact sound/firmware scheduling can be added via a separate audio interface.
constexpr std::uint32_t kDowsingRevealMs = 1000;

enum class DowsingPhase { Idle, Select, Reveal, Found, Empty, Hint, Replace, Complete };
enum class DowsingStart { Started, NotEnoughWatts, NoRoute, AlreadyPlaying };
enum class DowsingHint { Near, Far };

// Deterministic state machine; input, time, route data and RNG all injected.
class DowsingGame {
public:
    DowsingStart begin(WalkState& walk, RouteData route, RandomSource& random) noexcept;
    void press(Button button, ItemInventory& inventory) noexcept;
    void tick(std::uint32_t elapsedMs, std::uint32_t dailySteps, RandomSource& random) noexcept;

    DowsingPhase phase() const noexcept { return phase_; }
    int selectedPatch() const noexcept { return cursor_; }
    int attemptsLeft() const noexcept { return attempts_; }
    int emptyPatch() const noexcept { return emptyPatch_; }
    DowsingHint hint() const noexcept { return hint_; }
    // No accidental spoiler while selecting or revealing.
    int revealedPatch() const noexcept;
    bool rewardStored() const noexcept { return stored_; }
    ItemId foundItem() const noexcept { return foundItem_; }
    int replacementSlot() const noexcept { return replacementSlot_; }
    std::uint32_t revealRemainingMs() const noexcept { return remainingMs_; }

private:
    RouteData route_;
    DowsingPhase phase_ = DowsingPhase::Idle;
    int cursor_ = 0;
    int hiddenPatch_ = 0;
    int attempts_ = 0;
    int emptyPatch_ = -1;
    int replacementSlot_ = 1;
    std::uint32_t remainingMs_ = 0;
    ItemId foundItem_ = 0;
    bool stored_=false;
    DowsingHint hint_ = DowsingHint::Far;
};

} // namespace pwx
