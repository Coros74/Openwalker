#include "pwx/route.hpp"

namespace pwx {

bool RouteData::validItems() const noexcept {
    if (!items || itemCount == 0 || name.empty()) return false;
    for (std::size_t i = 0; i < itemCount; ++i)
        if (items[i].id == 0 || items[i].name.empty() || items[i].chance > 100)
            return false;
    return true;
}

bool RouteData::containsItem(ItemId id) const noexcept {
    if(!id || !items) return false;
    for(std::size_t i=0;i<itemCount;++i) if(items[i].id==id) return true;
    return false;
}
std::string_view RouteData::itemName(ItemId id) const noexcept {
    if (id == 0) return "EMPTY";
    if (items) for (std::size_t i = 0; i < itemCount; ++i)
        if (id == items[i].id) return items[i].name;
    return "UNKNOWN ITEM";
}

ItemId chooseRouteItem(RouteData route, std::uint32_t dailySteps, RandomSource& random) noexcept {
    if (!route.validItems()) return 0;
    for (std::size_t i = 0; i < route.itemCount; ++i) {
        const auto& rule = route.items[i];
        if (dailySteps < rule.minimumSteps) continue;
        // Original uses bits 3–10 of the draw, then remainder by 100.
        // Do not replace this with an unbiased random distribution: the
        // slightly uneven bucket frequencies are part of observed behavior.
        const auto roll = static_cast<std::uint8_t>(random.next() >> 3) % 100;
        if (roll < rule.chance) return rule.id;
    }
    return route.items[route.itemCount - 1].id;
}
} // namespace pwx
