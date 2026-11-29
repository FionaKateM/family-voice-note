// Volume rules, the hearing safety cap, levelling and the test sound (ticket 2.6).

#include <unity.h>

#include <cmath>
#include <cstdlib>
#include <vector>

#include "app/audio/Leveller.h"
#include "app/audio/TestSound.h"
#include "app/audio/Volume.h"
#include "app/storage/DeviceSettings.h"
#include "fakes/Fakes.h"

using namespace fvb;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kRate = 24000;
constexpr float kFull = 32767.0f;

float db(float multiple) { return 20.0f * std::log10(multiple); }

float rms(const std::vector<int16_t>& s, size_t from, size_t to) {
    double sum = 0;
    for (size_t i = from; i < to; ++i) sum += static_cast<double>(s[i]) * s[i];
    return static_cast<float>(std::sqrt(sum / (to - from))) / kFull;
}

int peak(const std::vector<int16_t>& s, size_t from = 0, size_t to = SIZE_MAX) {
    int p = 0;
    for (size_t i = from; i < to && i < s.size(); ++i) p = std::max(p, std::abs(static_cast<int>(s[i])));
    return p;
}

// A voice-like sound: a mix of tones in bursts (talking) with short gaps
// (pauses), at a given loudness while talking.
std::vector<int16_t> speechLike(float rmsWhileTalking, float seconds, uint32_t rate = kRate) {
    const size_t n = static_cast<size_t>(seconds * rate);
    std::vector<int16_t> s(n, 0);
    // Three tones, each 1/sqrt(3) of the RMS, add up to the RMS wanted.
    const float amp = rmsWhileTalking * kFull * std::sqrt(2.0f / 3.0f);
    for (size_t i = 0; i < n; ++i) {
        const size_t inCycle = i % (rate / 2);        // 500 ms: 350 talking, 150 pause
        if (inCycle >= rate * 35 / 100) continue;
        const float t = static_cast<float>(i) / rate;
        const float v = std::sin(2 * 3.14159265f * 220 * t) + std::sin(2 * 3.14159265f * 660 * t) +
                        std::sin(2 * 3.14159265f * 1500 * t);
        s[i] = static_cast<int16_t>(std::lround(amp * v));
    }
    return s;
}

// RMS over the talking parts only, from `fromSecond` on.
float talkingRms(const std::vector<int16_t>& s, float fromSecond, uint32_t rate = kRate) {
    double sum = 0;
    size_t count = 0;
    for (size_t i = static_cast<size_t>(fromSecond * rate); i < s.size(); ++i) {
        if (i % (rate / 2) >= rate * 35 / 100) continue;
        sum += static_cast<double>(s[i]) * s[i];
        ++count;
    }
    return static_cast<float>(std::sqrt(sum / count)) / kFull;
}

std::vector<int16_t> levelled(std::vector<int16_t> s, const audio::LevellerSettings& settings, size_t chunk = 480,
                              uint32_t rate = kRate) {
    audio::Leveller leveller(rate, settings);
    for (size_t i = 0; i < s.size(); i += chunk) leveller.process(s.data() + i, std::min(chunk, s.size() - i));
    return s;
}

const int kCeiling = static_cast<int>(audio::voiceNoteLevelling().ceiling * kFull) + 1;

}  // namespace

// ---- Volume rules ----

void test_voice_volume_is_10_to_100_in_steps_of_10() {
    TEST_ASSERT_EQUAL(70, volume::kDefaultVoice);
    TEST_ASSERT_EQUAL(10, volume::voice(10));
    TEST_ASSERT_EQUAL(100, volume::voice(100));
    TEST_ASSERT_EQUAL(80, volume::voice(75));
    TEST_ASSERT_EQUAL(70, volume::voice(74));
    TEST_ASSERT_EQUAL(10, volume::voice(0));   // never silent
    TEST_ASSERT_EQUAL(10, volume::voice(-20));
    TEST_ASSERT_EQUAL(100, volume::voice(250));
    TEST_ASSERT_FALSE(volume::isAllowedVoice(9));
    TEST_ASSERT_TRUE(volume::isAllowedVoice(10));
    TEST_ASSERT_TRUE(volume::isAllowedVoice(100));
    TEST_ASSERT_FALSE(volume::isAllowedVoice(101));
}

void test_alert_volume_is_0_to_100() {
    TEST_ASSERT_EQUAL(50, volume::kDefaultAlert);
    TEST_ASSERT_EQUAL(0, volume::alert(0));
    TEST_ASSERT_EQUAL(0, volume::alert(-5));
    TEST_ASSERT_EQUAL(35, volume::alert(35));
    TEST_ASSERT_EQUAL(100, volume::alert(101));
    TEST_ASSERT_TRUE(volume::isAllowedAlert(0));
    TEST_ASSERT_FALSE(volume::isAllowedAlert(101));
}

void test_volume_screen_steps() {
    TEST_ASSERT_EQUAL(80, volume::stepVoice(70, 1));
    TEST_ASSERT_EQUAL(60, volume::stepVoice(70, -1));
    TEST_ASSERT_EQUAL(10, volume::stepVoice(10, -1));
    TEST_ASSERT_EQUAL(100, volume::stepVoice(100, 1));
    TEST_ASSERT_EQUAL(70, volume::stepVoice(75, -1));  // an admin's 75 is 80, one down is 70
}

void test_stored_settings_follow_the_rules() {
    fakes::FakeSettingsStore store;
    DeviceSettings settings(store);
    TEST_ASSERT_EQUAL(70, settings.voiceVolume());
    TEST_ASSERT_EQUAL(50, settings.alertVolume());

    TEST_ASSERT_TRUE(settings.setVoiceVolume(75));
    TEST_ASSERT_EQUAL(80, settings.voiceVolume());
    TEST_ASSERT_FALSE(settings.setVoiceVolume(5));
    TEST_ASSERT_FALSE(settings.setVoiceVolume(0));
    TEST_ASSERT_FALSE(settings.setVoiceVolume(101));
    TEST_ASSERT_EQUAL(80, settings.voiceVolume());

    TEST_ASSERT_TRUE(settings.setAlertVolume(0));
    TEST_ASSERT_EQUAL(0, settings.alertVolume());
    TEST_ASSERT_FALSE(settings.setAlertVolume(101));
    TEST_ASSERT_EQUAL(0, settings.alertVolume());
}

void test_a_damaged_stored_volume_is_still_safe() {
    fakes::FakeSettingsStore store;
    DeviceSettings settings(store);
    store.setInt("voice_vol", 0);  // from an older version, or damaged
    TEST_ASSERT_EQUAL(10, settings.voiceVolume());
    store.setInt("voice_vol", 99999);
    TEST_ASSERT_EQUAL(100, settings.voiceVolume());
    store.setInt("alert_vol", -3);
    TEST_ASSERT_EQUAL(0, settings.alertVolume());
    store.setInt("alert_vol", 4000000000LL);
    TEST_ASSERT_EQUAL(100, settings.alertVolume());
}

// ---- The hearing safety cap ----

void test_cap_is_never_above_the_speakers_full_output() {
    TEST_ASSERT_TRUE(volume::kHearingSafetyCapDb <= 0);
    TEST_ASSERT_EQUAL(255, volume::mainVolumeFor(0));
    TEST_ASSERT_EQUAL(255, volume::mainVolumeFor(6));  // can't be turned up past full
    TEST_ASSERT_TRUE(volume::capScale() <= 1.0f);
}

void test_cap_in_decibels_matches_the_main_volume() {
    // The sound's size goes with the main volume squared, so each dB of cap
    // is 1/40 of a decade on the main volume.
    // (The main volume is a whole number, so it's a fraction of a dB out at
    // very low caps.)
    for (int capDb = -30; capDb <= 0; ++capDb) {
        const uint8_t main = volume::mainVolumeFor(capDb);
        const float measured = db(volume::outputScale(main, 255));
        TEST_ASSERT_FLOAT_WITHIN(0.25f, static_cast<float>(capDb), measured);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.1f, static_cast<float>(volume::kHearingSafetyCapDb), db(volume::capScale()));
}

void test_cap_applies_to_every_volume_on_every_channel() {
    const float cap = volume::capScale();
    // Voice and alert both use outputScaleFor, whatever percentage they're given.
    for (int percent = -50; percent <= 300; ++percent) {
        TEST_ASSERT_TRUE(volume::outputScaleFor(percent) <= cap + 1e-6f);
        TEST_ASSERT_TRUE(volume::outputScaleFor(volume::voice(percent)) <= cap + 1e-6f);
        TEST_ASSERT_TRUE(volume::outputScaleFor(volume::alert(percent)) <= cap + 1e-6f);
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, cap, volume::outputScaleFor(100));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, volume::outputScaleFor(0));  // alert volume 0: nothing
}

void test_louder_settings_are_louder() {
    float before = -1.0f;
    for (int percent = 0; percent <= 100; percent += 10) {
        const float now = volume::outputScaleFor(percent);
        TEST_ASSERT_TRUE(now > before);
        before = now;
    }
    // 50% is about 12 dB under 100%.
    TEST_ASSERT_FLOAT_WITHIN(0.5f, -12.0f, db(volume::outputScaleFor(50) / volume::outputScaleFor(100)));
}

// ---- Levelling ----

void test_a_very_quiet_voice_is_still_turned_up() {
    // -46 dB while talking: barely above silence, but a voice all the same.
    const auto in = speechLike(0.006f, 5);
    const auto out = levelled(in, audio::voiceNoteLevelling());
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 18.0f, db(talkingRms(out, 2) / talkingRms(in, 2)));  // the most it boosts
}

void test_quiet_voice_comes_out_louder() {
    const auto in = speechLike(0.02f, 5);  // -34 dB: a phone held well away
    const auto out = levelled(in, audio::voiceNoteLevelling());
    const float gainDb = db(talkingRms(out, 2) / talkingRms(in, 2));
    TEST_ASSERT_TRUE(gainDb > 12.0f);
    TEST_ASSERT_TRUE(gainDb <= 18.1f);  // never more than the most it boosts
}

void test_loud_voice_never_clips() {
    const auto in = speechLike(0.6f, 5);  // nearly full scale, and the peaks are higher
    TEST_ASSERT_TRUE(peak(in) >= 32000);
    const auto out = levelled(in, audio::voiceNoteLevelling());
    TEST_ASSERT_TRUE(peak(out) <= kCeiling);
    TEST_ASSERT_TRUE(talkingRms(out, 2) < talkingRms(in, 2));
}

void test_quiet_and_loud_senders_come_out_about_the_same() {
    const auto quiet = levelled(speechLike(0.03f, 6), audio::voiceNoteLevelling());
    const auto loud = levelled(speechLike(0.4f, 6), audio::voiceNoteLevelling());
    const float before = db(0.4f / 0.03f);  // 22.5 dB apart going in
    const float after = std::fabs(db(talkingRms(loud, 3) / talkingRms(quiet, 3)));
    TEST_ASSERT_TRUE(before > 20.0f);
    TEST_ASSERT_TRUE(after < 3.0f);
}

void test_a_voice_already_at_the_right_level_is_left_alone() {
    const float target = audio::voiceNoteLevelling().target;
    const auto in = speechLike(target, 5);
    const auto out = levelled(in, audio::voiceNoteLevelling());
    TEST_ASSERT_FLOAT_WITHIN(1.5f, 0.0f, db(talkingRms(out, 1) / talkingRms(in, 1)));
}

void test_a_sudden_shout_after_a_whisper_never_clips() {
    // The hardest case for a limiter: fully turned up for a whisper, then a shout.
    auto in = speechLike(0.02f, 3);
    const auto shout = speechLike(0.7f, 2);
    in.insert(in.end(), shout.begin(), shout.end());
    const auto out = levelled(in, audio::voiceNoteLevelling());
    TEST_ASSERT_TRUE(peak(out) <= kCeiling);
}

void test_never_clips_whatever_size_pieces_arrive_in() {
    auto in = speechLike(0.02f, 2);
    const auto shout = speechLike(0.7f, 1);
    in.insert(in.end(), shout.begin(), shout.end());
    for (size_t chunk : {1u, 37u, 240u, 960u, 2880u}) {
        TEST_ASSERT_TRUE(peak(levelled(in, audio::voiceNoteLevelling(), chunk)) <= kCeiling);
    }
}

void test_silence_and_hiss_are_not_turned_up() {
    std::vector<int16_t> silence(kRate * 3, 0);
    TEST_ASSERT_EQUAL(0, peak(levelled(silence, audio::voiceNoteLevelling())));

    // Faint hiss, under the point where it counts as a voice.
    std::vector<int16_t> hiss(kRate * 3);
    uint32_t seed = 1;
    for (auto& v : hiss) {
        seed = seed * 1664525u + 1013904223u;
        v = static_cast<int16_t>(static_cast<int32_t>(seed >> 16) % 9 - 4);  // about -80 dB
    }
    audio::Leveller leveller(kRate, audio::voiceNoteLevelling());
    leveller.process(hiss.data(), hiss.size());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, leveller.gain());
}

void test_recording_levelling_is_gentler() {
    const uint32_t rate = 16000;
    // Far from the mic.
    const auto far = speechLike(0.01f, 5, rate);
    const auto farOut = levelled(far, audio::recordingLevelling(), 2304, rate);
    const float farGain = db(talkingRms(farOut, 2, rate) / talkingRms(far, 2, rate));
    TEST_ASSERT_TRUE(farGain > 6.0f);
    TEST_ASSERT_TRUE(farGain <= 12.1f);  // at most +12 dB, so room noise isn't made loud
    // Right up to the mic.
    const auto close = speechLike(0.5f, 5, rate);
    const auto closeOut = levelled(close, audio::recordingLevelling(), 2304, rate);
    const float closeGain = db(talkingRms(closeOut, 2, rate) / talkingRms(close, 2, rate));
    TEST_ASSERT_TRUE(closeGain < -2.0f);
    TEST_ASSERT_TRUE(peak(closeOut) <= kCeiling);
}

// ---- The test sound ----

void test_test_sound_is_about_10_seconds_and_steady() {
    audio::TestSound sound(kRate);
    std::vector<int16_t> s(sound.totalSamples() + 100);
    size_t n = 0;
    size_t got;
    while ((got = sound.fill(s.data() + n, 1000)) > 0) n += got;
    TEST_ASSERT_EQUAL(kRate * 10, n);
    s.resize(n);
    // Steady at a voice note's levelled loudness, -16 dB.
    for (int second = 1; second < 9; ++second) {
        TEST_ASSERT_FLOAT_WITHIN(1.0f, -16.0f, db(rms(s, second * kRate, (second + 1) * kRate)));
    }
    TEST_ASSERT_TRUE(peak(s) < 32767);
    // Fades in and out, no bang.
    TEST_ASSERT_TRUE(std::abs(s.front()) < 50);
    TEST_ASSERT_TRUE(std::abs(s.back()) < 50);
    TEST_ASSERT_TRUE(rms(s, 0, kRate / 50) < rms(s, kRate, kRate + kRate / 50) / 4);
}

void test_test_sound_comes_out_of_levelling_at_the_voice_target() {
    audio::TestSound sound(kRate);
    std::vector<int16_t> s(sound.totalSamples());
    sound.fill(s.data(), s.size());
    const auto out = levelled(s, audio::voiceNoteLevelling());
    TEST_ASSERT_FLOAT_WITHIN(1.0f, db(audio::voiceNoteLevelling().target), db(rms(out, 2 * kRate, 8 * kRate)));
    TEST_ASSERT_TRUE(peak(out) <= kCeiling);
}

void test_test_sound_is_the_same_every_time() {
    audio::TestSound a(kRate), b(kRate);
    std::vector<int16_t> sa(4800), sb(4800);
    a.fill(sa.data(), sa.size());
    b.fill(sb.data(), sb.size());
    TEST_ASSERT_TRUE(sa == sb);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_voice_volume_is_10_to_100_in_steps_of_10);
    RUN_TEST(test_alert_volume_is_0_to_100);
    RUN_TEST(test_volume_screen_steps);
    RUN_TEST(test_stored_settings_follow_the_rules);
    RUN_TEST(test_a_damaged_stored_volume_is_still_safe);
    RUN_TEST(test_cap_is_never_above_the_speakers_full_output);
    RUN_TEST(test_cap_in_decibels_matches_the_main_volume);
    RUN_TEST(test_cap_applies_to_every_volume_on_every_channel);
    RUN_TEST(test_louder_settings_are_louder);
    RUN_TEST(test_quiet_voice_comes_out_louder);
    RUN_TEST(test_a_very_quiet_voice_is_still_turned_up);
    RUN_TEST(test_loud_voice_never_clips);
    RUN_TEST(test_quiet_and_loud_senders_come_out_about_the_same);
    RUN_TEST(test_a_voice_already_at_the_right_level_is_left_alone);
    RUN_TEST(test_a_sudden_shout_after_a_whisper_never_clips);
    RUN_TEST(test_never_clips_whatever_size_pieces_arrive_in);
    RUN_TEST(test_silence_and_hiss_are_not_turned_up);
    RUN_TEST(test_recording_levelling_is_gentler);
    RUN_TEST(test_test_sound_is_about_10_seconds_and_steady);
    RUN_TEST(test_test_sound_comes_out_of_levelling_at_the_voice_target);
    RUN_TEST(test_test_sound_is_the_same_every_time);
    return UNITY_END();
}
