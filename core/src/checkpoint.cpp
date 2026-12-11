#include "pwx/checkpoint.hpp"
#include <limits>
namespace pwx {
bool CompanionState::valid(bool walking) const noexcept {
    constexpr auto min=static_cast<std::int64_t>(INT32_MIN)*86400;
    constexpr auto max=static_cast<std::int64_t>(INT32_MAX)*86400+86399;
    return (!generated || walking) && socialSeconds<=kSocialCooldownSeconds &&
        companionSeconds<=kMaxCompanionSeconds &&
        (!lastSecond || (*lastSecond>=min && *lastSecond<=max));
}
bool validWalkState(const WalkState& w) noexcept {
    const auto& l=w.limits;
    if (!l.stepsPerWatt || w.rolloverHour>23 || w.stepRemainder>=l.stepsPerWatt ||
        w.steps>l.dailySteps || w.totalSteps>l.totalSteps || w.hourlySteps>l.hourlySteps ||
        w.watts>l.watts || w.days>l.days || w.elapsedHours>kElapsedHoursCap) return false;
    for(auto h:w.history) if(h>l.dailySteps) return false;
    if (w.latestTime && (w.latestTime->hour>23 || w.latestTime->minute>59 || w.latestTime->second>59)) return false;
    constexpr auto minDay=static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min());
    constexpr auto maxDay=static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max());
    if (w.lastActivityDay && (*w.lastActivityDay<minDay-1 || *w.lastActivityDay>maxDay)) return false;
    if (w.lastHour && (*w.lastHour<minDay*24 || *w.lastHour>maxDay*24+23)) return false;
    if (w.latestTime.has_value()!=w.lastHour.has_value() ||
        w.latestTime.has_value()!=w.lastActivityDay.has_value()) return false;
    if (w.latestTime) {
        const auto day=static_cast<std::int64_t>(w.latestTime->day);
        if (*w.lastHour<day*24+w.latestTime->hour ||
            *w.lastActivityDay<day-(w.latestTime->hour<w.rolloverHour?1:0)) return false;
    }
    return true;
}
}
