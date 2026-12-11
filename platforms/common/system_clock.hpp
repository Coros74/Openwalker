#pragma once

#include "pwx/walk_state.hpp"
#include <ctime>

namespace pwx::platform {

// Seconds since local midnight, matching the HGSS host's RTC seed.
inline std::uint32_t localSeconds() noexcept {
    const auto time = std::time(nullptr);
    const auto* local = std::localtime(&time);
    if (!local || local->tm_hour<0 || local->tm_hour>23 ||
        local->tm_min<0 || local->tm_min>59 || local->tm_sec<0 || local->tm_sec>60) return 0;
    return static_cast<std::uint32_t>(local->tm_hour*3600 + local->tm_min*60 + local->tm_sec)%86400u;
}

class SystemClock final : public Clock {
public:
    std::optional<ActivityTime> now() override {
        const auto seconds = std::time(nullptr);
        const auto* local = std::localtime(&seconds);
        if (!local || local->tm_year < -1899) return std::nullopt;
        const auto year = static_cast<std::int64_t>(local->tm_year) + 1900;
        // Gregorian ordinal; consecutive civil days remain consecutive
        // across leap years and daylight-saving transitions.
        const auto prior = year - 1;
        const auto ordinal = 365 * prior + prior / 4 - prior / 100 + prior / 400 + local->tm_yday;
        if (ordinal > INT32_MAX || local->tm_hour < 0 || local->tm_hour > 23 ||
            local->tm_min < 0 || local->tm_min > 59 || local->tm_sec<0 || local->tm_sec>60) return std::nullopt;
        return ActivityTime{static_cast<std::int32_t>(ordinal),
                            static_cast<std::uint8_t>(local->tm_hour),
                            static_cast<std::uint8_t>(local->tm_min),
                            static_cast<std::uint8_t>(local->tm_sec>=60?59:local->tm_sec)};
    }
};

} // namespace pwx::platform
