#pragma once
#include "asset_pack.hpp"
#include "pwx/session.hpp"
#include <cstdint>
#include <vector>
#include <string>
namespace pwx::platform {
// Returns true when the picker should close; error is populated for a
// failure before transfer. After preparation, resume via the host menu.
bool sendNativeWalk(const std::string& root,const NativeAssetPack& assets,
    const std::string& source,const std::vector<std::uint8_t>& reviewed,
    unsigned box,unsigned slot,unsigned course,std::string& error,const LocalWalkRules& rules={});
bool runNativeReceiveWalkResults(const std::string& root);
bool runNativeRemoteRecovery(const std::string& root);
}
