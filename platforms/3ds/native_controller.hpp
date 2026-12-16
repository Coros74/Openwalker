#pragma once
#include <3ds.h>
#include "pwx/controller.hpp"

namespace pwx::platform {
// The upper walker accepts horizontal movement. The vertical D-pad is
// reserved for the lower home menu.
inline std::optional<Button> walkerDirection(u32 keys,std::optional<Button> analog={}) noexcept {
    if(keys&KEY_DLEFT)return Button::Left;
    if(keys&KEY_DRIGHT)return Button::Right;
    return analog;
}
}
