#pragma once
#include <cstdint>
#include <optional>

namespace pwx::platform {
struct ThreeDSWifiAddress {
    std::uint32_t ipv4=0, netmask=0, broadcast=0; // host byte order
};
// Explicitly scoped SOC runtime. Create before LAN sockets; destroy them
// before exiting SOC. Never initialize it during the ordinary walking loop.
class ThreeDSWifi {
public:
    ~ThreeDSWifi();
    ThreeDSWifi()=default;
    ThreeDSWifi(const ThreeDSWifi&)=delete;
    ThreeDSWifi& operator=(const ThreeDSWifi&)=delete;
    bool open();
    std::optional<ThreeDSWifiAddress> address() const noexcept;
    void close() noexcept;
private:
    void* buffer_=nullptr;
    bool ready_=false;
};
}
