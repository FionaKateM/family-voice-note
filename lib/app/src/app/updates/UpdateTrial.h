#pragma once

// Whether a newly installed version is good, or the box should go back to the
// one before (ticket 2.7). The rules are here, in plain C++, so they're tested
// on the laptop; the Core2 does the switching (Core2FirmwareInstaller).
//
// A version is on trial from its first start after being installed over the
// air until it reaches Telegram. Then it's good, and kept.
//
// While on trial, the box goes back to the previous version if:
//   - it starts more than kMaxStarts times without reaching Telegram (it keeps
//     crashing or restarting), or
//   - it has had Wi-Fi for kTelegramWithinMs in total since it started, and
//     still hasn't reached Telegram.
//
// It never goes back just because there's no Wi-Fi: time without Wi-Fi doesn't
// count, so the box waits until it's online to decide. (Being switched off and
// on does count as a start, so a box switched off and on three times before it
// ever reaches Telegram goes back. That's the same as a crash, as far as it can
// tell.)
//
// A crash so early that this code never runs is caught by the ESP32's own
// bootloader, which only allows a new version one start until it's told
// otherwise; see Core2FirmwareInstaller.

#include <cstdint>
#include <string>

#include "hal/SettingsStore.h"

namespace fvb {

class UpdateTrial {
public:
    static constexpr uint8_t kMaxStarts = 3;
    static constexpr uint32_t kTelegramWithinMs = 5 * 60 * 1000;

    enum class Reason : uint8_t {
        None,
        KeptRestarting,  // started too many times without reaching Telegram
        NoTelegram,      // had Wi-Fi for 5 minutes and couldn't reach Telegram
    };

    explicit UpdateTrial(SettingsStore& store) : store_(store) {}

    // Once, as early as possible at start-up. `newlyInstalled` is true on the
    // first start of firmware that was just switched to (on the Core2, the
    // bootloader says it's waiting to be checked). Returns true if the box
    // should go back to the previous version straight away.
    bool onStart(bool newlyInstalled, const std::string& runningVersion);

    // Regularly while running. `online`: whether there's Wi-Fi now. Returns
    // true if it's time to go back to the previous version.
    bool tick(bool online, uint64_t nowMs);

    // The running version reached Telegram: it's good, so the trial is over.
    void passed();

    // True while the running version is on trial.
    bool active() const { return active_; }
    uint8_t starts() const { return starts_; }
    Reason reason() const { return reason_; }

    // Just before going back: saves why, for the previous version to tell
    // admins, and ends the trial.
    void recordGoingBack();

    // The words used to tell admins why, or "" if not known.
    static std::string reasonText(const std::string& saved);

private:
    void save();
    void clear();

    SettingsStore& store_;
    bool active_ = false;
    std::string version_;
    uint8_t starts_ = 0;
    Reason reason_ = Reason::None;
    uint64_t onlineMs_ = 0;
    uint64_t lastTickMs_ = 0;
    bool ticked_ = false;
    bool wasOnline_ = false;
};

}  // namespace fvb
