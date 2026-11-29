#pragma once

// Installing updates on the Core2, and going back if one doesn't work
// (ticket 2.7).
//
// The flash has two app slots (default_16MB.csv: 6.25 MB each). The box runs
// from one; an update is written into the other with Arduino's Update library,
// which then sets the other slot to start next time.
//
// Going back uses two layers:
//
//   1. The ESP32's own bootloader (ESP-IDF "app rollback", turned on in this
//      Arduino framework). A newly installed version starts in a "waiting to be
//      checked" state, and if it restarts while still in that state, the
//      bootloader starts the previous version instead. This catches a version
//      that crashes before any of our code runs. The Arduino framework would
//      normally clear that state the moment the app starts, so core2_main.cpp
//      tells it not to (verifyRollbackLater).
//
//   2. Our own rules (app/updates/UpdateTrial.h), as soon as setup() starts.
//      The bootloader only ever allows one start, so a single power cut or
//      crash would send the box back. Instead, startUp() takes over: it tells
//      the bootloader the version is fine, and counts starts itself (three are
//      allowed), and tick() counts time with Wi-Fi (five minutes to reach
//      Telegram). Time without Wi-Fi doesn't count, so the box never goes back
//      just because it's offline.
//
// To go back, the running version is marked as not working and the box
// restarts; the bootloader then starts the previous version, which is still in
// the other slot. The previous version sees, from what the update code saved
// before restarting, that the update didn't work, and tells the admins.

#include <string>

#include "app/updates/UpdateTrial.h"
#include "hal/FirmwareInstaller.h"
#include "hal/Logger.h"
#include "hal/SettingsStore.h"

namespace fvb {

class Core2FirmwareInstaller : public FirmwareInstaller {
public:
    Core2FirmwareInstaller(SettingsStore& store, Logger& log) : trial_(store), log_(log) {}

    // First thing in setup(), once the settings store has started. May restart
    // the box into the previous version.
    void startUp();
    // Regularly, from loop(). May restart the box into the previous version.
    void tick(bool online, uint64_t nowMs);
    bool onTrial() const { return trial_.active(); }

    bool begin(size_t size, const std::string& version, std::string& error) override;
    bool write(const uint8_t* data, size_t length) override;
    bool finish(std::string& error) override;
    void abort() override;
    void restart() override;
    void markGood() override;

private:
    void goBack();

    UpdateTrial trial_;
    Logger& log_;
    bool open_ = false;
};

}  // namespace fvb
