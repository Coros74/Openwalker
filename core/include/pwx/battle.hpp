#pragma once
#include "pwx/controller.hpp"
#include "pwx/encounter.hpp"
#include "pwx/walk_state.hpp"
namespace pwx {
// Presentation-only entrance timing, derived from the physical LCD sequence:
// four 250ms closing steps, six opening/player frames, three entrance frames.
constexpr std::uint32_t kBattleIntroFrameMs=250;
constexpr std::uint32_t kBattleCurtainCloseMs=4*kBattleIntroFrameMs;
constexpr std::uint32_t kBattleOpponentEnterMs=10*kBattleIntroFrameMs;
constexpr std::uint32_t kBattleIntroMs=13*kBattleIntroFrameMs;
enum class BattlePhase { Idle, Encounter, Choose, Action, Shake, Caught, Escaped, Lost, Replace, Complete };
enum class BattleOutcome { None, Hit, Critical, Dodged, Counter, Stare, Fled, Fainted, Defeated, Caught };
class BattleGame {
public:
    void begin(Encounter opponent) noexcept;
    void press(Button button, WalkState& walk, CaptureInventory& inventory, RandomSource& random) noexcept;
    void tick(std::uint32_t elapsedMs, WalkState& walk, RandomSource& random) noexcept;
    BattlePhase phase() const noexcept { return phase_; }
    bool captureStored() const noexcept { return stored_; }
    BattleOutcome outcome() const noexcept { return outcome_; }
    const Encounter& opponent() const noexcept { return opponent_; }
    int playerHp() const noexcept { return playerHp_; }
    int opponentHp() const noexcept { return opponentHp_; }
    std::uint32_t animationMs() const noexcept;
    int shakes() const noexcept { return shakes_; }
    int replacementSlot() const noexcept { return replacement_; }
    std::uint32_t wattsLost() const noexcept { return lost_; }
private:
    void finishAction(WalkState& walk) noexcept;
    void advanceShake(RandomSource& rng) noexcept;
    BattlePhase phase_=BattlePhase::Idle;
    BattleOutcome outcome_=BattleOutcome::None;
    Encounter opponent_{};
    bool stored_=false;
    int playerHp_=4, opponentHp_=4, row_=0, shakes_=0, replacement_=1;
    std::uint32_t remaining_=0, idleFraction_=0, lost_=0, resultMs_=0;
};
}
