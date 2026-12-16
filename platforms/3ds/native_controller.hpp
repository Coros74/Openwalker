#pragma once
#include <3ds.h>
#include "pwx/controller.hpp"

namespace pwx::platform {
// Keep the original three logical buttons. The extra D-pad directions
// are aliases only in walker mode, not in the full save-management screens.
inline std::optional<Button> walkerDirection(u32 keys,std::optional<Button> analog={}) noexcept {
    if(keys&KEY_DLEFT)return Button::Left;
    if(keys&KEY_DRIGHT)return Button::Right;
    if(keys&KEY_DDOWN)return Button::Left;
    if(keys&KEY_DUP)return Button::Right;
    return analog;
}
}
