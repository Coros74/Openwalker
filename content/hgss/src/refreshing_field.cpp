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
constexpr EncounterPairs kPairs{{
    {115,"KANGASKHAN",8,0,0,1,{4,43,252,0},3000,50},
    {84,"DODUO",8,0,0,1,{64,45,98,0},2000,70},
    {29,"NIDORAN F",5,0,0,1,{45,10,0,0},500,75},
    {32,"NIDORAN M",5,0,0,0,{43,64,0,0},500,75},
    {16,"PIDGEY",5,0,0,0,{33,28,0,0},0,100},
    {161,"SENTRET",5,0,0,1,{10,193,111,0},0,100}
}};
} // namespace

RouteData refreshingField() noexcept {
    return {"REFRESHING FIELD",kItems.data(),kItems.size()};
}
const EncounterPairs& refreshingFieldPairs() noexcept { return kPairs; }
SessionEncounters refreshingFieldEncounters(std::uint32_t seed,std::uint8_t type1,std::uint8_t type2) noexcept {
    SessionEncounters selected{};
    const auto favored=[](std::uint8_t t) { return t==10 || t==6 || t==2; };
    for(std::size_t i=0;i<selected.size();++i) {
        seed=seed*UINT32_C(0x41C64E6D)+UINT32_C(0x6073);
        selected[i]=kPairs[2*i+((seed>>16)&1u)];
        if(favored(type1)||favored(type2)) selected[i].minimumSteps=selected[i].minimumSteps*75/100;
    }
    return selected;
}
} // namespace pwx::hgss
