#pragma once
#include "pwx/radar.hpp"
#include "pwx/battle.hpp"
#include "pwx/framebuffer.hpp"
namespace pwx {
void drawRadar(Framebuffer& out, const RadarGame& game,int frame=0) noexcept;
void drawBattle(Framebuffer& out, const BattleGame& game, SpriteView player,
                const CaptureInventory& inventory, SpriteView playerSmall={},
                const std::array<SpriteView,3>& wild={},const SessionEncounters& entries={}) noexcept;
void drawBattleIntro(Framebuffer& out,const RadarGame& radar,const BattleGame& battle,
    std::uint32_t elapsedMs,int frame,SpriteView player,SpriteView playerSmall,
    const std::array<SpriteView,3>& wild,const SessionEncounters& entries) noexcept;
void drawEncounterIcon(Framebuffer& out, int x, int y, const Encounter& e) noexcept;
}
