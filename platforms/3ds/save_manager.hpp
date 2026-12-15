#pragma once
#include "pwx/session.hpp"
#include <functional>
namespace pwx::platform {
using BoxPreviewPixels=std::array<Shade,kSmallWidth*kSmallHeight>;
using BoxPreviewArt=std::function<bool(const Encounter&,BoxPreviewPixels&)>;
// False indicates that START or the system ended the application.
bool runSaveManager(const BoxPreviewArt& art={},const std::function<void(bool)>& music={});
}
