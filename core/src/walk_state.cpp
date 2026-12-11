#include "pwx/walk_state.hpp"
#include "pwx/diary.hpp"
#include <algorithm>
#include <limits>

namespace pwx {
namespace {
std::uint32_t capped(std::uint32_t current, std::uint64_t increase, std::uint32_t cap) noexcept {
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(cap, static_cast<std::uint64_t>(current) + increase));
}
}

void WalkState::addSteps(std::uint32_t count) noexcept {
    steps = capped(steps, count, limits.dailySteps);
    totalSteps = capped(totalSteps, count, limits.totalSteps);
    hourlySteps = capped(hourlySteps, count, limits.hourlySteps);
    // The partial watt is not reset at midnight or when a display cap is hit.
    const auto ratio = std::max<std::uint32_t>(1, limits.stepsPerWatt);
    const auto progress = static_cast<std::uint64_t>(stepRemainder % ratio) + count;
    watts = capped(watts, progress / ratio, limits.watts);
    stepRemainder = static_cast<std::uint32_t>(progress % ratio);
}

void WalkState::awardWatts(std::uint32_t count) noexcept {
    watts = capped(watts, count, limits.watts);
}

bool WalkState::spendWatts(std::uint32_t cost) noexcept {
    if (cost > watts) return false;
    watts -= cost;
    return true;
}

void WalkState::advanceDays(std::uint32_t count) noexcept {
    if (count == 0) return;
    // Shift retained days, inserting the last active day behind zero-step
    // missed days. A long period away is constant-time.
    if (count > history.size()) {
        history.fill(0);
    } else {
        for (std::size_t i = history.size(); i-- > count;)
            history[i] = history[i - count];
        for (std::size_t i = 0; i < count; ++i) history[i] = 0;
        history[count - 1] = steps;
    }
    steps = 0;
    days = capped(days, count, limits.days);
}

void WalkState::observeTime(ActivityTime time) noexcept {
    if (time.hour > 23 || time.minute > 59 || time.second > 59 || rolloverHour > 23) return;
    latestTime = time;
    const auto hour = static_cast<std::int64_t>(time.day) * 24 + time.hour;
    const auto day = static_cast<std::int64_t>(time.day) - (time.hour < rolloverHour ? 1 : 0);
    if (!lastHour) lastHour = hour;
    else if (hour > *lastHour) {
        if(totalSteps<kLifetimeStepCap) elapsedHours=capped(elapsedHours,static_cast<std::uint64_t>(hour-*lastHour),kElapsedHoursCap);
        hourlySteps = 0;
        lastHour = hour;
    }
    if (!lastActivityDay) lastActivityDay = day;
    else if (day > *lastActivityDay) {
        const auto gap = static_cast<std::uint64_t>(day - *lastActivityDay);
        advanceDays(static_cast<std::uint32_t>(std::min<std::uint64_t>(gap, std::numeric_limits<std::uint32_t>::max())));
        lastActivityDay = day;
    }
    // A backward clock correction updates the clock display but never
    // repeats a completed activity-day rollover or grants fresh step credit.
}
} // namespace pwx
