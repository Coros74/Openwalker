#pragma once
#include "pwx/route.hpp"
#include "pwx/peer.hpp"
#include "pwx/walk_state.hpp"
#include <array>
#include <optional>
namespace pwx {

// Logical event values match the documented original local diary actions.
// No save-file or EEPROM representation is implied.
enum class DiaryAction : std::uint8_t {
    Empty=0, PeerGiftFirst=1, PeerGiftLast=10, DowsingItem=11, Captured=13, BattleFled=15, BattleDefeated=16,
    FollowerItem=17, FollowerWatts50=18, FollowerWatts20=19, FollowerWatts10=20,
    FollowerBored=21, GeneratedCompanion=23, WalkStarted=25, PeriodicSteps=27
};
constexpr bool peerDiaryAction(DiaryAction a) noexcept {return a>=DiaryAction::PeerGiftFirst && a<=DiaryAction::PeerGiftLast;}
constexpr std::size_t kDiarySlots=24, kDiaryRingSlots=23;
constexpr std::uint8_t kNoDiaryEncounter=255;
constexpr std::uint32_t kLifetimeStepCap=9999999, kElapsedHoursCap=9999999;
struct DiaryEntry {
    DiaryAction action=DiaryAction::Empty;
    std::optional<std::int64_t> time; // civil ordinal seconds, not firmware RTC
    std::uint32_t hourSteps=0, daySteps=0;
    std::uint16_t species=0;
    ItemId item=0;
    std::uint8_t form=0, gender=0, friendship=0, encounter=kNoDiaryEncounter;
    bool shiny=false, generated=false;
    PeerTrainer peer;
};
struct WalkDiary {
    std::array<DiaryEntry,kDiarySlots> entries{};
    std::uint8_t cursor=0;
    bool initialized=false;
    bool append(DiaryEntry entry) noexcept;
    void clearEntries() noexcept { entries={}; } // preserve cursor during autojoin
    bool valid(const WalkLimits& limits) const noexcept;
};
}
