#pragma once

#include "pwx/route.hpp"
#include <array>
#include <cstddef>

namespace pwx {

constexpr std::size_t kCarrySlots = 3;

// Dowsing items are separate from the caught Pokémon and future peer gifts.
class ItemInventory {
public:
    const std::array<ItemId, kCarrySlots>& slots() const noexcept { return slots_; }
    ItemId at(std::size_t index) const noexcept {
        return index < slots_.size() ? slots_[index] : 0;
    }
    std::size_t count() const noexcept;
    bool add(ItemId id) noexcept;
    bool replace(std::size_t index, ItemId id) noexcept;

private:
    std::array<ItemId, kCarrySlots> slots_{};
};

} // namespace pwx
