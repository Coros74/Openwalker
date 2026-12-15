#pragma once
#include "pwx/session.hpp"
#include <functional>
#include <vector>
namespace pwx::platform {
using BoxPreviewPixels=std::array<Shade,kSmallWidth*kSmallHeight>;
using BoxPreviewArt=std::function<bool(const Encounter&,BoxPreviewPixels&)>;
using SaveSelection=std::function<bool(const std::string&,const std::vector<std::uint8_t>&,unsigned,unsigned,unsigned,std::string&)>;
using SaveSource=std::function<bool(const std::string&,const std::vector<std::uint8_t>&,std::string&)>;
bool runSaveSourcePicker(const SaveSource& source);
// False indicates that START or the system ended the application.
bool runSaveManager(const BoxPreviewArt& art={},const std::function<void(bool)>& music={},const SaveSelection& selected={});
}
