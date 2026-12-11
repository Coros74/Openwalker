#pragma once

#include "pwx/random.hpp"
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace pwx {

// The number is interpreted by the content pack/save adapter, not the engine.
using ItemId = std::uint16_t;
struct ItemRule {
    ItemId id = 0;
    std::string_view name;
    std::uint32_t minimumSteps = 0;
    std::uint8_t chance = 0; // percent threshold (exclusive)
};

// Non-owning, immutable view; caller must keep the name and rule storage alive
// for the entire walk. Route-specific data is never compiled into game logic.
struct RouteData {
    std::string_view name;
    const ItemRule* items = nullptr;
    std::size_t itemCount = 0;

    bool validItems() const noexcept;
    bool containsItem(ItemId id) const noexcept;
    std::string_view itemName(ItemId id) const noexcept;
};

// Each eligible candidate receives its own draw in priority order; the last
// rule is the unconditional fallback after exhausting the list. This matches
// the observed original Dowsing Machine ordinary-course selection.
ItemId chooseRouteItem(RouteData route, std::uint32_t dailySteps, RandomSource& random) noexcept;

} // namespace pwx
