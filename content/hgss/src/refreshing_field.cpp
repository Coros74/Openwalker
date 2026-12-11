#include "pwx/hgss/routes.hpp"

namespace pwx::hgss {
RouteData refreshingField() noexcept { return courses()[0].route(); }
const EncounterPairs& refreshingFieldPairs() noexcept { return courses()[0].encounters; }
SessionEncounters refreshingFieldEncounters(std::uint32_t seed,std::uint8_t type1,std::uint8_t type2) noexcept {
    return selectEncounters(courses()[0],seed,type1,type2);
}
}
