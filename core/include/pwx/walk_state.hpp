#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace pwx {

constexpr std::uint32_t kStepsPerWatt = 20;
constexpr std::size_t kHistoryDays = 7;

// Original-device defaults. Other game content packs can supply their own
// limits later without changing the clock or the platform interfaces.
struct WalkLimits {
    std::uint32_t dailySteps = 99999;
    std::uint32_t hourlySteps = 9999;
    std::uint32_t totalSteps = 9999999;
    std::uint32_t watts = 9999;
    std::uint32_t days = 9999;
    std::uint32_t stepsPerWatt = kStepsPerWatt;
};

// Platform-supplied local calendar day (continuous ordinal), clock hour and
// minute. No wall clock, timezone or system date API in the core.
struct ActivityTime {
    std::int32_t day = 0;
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::uint8_t second = 0;
};

class Clock {
public:
    virtual ~Clock() = default;
    virtual std::optional<ActivityTime> now() = 0;
};

struct WalkState {
    std::uint32_t steps = 0; // today, not lifetime
    std::uint32_t watts = 0;
    std::uint32_t stepRemainder = 0;
    std::uint32_t totalSteps = 0;
    std::uint32_t hourlySteps = 0;
    std::uint32_t days = 0;
    std::uint32_t elapsedHours = 0;
    std::array<std::uint32_t, kHistoryDays> history{}; // yesterday first
    WalkLimits limits{};
    std::uint8_t rolloverHour = 0;
    std::optional<ActivityTime> latestTime;
    std::optional<std::int64_t> lastHour;
    std::optional<std::int64_t> lastActivityDay;

    void addSteps(std::uint32_t count) noexcept;
    void awardWatts(std::uint32_t count) noexcept;
    bool spendWatts(std::uint32_t cost) noexcept;
    void advanceDays(std::uint32_t count) noexcept;
    void observeTime(ActivityTime time) noexcept;
};

} // namespace pwx
