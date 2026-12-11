#pragma once
#include "pwx/route.hpp"
#include "pwx/encounter.hpp"

namespace pwx::hgss {

// First ordinary HGSS course. More courses will use this same interface.
RouteData refreshingField() noexcept;
const EncounterPairs& refreshingFieldPairs() noexcept;
// Match original HGSS host selection of one from each pair and favorable-type
// step reduction. Seed is the host's RTC seconds; adapters may supply already
// selected SessionEncounters instead.
SessionEncounters refreshingFieldEncounters(std::uint32_t seed,
                                            std::uint8_t type1=255,
                                            std::uint8_t type2=255) noexcept;

} // namespace pwx::hgss
