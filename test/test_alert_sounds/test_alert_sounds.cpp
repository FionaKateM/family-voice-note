// The alert sounds made in code (ticket 2.6).

#include <unity.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "app/audio/AlertSounds.h"

using namespace fvb;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kRate = 24000;

int loudest(const std::vector<int16_t>& s, size_t from, size_t to) {
    int peak = 0;
    for (size_t i = from; i < to && i < s.size(); ++i) peak = std::max(peak, std::abs(static_cast<int>(s[i])));
    return peak;
}

void checkSound(Sound sound) {
    const auto s = audio::makeAlertSound(sound, kRate);
    // Under a second, so it's short and never holds anything up.
    TEST_ASSERT_TRUE(s.size() > kRate / 4);
    TEST_ASSERT_TRUE(s.size() < kRate);
    // About 70% of full scale at its loudest, never clipping.
    const int peak = loudest(s, 0, s.size());
    TEST_ASSERT_INT_WITHIN(400, 22937, peak);
    // Starts and ends quietly, so there's no click.
    TEST_ASSERT_TRUE(std::abs(s.front()) < 200);
    TEST_ASSERT_TRUE(loudest(s, s.size() - kRate / 1000, s.size()) < 300);
}

}  // namespace

void test_new_message_sound() { checkSound(Sound::NewMessage); }

void test_low_battery_sound() { checkSound(Sound::LowBattery); }

void test_the_two_sounds_are_different() {
    TEST_ASSERT_FALSE(audio::makeAlertSound(Sound::NewMessage, kRate) ==
                      audio::makeAlertSound(Sound::LowBattery, kRate));
}

void test_any_sample_rate() {
    const auto slow = audio::makeAlertSound(Sound::NewMessage, 16000);
    const auto fast = audio::makeAlertSound(Sound::NewMessage, 48000);
    TEST_ASSERT_INT_WITHIN(2, slow.size() * 3, fast.size());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_new_message_sound);
    RUN_TEST(test_low_battery_sound);
    RUN_TEST(test_the_two_sounds_are_different);
    RUN_TEST(test_any_sample_rate);
    return UNITY_END();
}
