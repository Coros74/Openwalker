#pragma once
#include "pwx/radar.hpp"
#include "pwx/battle.hpp"
#include "pwx/framebuffer.hpp"
namespace pwx {
void drawRadar(Framebuffer& out, const RadarGame& game) noexcept;
void drawBattle(Framebuffer& out, const BattleGame& game, SpriteView player,
                const CaptureInventory& inventory) noexcept;
void drawEncounterIcon(Framebuffer& out, int x, int y, const Encounter& e) noexcept;
}
