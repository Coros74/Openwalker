#include "pwx/hgss/routes.hpp"
#include <array>

namespace pwx::hgss {
namespace {
// Recorded course #0 (Refreshing Field) factual item IDs, step gates and
// priority thresholds, cross-checked with reverse-engineering research.
// See docs/gameplay.md for provenance; no artwork or firmware is included.
constexpr std::array<ItemRule, 10> kItems{{
    {28, "REVIVE",       2500, 20},
    {27, "FULL HEAL",    2000, 20},
    {19, "BURN HEAL",    1000, 30},
    {20, "ICE HEAL",      900, 30},
    {150,"CHESTO BERRY",  800, 30},
    {21, "AWAKENING",     700, 40},
    {149,"CHERI BERRY",   600, 50},
    {22, "PARLYZ HEAL",   500, 50},
    {155,"ORAN BERRY",    300, 50},
    {17, "POTION",          0,100},
}};
} // namespace

RouteData refreshingField() noexcept {
    return {"REFRESHING FIELD",kItems.data(),kItems.size()};
}
} // namespace pwx::hgss
