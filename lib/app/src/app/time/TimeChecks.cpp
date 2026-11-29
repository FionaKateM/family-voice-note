#include "app/time/TimeChecks.h"

#include <algorithm>
#include <cstdio>

#include "app/time/TimeZones.h"

namespace fvb {

namespace {
constexpr uint16_t kMinutesInDay = 24 * 60;
}

bool isWithinDailyHours(uint16_t start, uint16_t end, uint16_t minute) {
    if (start >= kMinutesInDay || end >= kMinutesInDay || minute >= kMinutesInDay) return false;
    if (start == end) return false;
    if (start < end) return minute >= start && minute < end;
    return minute >= start || minute < end;  // crosses midnight
}

bool deviceLocalTime(const DeviceSettings& settings, const Clock& clock, LocalTime& out) {
    if (!clock.isTimeSet()) return false;
    return timezones::toLocal(settings.timezone(), clock.unixTime(), out);
}

bool isQuietHours(const DeviceSettings& settings, const Clock& clock) {
    QuietHoursInfo info;
    return quietHoursInfo(settings, clock, info);
}

bool quietHoursInfo(const DeviceSettings& settings, const Clock& clock, QuietHoursInfo& out) {
    if (!clock.isTimeSet()) return false;
    const int64_t nowUnix = clock.unixTime();

    // Pretending (/quiettest): until a given moment.
    if (settings.pretendQuietUntil() > nowUnix) {
        LocalTime until;
        if (!timezones::toLocal(settings.timezone(), settings.pretendQuietUntil(), until)) return false;
        out.endMinute = until.minuteOfDay();
        out.minutesLeft = static_cast<uint32_t>((settings.pretendQuietUntil() - nowUnix + 59) / 60);
        out.lengthMinutes = std::max(settings.pretendQuietLength(), out.minutesLeft);
        return true;
    }

    LocalTime now;
    if (!timezones::toLocal(settings.timezone(), nowUnix, now)) return false;
    const uint16_t start = settings.quietStart(), end = settings.quietEnd();
    if (!isWithinDailyHours(start, end, now.minuteOfDay())) return false;
    out.endMinute = end;
    out.lengthMinutes = (end + kMinutesInDay - start) % kMinutesInDay;
    // Whole minutes to go, counting the one we're in: at 06:59:30, 1 minute.
    const uint32_t secondsLeft = ((end + kMinutesInDay - now.minuteOfDay()) % kMinutesInDay) * 60 - now.second;
    out.minutesLeft = (secondsLeft + 59) / 60;
    return true;
}

int quietCountdownDots(const QuietHoursInfo& info) {
    const uint32_t countdown = std::min(info.lengthMinutes, kQuietCountdownMinutes);
    if (countdown == 0 || info.minutesLeft > countdown) return 0;
    // Each dot is a tenth of the countdown: lit while that much or more is left.
    const int lit = static_cast<int>((info.minutesLeft * kQuietCountdownDots + countdown - 1) / countdown);
    return std::max(1, std::min(kQuietCountdownDots, lit));
}

bool isContactAsleep(const Contact& contact, int64_t unixTime) {
    LocalTime theirs;
    if (!timezones::toLocal(contact.timezone, unixTime, theirs)) return false;
    return isWithinDailyHours(contact.sleepStart, contact.sleepEnd, theirs.minuteOfDay());
}

bool isContactAsleep(const Contact& contact, const Clock& clock) {
    if (!clock.isTimeSet()) return false;
    return isContactAsleep(contact, clock.unixTime());
}

QuietHoursWatcher::Change QuietHoursWatcher::update(bool quietNow) {
    const State next = quietNow ? State::Quiet : State::Awake;
    const State before = state_;
    state_ = next;
    if (before == next) return Change::None;
    if (next == State::Quiet) return Change::Started;
    return before == State::Unknown ? Change::None : Change::Ended;
}

std::string formatHourMinute(uint16_t minuteOfDay) {
    char text[8];
    std::snprintf(text, sizeof(text), "%02u:%02u", static_cast<unsigned>((minuteOfDay / 60) % 24),
                  static_cast<unsigned>(minuteOfDay % 60));
    return text;
}

std::string formatHourMinute(const LocalTime& time) { return formatHourMinute(time.minuteOfDay()); }

std::string weekdayName(int weekday) {
    static const char* names[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    if (weekday < 0 || weekday > 6) return "";
    return names[weekday];
}

std::string monthName(int month) {
    static const char* names[] = {"January", "February", "March",     "April",   "May",      "June",
                                  "July",    "August",   "September", "October", "November", "December"};
    if (month < 1 || month > 12) return "";
    return names[month - 1];
}

}  // namespace fvb
