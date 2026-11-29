// Time zones, daylight saving, quiet hours and the asleep check, using fake times.

#include <unity.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include "app/storage/DeviceSettings.h"
#include "app/storage/People.h"
#include "app/time/PosixTimeZone.h"
#include "app/time/TimeChecks.h"
#include "app/time/TimeZones.h"
#include "fakes/Fakes.h"

using namespace fvb;
using fvb::fakes::FakeClock;
using fvb::fakes::FakeSettingsStore;

void setUp() {}
void tearDown() {}

// Moments in UTC, seconds since 1970.
static const int64_t kNewYear2026 = 1767225600;      // 2026-01-01 00:00
static const int64_t kUkClocksForward = 1774746000;  // 2026-03-29 01:00
static const int64_t kUkClocksBack = 1792890000;     // 2026-10-25 01:00
static const int64_t kSydneyClocksBack = 1775318400; // 2026-04-04 16:00 (05 April 03:00 local)
static const int64_t kSydneyForward = 1791043200;    // 2026-10-03 16:00 (04 October 02:00 local)
static const int64_t kUsForward = 1772953200;        // 2026-03-08 07:00 (02:00 in New York)
static const int64_t kUsBack = 1793512800;           // 2026-11-01 06:00 (02:00 daylight time)
static const int64_t kMidJuly = 1784116800;          // 2026-07-15 12:00
static const int64_t kLeapDay = 1835438400;          // 2028-02-29 12:00

static int64_t at(int year, int month, int day, int hour, int minute) {
    return civil::daysFromDate(year, month, day) * 86400 + hour * 3600 + minute * 60;
}

static PosixTimeZone rule(const char* text) {
    PosixTimeZone z;
    TEST_ASSERT_TRUE_MESSAGE(PosixTimeZone::parse(text, z), text);
    return z;
}

// ---- Dates ----

void test_dates_round_trip() {
    TEST_ASSERT_EQUAL_INT64(0, civil::daysFromDate(1970, 1, 1));
    TEST_ASSERT_EQUAL_INT64(kNewYear2026 / 86400, civil::daysFromDate(2026, 1, 1));
    TEST_ASSERT_EQUAL_INT64(kLeapDay, at(2028, 2, 29, 12, 0));
    TEST_ASSERT_EQUAL(4, civil::weekdayFromDays(0));                              // Thursday
    TEST_ASSERT_EQUAL(0, civil::weekdayFromDays(civil::daysFromDate(2026, 3, 29)));  // Sunday
    for (int64_t d = -1000; d < 100000; d += 37) {
        int y, m, day;
        civil::dateFromDays(d, y, m, day);
        TEST_ASSERT_EQUAL_INT64(d, civil::daysFromDate(y, m, day));
    }
    const LocalTime t = civil::split(kLeapDay + 3 * 3600 + 25 * 60 + 9);
    TEST_ASSERT_EQUAL(2028, t.year);
    TEST_ASSERT_EQUAL(2, t.month);
    TEST_ASSERT_EQUAL(29, t.day);
    TEST_ASSERT_EQUAL(15, t.hour);
    TEST_ASSERT_EQUAL(25, t.minute);
    TEST_ASSERT_EQUAL(9, t.second);
    TEST_ASSERT_EQUAL(2, t.weekday);  // Tuesday
}

// ---- POSIX rules ----

void test_uk_daylight_saving() {
    const PosixTimeZone uk = rule("GMT0BST,M3.5.0/1,M10.5.0");
    TEST_ASSERT_TRUE(uk.hasDaylightSaving());
    TEST_ASSERT_EQUAL(0, uk.utcOffsetAt(kNewYear2026));
    TEST_ASSERT_EQUAL(0, uk.utcOffsetAt(kUkClocksForward - 1));
    TEST_ASSERT_EQUAL(3600, uk.utcOffsetAt(kUkClocksForward));
    TEST_ASSERT_EQUAL(3600, uk.utcOffsetAt(kMidJuly));
    TEST_ASSERT_EQUAL(3600, uk.utcOffsetAt(kUkClocksBack - 1));
    TEST_ASSERT_EQUAL(0, uk.utcOffsetAt(kUkClocksBack));

    // 00:59:59 GMT, then the clocks jump to 02:00 BST.
    LocalTime before = uk.toLocal(kUkClocksForward - 1);
    LocalTime after = uk.toLocal(kUkClocksForward);
    TEST_ASSERT_EQUAL(0, before.hour);
    TEST_ASSERT_FALSE(before.daylightSaving);
    TEST_ASSERT_EQUAL(2, after.hour);
    TEST_ASSERT_EQUAL(0, after.minute);
    TEST_ASSERT_TRUE(after.daylightSaving);
}

void test_us_daylight_saving() {
    const PosixTimeZone ny = rule("EST5EDT,M3.2.0,M11.1.0");
    TEST_ASSERT_EQUAL(-5 * 3600, ny.utcOffsetAt(kUsForward - 1));
    TEST_ASSERT_EQUAL(-4 * 3600, ny.utcOffsetAt(kUsForward));
    TEST_ASSERT_EQUAL(-4 * 3600, ny.utcOffsetAt(kUsBack - 1));
    TEST_ASSERT_EQUAL(-5 * 3600, ny.utcOffsetAt(kUsBack));
    const LocalTime t = ny.toLocal(kMidJuly);
    TEST_ASSERT_EQUAL(8, t.hour);
    TEST_ASSERT_EQUAL(15, t.day);
}

void test_southern_hemisphere_daylight_saving_crosses_new_year() {
    const PosixTimeZone sydney = rule("AEST-10AEDT,M10.1.0,M4.1.0/3");
    TEST_ASSERT_EQUAL(11 * 3600, sydney.utcOffsetAt(kNewYear2026));
    TEST_ASSERT_EQUAL(11 * 3600, sydney.utcOffsetAt(kSydneyClocksBack - 1));
    TEST_ASSERT_EQUAL(10 * 3600, sydney.utcOffsetAt(kSydneyClocksBack));
    TEST_ASSERT_EQUAL(10 * 3600, sydney.utcOffsetAt(kMidJuly));
    TEST_ASSERT_EQUAL(10 * 3600, sydney.utcOffsetAt(kSydneyForward - 1));
    TEST_ASSERT_EQUAL(11 * 3600, sydney.utcOffsetAt(kSydneyForward));
    TEST_ASSERT_EQUAL(11 * 3600, sydney.utcOffsetAt(at(2026, 12, 31, 23, 0)));
}

void test_half_hour_and_odd_offsets() {
    const LocalTime india = rule("IST-5:30").toLocal(kMidJuly);
    TEST_ASSERT_EQUAL(17, india.hour);
    TEST_ASSERT_EQUAL(30, india.minute);
    TEST_ASSERT_FALSE(india.daylightSaving);

    TEST_ASSERT_EQUAL(-(3 * 3600 + 30 * 60), rule("NST3:30NDT,M3.2.0,M11.1.0").utcOffsetAt(kNewYear2026));
    TEST_ASSERT_EQUAL(8 * 3600 + 45 * 60, rule("<+0845>-8:45").utcOffsetAt(kMidJuly));

    // Lord Howe Island only moves its clocks by half an hour.
    const PosixTimeZone lordHowe = rule("<+1030>-10:30<+11>-11,M10.1.0,M4.1.0");
    TEST_ASSERT_EQUAL(11 * 3600, lordHowe.utcOffsetAt(kNewYear2026));
    TEST_ASSERT_EQUAL(10 * 3600 + 1800, lordHowe.utcOffsetAt(kMidJuly));
}

void test_rules_with_unusual_change_times() {
    // Greenland style: change at -1:00 local, i.e. 23:00 the day before.
    const PosixTimeZone nuuk = rule("<-02>2<-01>,M3.5.0/-1,M10.5.0/0");
    TEST_ASSERT_EQUAL(-2 * 3600, nuuk.utcOffsetAt(at(2026, 3, 29, 0, 59)));
    TEST_ASSERT_EQUAL(-1 * 3600, nuuk.utcOffsetAt(at(2026, 3, 29, 1, 0)));
    // And back at 00:00 local on the last Sunday in October: 01:00 UTC, the
    // same moment as Europe.
    TEST_ASSERT_EQUAL(-1 * 3600, nuuk.utcOffsetAt(at(2026, 10, 25, 0, 59)));
    TEST_ASSERT_EQUAL(-2 * 3600, nuuk.utcOffsetAt(at(2026, 10, 25, 1, 0)));
    // Israel style: change at 26:00 on a Thursday, which is 02:00 on the Friday.
    const PosixTimeZone israel = rule("IST-2IDT,M3.4.4/26,M10.5.0");
    TEST_ASSERT_EQUAL(2 * 3600, israel.utcOffsetAt(at(2026, 3, 26, 23, 59)));
    TEST_ASSERT_EQUAL(3 * 3600, israel.utcOffsetAt(at(2026, 3, 27, 0, 0)));
    // Day numbers: J60 is always 1 March; 59 is 29 February in a leap year.
    const PosixTimeZone julian = rule("AAA0BBB,J60/0,J300/0");
    TEST_ASSERT_EQUAL(0, julian.utcOffsetAt(at(2028, 2, 29, 23, 59)));
    TEST_ASSERT_EQUAL(3600, julian.utcOffsetAt(at(2028, 3, 1, 0, 0)));
    const PosixTimeZone zeroBased = rule("AAA0BBB,59/0,299/0");
    TEST_ASSERT_EQUAL(3600, zeroBased.utcOffsetAt(at(2028, 2, 29, 0, 0)));
    TEST_ASSERT_EQUAL(0, zeroBased.utcOffsetAt(at(2027, 2, 28, 23, 59)));
    TEST_ASSERT_EQUAL(3600, zeroBased.utcOffsetAt(at(2027, 3, 1, 0, 0)));
}

void test_bad_rules_are_refused() {
    PosixTimeZone z;
    const char* bad[] = {"", "GM0", "GMT", "GMT+", "<+05", "GMT0BST", "GMT0BST,M3.5.0", "GMT0BST,M13.5.0,M10.5.0",
                         "GMT0BST,M3.6.0,M10.5.0", "GMT0BST,M3.5.7,M10.5.0", "GMT0BST,J0,J100", "GMT0 junk",
                         "GMT200"};
    for (const char* text : bad) TEST_ASSERT_FALSE_MESSAGE(PosixTimeZone::parse(text, z), text);
}

// Every rule in the built-in table is compared with the laptop's C library, which
// reads the same POSIX strings, every 3 hours for 4 years and either side of
// every change.
//
// Some C libraries can't read every rule. The Mac's can't read a negative
// change time, such as Greenland's "M3.5.0/-1" (23:00 the day before), so it
// quietly uses UTC instead. That's the C library, not our table: tzdata itself
// uses that rule, and glibc on Linux (GitHub Actions) reads it. When that
// happens the zone is checked against the computer's own zone file instead:
//   - same rule as our table: our answers must match the zone file's.
//   - a different rule, and this computer's tzdata is the same release as our
//     table or newer: our table is wrong or out of date. That fails.
//   - a different rule, and this computer's tzdata is older than our table (or
//     its release can't be found): it can't be checked here, so it's skipped
//     with a note. GitHub Actions still checks it.
// A C library that reads the rule and gets a different answer from ours is
// always a failure.

namespace {

// The C library's answer for `t` with TZ set to `tz`. `understood` is false if
// it fell back to UTC because it couldn't read `tz`.
int32_t cOffset(int64_t t, bool& understood, const char* rule) {
    const time_t tt = static_cast<time_t>(t);
    struct tm theirs;
    localtime_r(&tt, &theirs);
    understood = !(theirs.tm_zone != nullptr && std::strcmp(theirs.tm_zone, "UTC") == 0 &&
                   std::strstr(rule, "UTC") == nullptr);
    return static_cast<int32_t>(theirs.tm_gmtoff);
}

struct Comparison {
    bool understood = true;  // false: the C library couldn't read the rule
    bool same = true;
    int64_t at = 0;
    int32_t ours = 0;
    int32_t theirs = 0;
};

// Compares `ours` with the C library given TZ=`tz`, from `from` to `to`.
Comparison compareWithCLibrary(const PosixTimeZone& ours, const char* tz, const char* rule, int64_t from,
                               int64_t to) {
    setenv("TZ", tz, 1);
    tzset();
    Comparison c;
    auto check = [&](int64_t t) {
        bool understood = true;
        const int32_t theirs = cOffset(t, understood, rule);
        if (!understood) c.understood = false;
        if (c.same && ours.utcOffsetAt(t) != theirs) {
            c.same = false;
            c.at = t;
            c.ours = ours.utcOffsetAt(t);
            c.theirs = theirs;
        }
    };
    int32_t previous = ours.utcOffsetAt(from);
    for (int64_t t = from; t < to; t += 3 * 3600) {
        check(t);
        const int32_t now = ours.utcOffsetAt(t);
        if (now != previous) {
            // Find the exact second of the change and check both sides of it.
            int64_t lo = t - 3 * 3600, hi = t;
            while (hi - lo > 1) {
                const int64_t mid = (lo + hi) / 2;
                (ours.utcOffsetAt(mid) == previous ? lo : hi) = mid;
            }
            check(lo);
            check(hi);
            previous = now;
        }
    }
    return c;
}

// The rule at the end of this computer's zone file for `name`, or "" if
// there isn't one.
std::string zoneFileRule(const char* name) {
    const char* dir = std::getenv("TZDIR");
    const std::string path = std::string(dir ? dir : "/usr/share/zoneinfo") + "/" + name;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return "";
    std::string data;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);
    std::fclose(f);
    if (data.compare(0, 4, "TZif") != 0) return "";
    while (!data.empty() && data.back() == '\n') data.pop_back();
    const size_t line = data.rfind('\n');
    return line == std::string::npos ? "" : data.substr(line + 1);
}

// The tzdata release on this computer, such as "2026f", or "" if it can't be
// found. The Mac keeps it in +VERSION; Linux in the first line of tzdata.zi.
std::string computerTzdataVersion() {
    const char* dir = std::getenv("TZDIR");
    const std::string base = dir ? dir : "/usr/share/zoneinfo";
    char line[64] = {};
    if (FILE* f = std::fopen((base + "/+VERSION").c_str(), "r")) {
        const bool got = std::fgets(line, sizeof(line), f) != nullptr;
        std::fclose(f);
        if (got) return std::string(line, std::strcspn(line, " \r\n"));
    }
    if (FILE* f = std::fopen((base + "/tzdata.zi").c_str(), "r")) {
        const bool got = std::fgets(line, sizeof(line), f) != nullptr;
        std::fclose(f);
        if (got && std::strncmp(line, "# version ", 10) == 0) return std::string(line + 10, std::strcspn(line + 10, " \r\n"));
    }
    return "";
}

void failWith(const char* zone, const char* against, const Comparison& c) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), "%s at %lld: ours %d, C library (%s) %d", zone, static_cast<long long>(c.at),
                  c.ours, against, c.theirs);
    TEST_FAIL_MESSAGE(msg);
}

}  // namespace

void test_every_built_in_rule_matches_the_c_library() {
    const char* savedTz = std::getenv("TZ");
    const std::string saved = savedTz ? savedTz : "";
    const int64_t from = at(2027, 1, 1, 0, 0);
    const int64_t to = at(2031, 1, 1, 0, 0);
    for (size_t i = 0; i < tzdata::kZoneCount; ++i) {
        const TimeZoneInfo& zone = tzdata::kZones[i];
        PosixTimeZone ours;
        TEST_ASSERT_TRUE_MESSAGE(PosixTimeZone::parse(zone.rule, ours), zone.name);

        // A leading ':' would mean a file name; without one the C library reads the rule itself.
        const Comparison byRule = compareWithCLibrary(ours, zone.rule, zone.rule, from, to);
        if (byRule.understood) {
            if (!byRule.same) failWith(zone.name, "rule", byRule);
            continue;
        }

        // This C library can't read the rule. Use the zone file, if it has the same rule.
        const std::string fileRule = zoneFileRule(zone.name);
        char note[240];
        if (fileRule != zone.rule) {
            // Releases are named year then letter (2026e, 2026f), so they sort as text.
            const std::string version = computerTzdataVersion();
            if (!version.empty() && version >= tzdata::kVersion) {
                std::snprintf(note, sizeof(note), "%s: our table (tzdata %s) has \"%s\", but tzdata %s has \"%s\"",
                              zone.name, tzdata::kVersion, zone.rule, version.c_str(), fileRule.c_str());
                TEST_FAIL_MESSAGE(note);
            }
            std::snprintf(note, sizeof(note),
                          "%s not checked on this computer: its C library can't read the rule, and its tzdata (%s) "
                          "is older than our table's (%s). GitHub Actions checks it.",
                          zone.name, version.empty() ? "release unknown" : version.c_str(), tzdata::kVersion);
            TEST_MESSAGE(note);
            continue;
        }
        const std::string file = std::string(":") + zone.name;
        const Comparison byFile = compareWithCLibrary(ours, file.c_str(), zone.rule, from, to);
        if (!byFile.understood || !byFile.same) failWith(zone.name, "zone file", byFile);
        std::snprintf(note, sizeof(note),
                      "%s checked against this computer's zone file: its C library can't read the rule as text.",
                      zone.name);
        TEST_MESSAGE(note);
    }
    if (savedTz) {
        setenv("TZ", saved.c_str(), 1);
    } else {
        unsetenv("TZ");
    }
    tzset();
}

// ---- The built-in table ----

void test_table_lookups() {
    const TimeZoneInfo* london = timezones::find("Europe/London");
    TEST_ASSERT_NOT_NULL(london);
    TEST_ASSERT_EQUAL_STRING("London", london->city);
    TEST_ASSERT_EQUAL_STRING("GB", london->country);
    TEST_ASSERT_EQUAL_STRING("United Kingdom", timezones::countryOf(*london)->name);

    // Old and alternative names lead to the entry that behaves the same.
    TEST_ASSERT_EQUAL_STRING("Europe/Kyiv", timezones::find("Europe/Kiev")->name);
    TEST_ASSERT_EQUAL_STRING("America/New_York", timezones::find("America/Detroit")->name);
    TEST_ASSERT_EQUAL_STRING("America/New_York", timezones::find("US/Eastern")->name);
    TEST_ASSERT_EQUAL_STRING("Asia/Kolkata", timezones::find("Asia/Calcutta")->name);
    TEST_ASSERT_EQUAL_STRING("Australia/Sydney", timezones::find("Australia/Melbourne")->name);
    TEST_ASSERT_NULL(timezones::find(""));
    TEST_ASSERT_NULL(timezones::find("Mars/Olympus_Mons"));
    TEST_ASSERT_NULL(timezones::find("europe/london"));

    TEST_ASSERT_EQUAL_STRING("Spain", timezones::findCountry("es")->name);
    TEST_ASSERT_NULL(timezones::findCountry("ZZ"));
    TEST_ASSERT_NULL(timezones::findCountry("GBR"));
}

void test_countries_and_cities_for_the_picker() {
    const auto all = timezones::countries();
    TEST_ASSERT_TRUE(all.size() > 240);
    for (size_t i = 1; i < all.size(); ++i) {
        TEST_ASSERT_TRUE_MESSAGE(std::strcmp(all[i - 1]->name, all[i]->name) < 0, all[i]->name);
    }
    // Every country has at least one zone, and every zone points back at its country.
    for (const CountryInfo* c : all) {
        const auto zones = timezones::zonesIn(*c);
        TEST_ASSERT_TRUE_MESSAGE(!zones.empty(), c->name);
        for (const TimeZoneInfo* z : zones) TEST_ASSERT_EQUAL_STRING(c->code, z->country);
    }
    // Most countries need no city question.
    const TimeZoneInfo* france = timezones::onlyZoneIn(*timezones::findCountry("FR"));
    TEST_ASSERT_NOT_NULL(france);
    TEST_ASSERT_EQUAL_STRING("Europe/Paris", france->name);

    // Big countries list one city per set of clock rules, not every IANA zone.
    const CountryInfo* us = timezones::findCountry("US");
    TEST_ASSERT_NULL(timezones::onlyZoneIn(*us));
    const auto usZones = timezones::zonesIn(*us);
    TEST_ASSERT_TRUE(usZones.size() >= 6 && usZones.size() <= 10);
    bool hasChicago = false;
    for (const TimeZoneInfo* z : usZones) hasChicago = hasChicago || std::string(z->city) == "Chicago";
    TEST_ASSERT_TRUE(hasChicago);
    // Well-known cities are used for the name.
    bool hasSydney = false;
    for (const TimeZoneInfo* z : timezones::zonesIn(*timezones::findCountry("AU"))) {
        hasSydney = hasSydney || std::string(z->city) == "Sydney";
    }
    TEST_ASSERT_TRUE(hasSydney);
}

void test_aliases_are_sorted_and_point_at_real_zones() {
    for (size_t i = 0; i < tzdata::kAliasCount; ++i) {
        TEST_ASSERT_TRUE(tzdata::kAliases[i].zone < tzdata::kZoneCount);
        if (i > 0) TEST_ASSERT_TRUE(std::strcmp(tzdata::kAliases[i - 1].name, tzdata::kAliases[i].name) < 0);
        TEST_ASSERT_EQUAL_PTR(&tzdata::kZones[tzdata::kAliases[i].zone], timezones::find(tzdata::kAliases[i].name));
    }
    TEST_ASSERT_TRUE(std::strlen(timezones::dataVersion()) >= 5);
}

void test_local_time_by_zone_name() {
    LocalTime t;
    TEST_ASSERT_TRUE(timezones::toLocal("Europe/London", kMidJuly, t));
    TEST_ASSERT_EQUAL(13, t.hour);
    TEST_ASSERT_TRUE(t.daylightSaving);
    TEST_ASSERT_TRUE(timezones::toLocal("Pacific/Auckland", kMidJuly, t));
    TEST_ASSERT_EQUAL(16, t.day);
    TEST_ASSERT_EQUAL(0, t.hour);
    t.hour = 99;
    TEST_ASSERT_FALSE(timezones::toLocal("Nowhere/Special", kMidJuly, t));
    TEST_ASSERT_EQUAL(99, t.hour);
}

void test_device_timezone_setting_uses_the_table() {
    FakeSettingsStore store;
    DeviceSettings s(store);
    TEST_ASSERT_FALSE(s.setTimezone("Not/AZone"));
    TEST_ASSERT_FALSE(s.setTimezone(""));
    TEST_ASSERT_EQUAL_STRING("", s.timezone().c_str());
    TEST_ASSERT_TRUE(s.setTimezone("Europe/Kiev"));
    TEST_ASSERT_EQUAL_STRING("Europe/Kyiv", s.timezone().c_str());
}

// ---- Daily windows ----

void test_daily_hours_within_one_day() {
    TEST_ASSERT_FALSE(isWithinDailyHours(9 * 60, 17 * 60, 9 * 60 - 1));
    TEST_ASSERT_TRUE(isWithinDailyHours(9 * 60, 17 * 60, 9 * 60));
    TEST_ASSERT_TRUE(isWithinDailyHours(9 * 60, 17 * 60, 17 * 60 - 1));
    TEST_ASSERT_FALSE(isWithinDailyHours(9 * 60, 17 * 60, 17 * 60));
}

void test_daily_hours_crossing_midnight() {
    const uint16_t start = 19 * 60, end = 7 * 60;
    TEST_ASSERT_FALSE(isWithinDailyHours(start, end, 18 * 60 + 59));
    TEST_ASSERT_TRUE(isWithinDailyHours(start, end, 19 * 60));
    TEST_ASSERT_TRUE(isWithinDailyHours(start, end, 23 * 60 + 59));
    TEST_ASSERT_TRUE(isWithinDailyHours(start, end, 0));
    TEST_ASSERT_TRUE(isWithinDailyHours(start, end, 6 * 60 + 59));
    TEST_ASSERT_FALSE(isWithinDailyHours(start, end, 7 * 60));
    TEST_ASSERT_FALSE(isWithinDailyHours(start, end, 12 * 60));
}

void test_daily_hours_edge_cases() {
    // Same start and end means no window at all.
    for (uint16_t m = 0; m < 24 * 60; m += 30) TEST_ASSERT_FALSE(isWithinDailyHours(8 * 60, 8 * 60, m));
    // Starting at midnight.
    TEST_ASSERT_TRUE(isWithinDailyHours(0, 6 * 60, 0));
    TEST_ASSERT_FALSE(isWithinDailyHours(0, 6 * 60, 23 * 60 + 59));
    // Nonsense values are never "within".
    TEST_ASSERT_FALSE(isWithinDailyHours(24 * 60, 6 * 60, 0));
    TEST_ASSERT_FALSE(isWithinDailyHours(22 * 60, 6 * 60, 24 * 60));
}

// ---- Quiet hours ----

void test_quiet_hours_use_the_box_timezone() {
    FakeSettingsStore store;
    DeviceSettings settings(store);
    FakeClock clock;
    clock.timeSet = true;
    TEST_ASSERT_TRUE(settings.setTimezone("Europe/London"));  // default quiet hours 19:00 to 07:00

    clock.unixSeconds = at(2026, 7, 15, 17, 59);  // 18:59 BST
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 7, 15, 18, 0);  // 19:00 BST
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 7, 16, 5, 59);  // 06:59 BST next day
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 7, 16, 6, 0);  // 07:00 BST
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));

    // In winter the same UTC time is an hour earlier on the wall clock.
    clock.unixSeconds = at(2026, 12, 15, 18, 30);  // 18:30 GMT
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 12, 15, 19, 0);
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));

    // Somewhere else entirely.
    TEST_ASSERT_TRUE(settings.setTimezone("Asia/Tokyo"));
    TEST_ASSERT_TRUE(settings.setQuietHours(20 * 60, 6 * 60 + 30));
    clock.unixSeconds = at(2026, 7, 15, 11, 0);  // 20:00 in Tokyo
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 7, 15, 21, 30);  // 06:30 in Tokyo
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));

    LocalTime local;
    TEST_ASSERT_TRUE(deviceLocalTime(settings, clock, local));
    TEST_ASSERT_EQUAL(6, local.hour);
    TEST_ASSERT_EQUAL(16, local.day);
}

void test_quiet_hours_across_the_clocks_changing() {
    FakeSettingsStore store;
    DeviceSettings settings(store);
    FakeClock clock;
    clock.timeSet = true;
    TEST_ASSERT_TRUE(settings.setTimezone("Europe/London"));
    TEST_ASSERT_TRUE(settings.setQuietHours(19 * 60, 7 * 60));
    // The night the clocks go forward: 06:30 GMT would be 07:30 BST, so it's over.
    clock.unixSeconds = at(2026, 3, 29, 5, 59);  // 06:59 BST
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 3, 29, 6, 0);  // 07:00 BST
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));
    // The night they go back.
    clock.unixSeconds = at(2026, 10, 25, 6, 59);  // 06:59 GMT
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    clock.unixSeconds = at(2026, 10, 25, 7, 0);
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));
}

void test_not_quiet_when_time_or_timezone_unknown() {
    FakeSettingsStore store;
    DeviceSettings settings(store);
    FakeClock clock;
    clock.unixSeconds = at(2026, 7, 15, 23, 0);
    clock.timeSet = true;
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));  // no timezone yet
    TEST_ASSERT_TRUE(settings.setTimezone("Europe/London"));
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    clock.timeSet = false;
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));  // clock not set from the internet yet
    LocalTime local;
    TEST_ASSERT_FALSE(deviceLocalTime(settings, clock, local));
}

void test_quiet_hours_off_when_start_equals_end() {
    FakeSettingsStore store;
    DeviceSettings settings(store);
    FakeClock clock;
    clock.timeSet = true;
    TEST_ASSERT_TRUE(settings.setTimezone("Europe/London"));
    TEST_ASSERT_TRUE(settings.setQuietHours(0, 0));
    for (int h = 0; h < 24; ++h) {
        clock.unixSeconds = at(2026, 7, 15, h, 0);
        TEST_ASSERT_FALSE(isQuietHours(settings, clock));
    }
}

void test_quiet_hours_watcher() {
    QuietHoursWatcher w;
    TEST_ASSERT_TRUE(w.update(false) == QuietHoursWatcher::Change::None);
    TEST_ASSERT_TRUE(w.update(false) == QuietHoursWatcher::Change::None);
    TEST_ASSERT_TRUE(w.update(true) == QuietHoursWatcher::Change::Started);
    TEST_ASSERT_TRUE(w.isQuiet());
    TEST_ASSERT_TRUE(w.update(true) == QuietHoursWatcher::Change::None);
    TEST_ASSERT_TRUE(w.update(false) == QuietHoursWatcher::Change::Ended);
    TEST_ASSERT_FALSE(w.isQuiet());

    // Switched on in the middle of the night.
    QuietHoursWatcher night;
    TEST_ASSERT_TRUE(night.update(true) == QuietHoursWatcher::Change::Started);
}

// ---- Contacts asleep ----

void test_contact_asleep_in_their_own_timezone() {
    Contact granny;
    granny.timezone = "America/New_York";  // default sleep 21:00 to 09:00
    // 12:00 UTC in July is 08:00 in New York: still asleep.
    TEST_ASSERT_TRUE(isContactAsleep(granny, at(2026, 7, 15, 12, 59)));
    // 13:00 UTC is 09:00 there: awake.
    TEST_ASSERT_FALSE(isContactAsleep(granny, at(2026, 7, 15, 13, 0)));
    // 01:00 UTC is 21:00 there: asleep.
    TEST_ASSERT_TRUE(isContactAsleep(granny, at(2026, 7, 16, 1, 0)));
    TEST_ASSERT_FALSE(isContactAsleep(granny, at(2026, 7, 16, 0, 59)));

    // Someone in Sydney is asleep while it's afternoon in New York.
    Contact uncle;
    uncle.timezone = "Australia/Sydney";
    uncle.sleepStart = 22 * 60;
    uncle.sleepEnd = 6 * 60 + 30;
    TEST_ASSERT_TRUE(isContactAsleep(uncle, at(2026, 7, 15, 13, 0)));   // 23:00 there
    TEST_ASSERT_FALSE(isContactAsleep(uncle, at(2026, 7, 15, 20, 30)));  // 06:30 there
}

void test_contact_not_asleep_when_unknown() {
    Contact c;
    TEST_ASSERT_FALSE(isContactAsleep(c, at(2026, 7, 15, 3, 0)));  // no timezone
    c.timezone = "Nowhere/Special";
    TEST_ASSERT_FALSE(isContactAsleep(c, at(2026, 7, 15, 3, 0)));
    c.timezone = "Europe/London";
    FakeClock clock;
    clock.unixSeconds = at(2026, 7, 15, 3, 0);
    TEST_ASSERT_FALSE(isContactAsleep(c, clock));  // clock not set
    clock.timeSet = true;
    TEST_ASSERT_TRUE(isContactAsleep(c, clock));
}

// ---- Formatting ----

void test_formatting() {
    TEST_ASSERT_EQUAL_STRING("00:00", formatHourMinute(0).c_str());
    TEST_ASSERT_EQUAL_STRING("07:05", formatHourMinute(7 * 60 + 5).c_str());
    TEST_ASSERT_EQUAL_STRING("23:59", formatHourMinute(23 * 60 + 59).c_str());
    LocalTime t;
    t.hour = 14;
    t.minute = 32;
    TEST_ASSERT_EQUAL_STRING("14:32", formatHourMinute(t).c_str());
    TEST_ASSERT_EQUAL_STRING("Sunday", weekdayName(0).c_str());
    TEST_ASSERT_EQUAL_STRING("Friday", weekdayName(5).c_str());
    TEST_ASSERT_EQUAL_STRING("", weekdayName(7).c_str());
}

// ---- Time left in quiet hours, and the countdown (ticket 2.12) ----

void test_quiet_hours_info() {
    FakeSettingsStore store;
    DeviceSettings settings(store);
    FakeClock clock;
    clock.timeSet = true;
    settings.setTimezone("Europe/London");  // 19:00 to 07:00
    QuietHoursInfo info;
    clock.unixSeconds = at(2026, 12, 15, 12, 0);
    TEST_ASSERT_FALSE(quietHoursInfo(settings, clock, info));

    clock.unixSeconds = at(2026, 12, 16, 5, 0);  // 05:00 GMT
    TEST_ASSERT_TRUE(quietHoursInfo(settings, clock, info));
    TEST_ASSERT_EQUAL(7 * 60, info.endMinute);
    TEST_ASSERT_EQUAL(120, info.minutesLeft);
    TEST_ASSERT_EQUAL(12 * 60, info.lengthMinutes);

    clock.unixSeconds = at(2026, 12, 16, 6, 59) + 30;  // 06:59:30: the last minute
    TEST_ASSERT_TRUE(quietHoursInfo(settings, clock, info));
    TEST_ASSERT_EQUAL(1, info.minutesLeft);
}

void test_quiet_countdown_dots() {
    QuietHoursInfo night;
    night.lengthMinutes = 12 * 60;
    // Only in the last 3 hours.
    night.minutesLeft = 181;
    TEST_ASSERT_EQUAL(0, quietCountdownDots(night));
    // All 10 at 3 hours, one going out every 18 minutes.
    night.minutesLeft = 180;
    TEST_ASSERT_EQUAL(10, quietCountdownDots(night));
    night.minutesLeft = 163;
    TEST_ASSERT_EQUAL(10, quietCountdownDots(night));
    night.minutesLeft = 162;
    TEST_ASSERT_EQUAL(9, quietCountdownDots(night));
    night.minutesLeft = 19;
    TEST_ASSERT_EQUAL(2, quietCountdownDots(night));
    night.minutesLeft = 18;
    TEST_ASSERT_EQUAL(1, quietCountdownDots(night));
    night.minutesLeft = 1;
    TEST_ASSERT_EQUAL(1, quietCountdownDots(night));

    // Shorter than 3 hours: the countdown runs the whole time.
    QuietHoursInfo nap;
    nap.lengthMinutes = 60;
    nap.minutesLeft = 60;
    TEST_ASSERT_EQUAL(10, quietCountdownDots(nap));
    nap.minutesLeft = 30;
    TEST_ASSERT_EQUAL(5, quietCountdownDots(nap));
    nap.minutesLeft = 6;
    TEST_ASSERT_EQUAL(1, quietCountdownDots(nap));
}

void test_pretend_quiet_hours() {
    FakeSettingsStore store;
    DeviceSettings settings(store);
    FakeClock clock;
    clock.timeSet = true;
    settings.setTimezone("Europe/London");
    clock.unixSeconds = at(2026, 12, 15, 12, 0);  // noon: not quiet hours
    settings.pretendQuietHours(clock.unixSeconds + 100 * 60, 12 * 60);
    QuietHoursInfo info;
    TEST_ASSERT_TRUE(isQuietHours(settings, clock));
    TEST_ASSERT_TRUE(quietHoursInfo(settings, clock, info));
    TEST_ASSERT_EQUAL(13 * 60 + 40, info.endMinute);  // 13:40
    TEST_ASSERT_EQUAL(100, info.minutesLeft);
    TEST_ASSERT_EQUAL(6, quietCountdownDots(info));
    // Over once the time has passed, or when stopped.
    clock.unixSeconds += 100 * 60;
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));
    clock.unixSeconds -= 60;
    settings.pretendQuietHours(0, 0);
    TEST_ASSERT_FALSE(isQuietHours(settings, clock));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_dates_round_trip);
    RUN_TEST(test_uk_daylight_saving);
    RUN_TEST(test_us_daylight_saving);
    RUN_TEST(test_southern_hemisphere_daylight_saving_crosses_new_year);
    RUN_TEST(test_half_hour_and_odd_offsets);
    RUN_TEST(test_rules_with_unusual_change_times);
    RUN_TEST(test_bad_rules_are_refused);
    RUN_TEST(test_every_built_in_rule_matches_the_c_library);
    RUN_TEST(test_table_lookups);
    RUN_TEST(test_countries_and_cities_for_the_picker);
    RUN_TEST(test_aliases_are_sorted_and_point_at_real_zones);
    RUN_TEST(test_local_time_by_zone_name);
    RUN_TEST(test_device_timezone_setting_uses_the_table);
    RUN_TEST(test_daily_hours_within_one_day);
    RUN_TEST(test_daily_hours_crossing_midnight);
    RUN_TEST(test_daily_hours_edge_cases);
    RUN_TEST(test_quiet_hours_use_the_box_timezone);
    RUN_TEST(test_quiet_hours_across_the_clocks_changing);
    RUN_TEST(test_not_quiet_when_time_or_timezone_unknown);
    RUN_TEST(test_quiet_hours_off_when_start_equals_end);
    RUN_TEST(test_quiet_hours_watcher);
    RUN_TEST(test_contact_asleep_in_their_own_timezone);
    RUN_TEST(test_contact_not_asleep_when_unknown);
    RUN_TEST(test_formatting);
    RUN_TEST(test_quiet_hours_info);
    RUN_TEST(test_quiet_countdown_dots);
    RUN_TEST(test_pretend_quiet_hours);
    return UNITY_END();
}
