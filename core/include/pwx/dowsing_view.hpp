#pragma once
#include "pwx/dowsing.hpp"
#include "pwx/framebuffer.hpp"

namespace pwx {
void drawDowsing(Framebuffer& out, const DowsingGame& game, RouteData route,
                 SpriteView background, const ItemInventory& inventory,int frame=0) noexcept;
void drawItemIcon(Framebuffer& out, int x, int y, ItemId item) noexcept;
} // namespace pwx
