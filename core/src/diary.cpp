#include "pwx/diary.hpp"
namespace pwx {
namespace {
bool known(DiaryAction a) noexcept {
    if(peerDiaryAction(a)) return true;
    switch(a) {
    case DiaryAction::DowsingItem: case DiaryAction::Captured:
    case DiaryAction::BattleFled: case DiaryAction::BattleDefeated:
    case DiaryAction::FollowerItem: case DiaryAction::FollowerWatts50:
    case DiaryAction::FollowerWatts20: case DiaryAction::FollowerWatts10:
    case DiaryAction::FollowerBored: case DiaryAction::GeneratedCompanion:
    case DiaryAction::WalkStarted: case DiaryAction::PeriodicSteps: return true;
    default: return false;
    }
}
}
bool WalkDiary::append(DiaryEntry entry) noexcept {
    if(cursor>=kDiaryRingSlots || !known(entry.action)) return false;
    if(entry.action==DiaryAction::PeriodicSteps && entries[cursor].action!=DiaryAction::Empty) return false;
    if(entries[cursor].action==DiaryAction::WalkStarted)
        cursor=static_cast<std::uint8_t>((cursor+1)%kDiaryRingSlots);
    entries[cursor]=entry;
    cursor=static_cast<std::uint8_t>((cursor+1)%kDiaryRingSlots);
    initialized=true;
    return true;
}
bool WalkDiary::valid(const WalkLimits& limits) const noexcept {
    if(cursor>=kDiaryRingSlots || entries.back().action!=DiaryAction::Empty ||
       (!initialized && cursor)) return false;
    unsigned startMarkers=0;
    for(const auto& e:entries) {
        if(e.action==DiaryAction::Empty) {
            if(e.time || e.hourSteps || e.daySteps || e.species || e.item || e.form ||
                e.gender || e.friendship || e.encounter!=kNoDiaryEncounter || e.shiny || e.generated || !e.peer.empty()) return false;
            continue;
        }
        if(e.action==DiaryAction::WalkStarted && ++startMarkers>1) return false;
        if(e.action==DiaryAction::PeriodicSteps && !e.time) return false;
        if(!initialized || !known(e.action) || e.hourSteps>limits.hourlySteps || e.daySteps>limits.dailySteps) return false;
        if(e.time && (*e.time<static_cast<std::int64_t>(INT32_MIN)*86400 ||
            *e.time>static_cast<std::int64_t>(INT32_MAX)*86400+86399)) return false;
        if(peerDiaryAction(e.action)?!e.peer.valid():!e.peer.empty()) return false;
        const bool item=peerDiaryAction(e.action) || e.action==DiaryAction::DowsingItem || e.action==DiaryAction::FollowerItem;
        const bool encounter=e.action==DiaryAction::Captured || e.action==DiaryAction::BattleFled || e.action==DiaryAction::BattleDefeated;
        if(item!=(e.item!=0) || (encounter?e.encounter>=3:e.encounter!=kNoDiaryEncounter)) return false;
        if(e.action==DiaryAction::GeneratedCompanion && !e.generated) return false;
    }
    return true;
}
}
