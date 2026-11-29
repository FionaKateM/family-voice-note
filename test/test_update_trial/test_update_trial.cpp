// When a newly installed version counts as good, and when the box goes back to
// the previous one (ticket 2.7).

#include <unity.h>

#include <string>

#include "app/storage/TextRecord.h"
#include "app/updates/UpdateKeys.h"
#include "app/updates/UpdateTrial.h"
#include "fakes/Fakes.h"

using namespace fvb;

static fakes::FakeSettingsStore* store;

static const uint64_t kMinute = 60 * 1000;

void setUp() { store = new fakes::FakeSettingsStore(); }
void tearDown() { delete store; }

// What the update code saves just before restarting into `version`.
static void installing(const std::string& version) {
    store->setString(updatekeys::kInstalling, text::joinFields({version, "1.0.0", "1001", "Parent"}));
}

// A restart: a new UpdateTrial, as after the box starts again.
static bool startAgain(const std::string& version, bool newlyInstalled = false) {
    UpdateTrial t(*store);
    return t.onStart(newlyInstalled, version);
}

// ---- Starting ----

void test_a_version_installed_over_the_air_is_on_trial() {
    installing("1.1.0");
    UpdateTrial trial(*store);
    TEST_ASSERT_FALSE(trial.onStart(true, "1.1.0"));
    TEST_ASSERT_TRUE(trial.active());
    TEST_ASSERT_EQUAL(1, trial.starts());
}

void test_an_ordinary_start_is_not_on_trial() {
    UpdateTrial trial(*store);
    TEST_ASSERT_FALSE(trial.onStart(false, "1.0.0"));
    TEST_ASSERT_FALSE(trial.active());
    TEST_ASSERT_FALSE(trial.tick(true, 0));
    TEST_ASSERT_FALSE(trial.tick(true, 60 * kMinute));  // never goes back
}

void test_new_firmware_the_box_didnt_choose_is_not_on_trial() {
    // The bootloader says it's new, but the update code wasn't installing this
    // version (for example, going back to the previous version).
    installing("1.1.0");
    UpdateTrial trial(*store);
    TEST_ASSERT_FALSE(trial.onStart(true, "1.0.0"));
    TEST_ASSERT_FALSE(trial.active());

    store->remove(updatekeys::kInstalling);
    UpdateTrial again(*store);
    TEST_ASSERT_FALSE(again.onStart(true, "1.1.0"));
    TEST_ASSERT_FALSE(again.active());
}

// ---- Keeps restarting ----

void test_three_starts_are_allowed_and_the_fourth_goes_back() {
    installing("1.1.0");
    TEST_ASSERT_FALSE(startAgain("1.1.0", true));  // 1
    TEST_ASSERT_FALSE(startAgain("1.1.0"));        // 2
    TEST_ASSERT_FALSE(startAgain("1.1.0"));        // 3
    UpdateTrial fourth(*store);
    TEST_ASSERT_TRUE(fourth.onStart(false, "1.1.0"));
    TEST_ASSERT_TRUE(fourth.reason() == UpdateTrial::Reason::KeptRestarting);
}

void test_reaching_telegram_ends_the_trial() {
    installing("1.1.0");
    TEST_ASSERT_FALSE(startAgain("1.1.0", true));
    UpdateTrial trial(*store);
    TEST_ASSERT_FALSE(trial.onStart(false, "1.1.0"));  // start 2
    trial.passed();
    TEST_ASSERT_FALSE(trial.active());
    // Restarting any number of times afterwards is fine: it's kept.
    for (int i = 0; i < 10; ++i) TEST_ASSERT_FALSE(startAgain("1.1.0"));
}

void test_a_trial_left_from_another_version_is_ignored() {
    installing("1.1.0");
    TEST_ASSERT_FALSE(startAgain("1.1.0", true));
    TEST_ASSERT_FALSE(startAgain("1.1.0"));
    // Now running something else, for example 1.2.0 installed over USB.
    for (int i = 0; i < 5; ++i) TEST_ASSERT_FALSE(startAgain("1.2.0"));
    TEST_ASSERT_TRUE(store->getString(updatekeys::kTrial, "").empty());
}

// ---- Telegram within 5 minutes, counting only time with Wi-Fi ----

void test_five_minutes_with_wifi_and_no_telegram_goes_back() {
    installing("1.1.0");
    UpdateTrial trial(*store);
    trial.onStart(true, "1.1.0");
    uint64_t now = 1000;
    TEST_ASSERT_FALSE(trial.tick(true, now));
    now += 4 * kMinute + 59 * 1000;
    TEST_ASSERT_FALSE(trial.tick(true, now));  // 4:59
    now += 1000;
    TEST_ASSERT_TRUE(trial.tick(true, now));  // 5:00
    TEST_ASSERT_TRUE(trial.reason() == UpdateTrial::Reason::NoTelegram);
}

void test_no_wifi_never_goes_back() {
    installing("1.1.0");
    UpdateTrial trial(*store);
    trial.onStart(true, "1.1.0");
    // A whole day without Wi-Fi.
    for (uint64_t t = 0; t <= 24 * 60 * kMinute; t += kMinute) TEST_ASSERT_FALSE(trial.tick(false, t));
    TEST_ASSERT_TRUE(trial.active());
}

void test_only_time_with_wifi_counts() {
    installing("1.1.0");
    UpdateTrial trial(*store);
    trial.onStart(true, "1.1.0");
    uint64_t now = 0;
    trial.tick(true, now);
    // (The box ticks every 10 ms, so it sees Wi-Fi come and go straight away.)
    now += 3 * kMinute;
    TEST_ASSERT_FALSE(trial.tick(false, now));  // 3 minutes online, then the Wi-Fi drops
    now += 60 * kMinute;
    TEST_ASSERT_FALSE(trial.tick(true, now));  // back after an hour, which doesn't count
    now += kMinute;
    TEST_ASSERT_FALSE(trial.tick(true, now));  // 4 minutes online
    now += 59 * 1000;
    TEST_ASSERT_FALSE(trial.tick(true, now));  // 4:59
    now += 1000;
    TEST_ASSERT_TRUE(trial.tick(true, now));  // 5
}

void test_telegram_in_time_means_no_going_back() {
    installing("1.1.0");
    UpdateTrial trial(*store);
    trial.onStart(true, "1.1.0");
    trial.tick(true, 0);
    trial.tick(true, 2 * kMinute);
    trial.passed();
    TEST_ASSERT_FALSE(trial.tick(true, 60 * kMinute));
}

// ---- Going back ----

void test_going_back_saves_why_and_ends_the_trial() {
    installing("1.1.0");
    UpdateTrial trial(*store);
    trial.onStart(true, "1.1.0");
    trial.tick(true, 0);
    TEST_ASSERT_TRUE(trial.tick(true, 5 * kMinute));
    trial.recordGoingBack();
    TEST_ASSERT_FALSE(trial.active());
    TEST_ASSERT_TRUE(store->getString(updatekeys::kTrial, "").empty());
    TEST_ASSERT_EQUAL_STRING("it couldn't reach Telegram",
                             UpdateTrial::reasonText(store->getString(updatekeys::kWhyBack, "")).c_str());
    // The previous version starts normally.
    TEST_ASSERT_FALSE(startAgain("1.0.0"));
}

void test_reasons_in_plain_words() {
    TEST_ASSERT_EQUAL_STRING("it kept restarting", UpdateTrial::reasonText("restarting").c_str());
    TEST_ASSERT_EQUAL_STRING("it couldn't reach Telegram", UpdateTrial::reasonText("telegram").c_str());
    TEST_ASSERT_EQUAL_STRING("", UpdateTrial::reasonText("").c_str());
    TEST_ASSERT_EQUAL_STRING("", UpdateTrial::reasonText("something newer").c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_version_installed_over_the_air_is_on_trial);
    RUN_TEST(test_an_ordinary_start_is_not_on_trial);
    RUN_TEST(test_new_firmware_the_box_didnt_choose_is_not_on_trial);
    RUN_TEST(test_three_starts_are_allowed_and_the_fourth_goes_back);
    RUN_TEST(test_reaching_telegram_ends_the_trial);
    RUN_TEST(test_a_trial_left_from_another_version_is_ignored);
    RUN_TEST(test_five_minutes_with_wifi_and_no_telegram_goes_back);
    RUN_TEST(test_no_wifi_never_goes_back);
    RUN_TEST(test_only_time_with_wifi_counts);
    RUN_TEST(test_telegram_in_time_means_no_going_back);
    RUN_TEST(test_going_back_saves_why_and_ends_the_trial);
    RUN_TEST(test_reasons_in_plain_words);
    return UNITY_END();
}
