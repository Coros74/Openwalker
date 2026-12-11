#pragma once
#include "pwx/walk_state.hpp"
#include "pwx/inventory.hpp"
#include "pwx/settings.hpp"
#include "pwx/diary.hpp"
#include <array>
#include <cstdint>
namespace pwx {

// A checkpoint is settled walker state only. It intentionally excludes an
// in-flight mini-game; restarting returns home with paid fees and accepted
// rewards intact. Capture IDs are indices into the fixed session encounters.
constexpr std::uint8_t kEmptyCapture=255;
// Persistent companion timers use a monotonic high-water mark of the
// injected clock; backwards corrections do not add elapsed time twice.
constexpr std::uint32_t kSocialCooldownSeconds=3600;
constexpr std::uint32_t kMaxCompanionSeconds=65535u*60u+59u;
struct CompanionState {
    bool generated=false;
    std::uint32_t socialSeconds=0;
    std::uint32_t companionSeconds=0;
    std::optional<std::int64_t> lastSecond;
    bool valid(bool walking) const noexcept;
};
struct WalkerCheckpoint {
    WalkState walk;
    std::uint32_t rng=1;
    std::array<ItemId,kCarrySlots> items{};
    std::array<std::uint8_t,kCarrySlots> captures{kEmptyCapture,kEmptyCapture,kEmptyCapture};
    bool walkingPokemon=true;
    WalkerSettings settings;
    CompanionState companion;
    WalkDiary diary;
    bool stepCapRewardUnlocked=false;
    PeerState peer;
};
bool validWalkState(const WalkState& walk) noexcept;

// Counter samples are platform-specific, but reconciliation is portable.
// A fresh/reset system counter is only a baseline, never prior walk credit.
class StepCounter {
public:
    explicit StepCounter(std::optional<std::uint32_t> baseline={}) noexcept : baseline_(baseline) {}
    std::uint32_t sample(std::uint32_t total) noexcept {
        const auto credit=baseline_ && total>=*baseline_ ? total-*baseline_ : 0;
        baseline_=total;
        return credit;
    }
    std::optional<std::uint32_t> baseline() const noexcept { return baseline_; }
private:
    std::optional<std::uint32_t> baseline_;
};
}
