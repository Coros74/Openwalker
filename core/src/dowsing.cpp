#include "pwx/dowsing.hpp"

namespace pwx {

DowsingStart DowsingGame::begin(WalkState& walk, RouteData route, RandomSource& random) noexcept {
    if (phase_ != DowsingPhase::Idle && phase_ != DowsingPhase::Complete)
        return DowsingStart::AlreadyPlaying;
    if (walk.watts<kDowsingCost) return DowsingStart::NotEnoughWatts;
    if (!route.validItems()) return DowsingStart::NoRoute;
    if (!walk.spendWatts(kDowsingCost)) return DowsingStart::NotEnoughWatts;
    route_ = route;
    phase_ = DowsingPhase::Select;
    cursor_ = 0;
    // The same hidden location is used for both attempts. Use the original
    // bit slice/remainder mapping, rather than replacing it with uniform(6).
    hiddenPatch_ = static_cast<int>(static_cast<std::uint8_t>(random.next() >> 5) % kDowsingPatches);
    attempts_ = 2;
    emptyPatch_ = -1;
    replacementSlot_ = 1;
    remainingMs_ = 0;
    foundItem_ = 0; stored_=false;
    hint_ = DowsingHint::Far;
    return DowsingStart::Started;
}

void DowsingGame::press(Button button, ItemInventory& inventory) noexcept {
    switch (phase_) {
    case DowsingPhase::Select:
        if (button == Button::Left) cursor_ = (cursor_ + kDowsingPatches - 1) % kDowsingPatches;
        else if (button == Button::Right) cursor_ = (cursor_ + 1) % kDowsingPatches;
        else if (cursor_ != emptyPatch_) {
            phase_ = DowsingPhase::Reveal;
            remainingMs_ = kDowsingRevealMs;
        }
        break;
    case DowsingPhase::Empty:
        phase_ = attempts_ == 0 ? DowsingPhase::Complete : DowsingPhase::Hint;
        break;
    case DowsingPhase::Hint:
        phase_ = DowsingPhase::Select;
        break;
    case DowsingPhase::Found:
        if (inventory.add(foundItem_)) { stored_=true; phase_ = DowsingPhase::Complete; }
        else {
            replacementSlot_ = 1;
            phase_ = DowsingPhase::Replace;
        }
        break;
    case DowsingPhase::Replace:
        if (button == Button::Left) {
            if (replacementSlot_ == 0) phase_ = DowsingPhase::Complete; // decline new item
            else --replacementSlot_;
        } else if (button == Button::Right) {
            if (replacementSlot_ < static_cast<int>(kCarrySlots - 1)) ++replacementSlot_;
        } else {
            stored_=inventory.replace(static_cast<std::size_t>(replacementSlot_), foundItem_);
            phase_ = DowsingPhase::Complete;
        }
        break;
    default: break; // no input during reveal animation or inactive phases
    }
}

void DowsingGame::tick(std::uint32_t elapsedMs, std::uint32_t dailySteps, RandomSource& random) noexcept {
    if (phase_ != DowsingPhase::Reveal) return;
    if (elapsedMs < remainingMs_) {
        remainingMs_ -= elapsedMs;
        return;
    }
    remainingMs_ = 0;
    if (cursor_ == hiddenPatch_) {
        foundItem_ = chooseRouteItem(route_, dailySteps, random);
        phase_ = DowsingPhase::Found;
    } else {
        if (attempts_ == 2) emptyPatch_ = cursor_;
        --attempts_;
        // The hint is based on linear distance, not wraparound cursor distance.
        const int difference = cursor_ - hiddenPatch_;
        hint_ = (difference == -1 || difference == 1) ? DowsingHint::Near : DowsingHint::Far;
        phase_ = DowsingPhase::Empty;
    }
}

int DowsingGame::revealedPatch() const noexcept {
    if (phase_ == DowsingPhase::Found || (phase_ == DowsingPhase::Empty && attempts_ == 0))
        return hiddenPatch_;
    return -1;
}

} // namespace pwx
