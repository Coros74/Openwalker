#include "pwx/encounter.hpp"

namespace pwx {
bool sameEncounter(const Encounter& a,const Encounter& b) noexcept {
    return a.species==b.species && a.level==b.level && a.heldItem==b.heldItem &&
        a.form==b.form && a.gender==b.gender && a.moves==b.moves &&
        a.minimumSteps==b.minimumSteps && a.chance==b.chance && a.shiny==b.shiny && a.fixedFacing==b.fixedFacing;
}
int encounterIndex(const SessionEncounters& entries,const Encounter& e) noexcept {
    if(e.species) for(std::size_t i=0;i<entries.size();++i)
        if(sameEncounter(entries[i],e)) return static_cast<int>(i);
    return -1;
}
bool validEncounters(const SessionEncounters& entries) noexcept {
    for (const auto& e : entries)
        if (!e.species || !e.level || e.chance > 100) return false;
    return true;
}
int chooseEncounter(const SessionEncounters& entries, std::uint32_t steps,
                    RandomSource& random) noexcept {
    const auto roll = random.next() % 100u;
    for (int i=0; i<3; ++i)
        if (steps >= entries[i].minimumSteps && roll < entries[i].chance) return i;
    return 2;
}
std::size_t CaptureInventory::count() const noexcept {
    std::size_t n=0;
    for (const auto& e : slots_) if (e.species) ++n;
    return n;
}
bool CaptureInventory::add(Encounter entry) noexcept {
    if (!entry.species) return false;
    for (auto& e : slots_) if (!e.species) { e=entry; return true; }
    return false;
}
bool CaptureInventory::replace(std::size_t i, Encounter entry) noexcept {
    if (i>=slots_.size() || !slots_[i].species || !entry.species) return false;
    slots_[i]=entry; return true;
}
}
