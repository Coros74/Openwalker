#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pwx::desktop {
struct LanInterface {
    std::string name;
    std::uint32_t address,mask,broadcast; // host byte order
};
// Local adapter enumeration only. Does not open listeners, discover peers
// or transmit packets. The frontend chooses the user's intended adapter.
std::vector<LanInterface> localLanInterfaces();
}
