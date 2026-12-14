#include "pwx/battle.hpp"
#include <algorithm>
namespace pwx {
namespace {
constexpr int responses[5][3]={{45,35,20},{40,30,30},{50,40,10},{60,30,10},{20,30,50}};
constexpr int capture[4]={97,79,66,56};
constexpr std::uint32_t actionMs=1000, shakeMs=750;
}
std::uint32_t BattleGame::animationMs() const noexcept {
    if (phase_==BattlePhase::Action) return actionMs-remaining_;
    if (phase_==BattlePhase::Shake) return shakeMs-remaining_;
    return resultMs_;
}
void BattleGame::begin(Encounter opponent) noexcept {
    *this=BattleGame{};
    opponent_=opponent;
    phase_=BattlePhase::Encounter;
}
void BattleGame::press(Button button, WalkState&, CaptureInventory& inventory, RandomSource& rng) noexcept {
    switch (phase_) {
    case BattlePhase::Encounter: phase_=BattlePhase::Choose; return;
    case BattlePhase::Caught:
        if (inventory.add(opponent_)) { stored_=true; phase_=BattlePhase::Complete; }
        else { replacement_=1; phase_=BattlePhase::Replace; }
        return;
    case BattlePhase::Replace:
        if (button==Button::Left) {
            if (replacement_==0) phase_=BattlePhase::Complete;
            else --replacement_;
        } else if (button==Button::Right) replacement_=std::min(2,replacement_+1);
        else { stored_=inventory.replace(static_cast<std::size_t>(replacement_),opponent_); phase_=BattlePhase::Complete; }
        return;
    case BattlePhase::Escaped: case BattlePhase::Lost: phase_=BattlePhase::Complete; return;
    case BattlePhase::Choose: break;
    default: return;
    }
    const int roll=static_cast<int>((rng.next()>>3)%100u);
    const auto& w=responses[row_];
    const int code=roll<w[2]?2:roll<w[2]+w[1]?1:0;
    if (button==Button::Confirm) {
        shakes_=0; phase_=BattlePhase::Shake; remaining_=shakeMs; outcome_=BattleOutcome::None;
        return;
    }
    if (button==Button::Left) outcome_=code==2?BattleOutcome::Critical:code==1?BattleOutcome::Dodged:BattleOutcome::Hit;
    else outcome_=code==2?BattleOutcome::Fled:code==1?BattleOutcome::Stare:BattleOutcome::Counter;
    phase_=BattlePhase::Action; remaining_=actionMs;
}
void BattleGame::finishAction(WalkState& walk) noexcept {
    const bool attack=outcome_==BattleOutcome::Hit || outcome_==BattleOutcome::Critical || outcome_==BattleOutcome::Dodged;
    switch (outcome_) {
    case BattleOutcome::Hit: case BattleOutcome::Counter: --opponentHp_; row_=1; break;
    case BattleOutcome::Critical: opponentHp_=std::max(0,opponentHp_-2); row_=2; break;
    case BattleOutcome::Dodged: row_=3; break;
    case BattleOutcome::Stare: row_=4; break;
    case BattleOutcome::Fled: phase_=BattlePhase::Escaped; return;
    default: return;
    }
    if (!opponentHp_) { outcome_=BattleOutcome::Fainted; phase_=BattlePhase::Escaped; return; }
    if (attack && --playerHp_==0) {
        lost_=std::min<std::uint32_t>(10,walk.watts); walk.spendWatts(lost_);
        outcome_=BattleOutcome::Defeated; phase_=BattlePhase::Lost; return;
    }
    phase_=BattlePhase::Choose;
}
void BattleGame::advanceShake(RandomSource& rng) noexcept {
    if (opponentHp_==0 || (rng.next()>>3)%100u>=static_cast<unsigned>(capture[opponentHp_-1])) {
        outcome_=BattleOutcome::Fled; phase_=BattlePhase::Escaped; return;
    }
    if (++shakes_==3) { outcome_=BattleOutcome::Caught; phase_=BattlePhase::Caught; }
    else remaining_=shakeMs;
}
void BattleGame::tick(std::uint32_t elapsedMs, WalkState& walk, RandomSource& rng) noexcept {
    while (phase_==BattlePhase::Action || phase_==BattlePhase::Shake) {
        if (elapsedMs<remaining_) { remaining_-=elapsedMs; return; }
        elapsedMs-=remaining_;
        if (phase_==BattlePhase::Action) finishAction(walk);
        else advanceShake(rng);
    }
    if (phase_==BattlePhase::Caught || phase_==BattlePhase::Escaped)
        resultMs_+=std::min(elapsedMs,1000u-resultMs_);
    // The hardware advances its random source even when awaiting an action.
    if (phase_==BattlePhase::Choose) {
        auto units=static_cast<std::uint64_t>(elapsedMs)*32u+idleFraction_;
        // Bound work after a suspended/emulator process catches up.
        for (auto polls=std::min<std::uint64_t>(units/1000,3200); polls; --polls) rng.next();
        idleFraction_=static_cast<std::uint32_t>(units%1000);
    }
}
}
