#include "platform/core2/Core2FirmwareInstaller.h"

#include <Arduino.h>
#include <Update.h>
#include <esp_ota_ops.h>

#include "app/Version.h"

namespace fvb {

namespace {

std::string megabytes(size_t bytes) {
    char text[16];
    snprintf(text, sizeof(text), "%.1f MB", bytes / (1024.0 * 1024.0));
    return text;
}

}  // namespace

void Core2FirmwareInstaller::startUp() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    const bool pending = running != nullptr && esp_ota_get_state_partition(running, &state) == ESP_OK &&
                         state == ESP_OTA_IMG_PENDING_VERIFY;
    log_.info(std::string("Running from app slot ") + (running ? running->label : "?") +
              (pending ? " (just installed)" : ""));

    const bool back = trial_.onStart(pending, firmwareVersion());
    if (pending) {
        // From here on our own rules decide. Left alone, the bootloader would go
        // back on the very next restart, even after a power cut.
        esp_ota_mark_app_valid_cancel_rollback();
    }
    if (trial_.active() && !back) {
        log_.info("Version " + firmwareVersion() + " is on trial: start " + std::to_string(trial_.starts()) + " of " +
                  std::to_string(UpdateTrial::kMaxStarts) + ". It's kept once it reaches Telegram.");
    }
    if (back) goBack();
}

void Core2FirmwareInstaller::tick(bool online, uint64_t nowMs) {
    if (trial_.tick(online, nowMs)) goBack();
}

void Core2FirmwareInstaller::goBack() {
    log_.warning(std::string("Version ") + firmwareVersion() + " didn't work (" +
                 (trial_.reason() == UpdateTrial::Reason::NoTelegram ? "no Telegram after 5 minutes with Wi-Fi"
                                                                     : "it kept restarting") +
                 "). Going back to the previous version.");
    trial_.recordGoingBack();
    delay(200);  // let the log reach the serial port

    // Marks this version as not working and restarts. The bootloader then starts
    // the previous version. Only returns if it can't.
    const esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();

    // If that wasn't possible, switch to the other slot directly.
    const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
    if (other != nullptr && esp_ota_set_boot_partition(other) == ESP_OK) {
        log_.warning(std::string("Going back by switching to app slot ") + other->label);
        delay(200);
        esp_restart();
    }
    log_.error(std::string("Couldn't go back to the previous version (") + esp_err_to_name(err) +
               "), so staying on this one");
}

bool Core2FirmwareInstaller::begin(size_t size, const std::string& version, std::string& error) {
    abort();
    const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
    if (next == nullptr) {
        error = "the box has no spare slot for new firmware";
        return false;
    }
    if (size > next->size) {
        error = "it's " + megabytes(size) + ", and the box only has room for " + megabytes(next->size);
        return false;
    }
    if (!Update.begin(size, U_FLASH)) {
        error = Update.errorString();
        return false;
    }
    open_ = true;
    log_.info("Downloading version " + version + " (" + megabytes(size) + ") into app slot " + next->label);
    return true;
}

bool Core2FirmwareInstaller::write(const uint8_t* data, size_t length) {
    if (!open_) return false;
    return Update.write(const_cast<uint8_t*>(data), length) == length;
}

bool Core2FirmwareInstaller::finish(std::string& error) {
    if (!open_) {
        error = "nothing was downloaded";
        return false;
    }
    open_ = false;
    // Checks the firmware looks right and sets its slot to start next time.
    if (!Update.end()) {
        error = Update.errorString();
        return false;
    }
    return true;
}

void Core2FirmwareInstaller::abort() {
    if (open_ || Update.isRunning()) Update.abort();
    open_ = false;
}

void Core2FirmwareInstaller::restart() {
    delay(500);  // let the last messages and log lines go
    ESP.restart();
}

void Core2FirmwareInstaller::markGood() {
    if (trial_.active()) log_.info("Version " + firmwareVersion() + " reached Telegram, so it's kept");
    trial_.passed();
    esp_ota_mark_app_valid_cancel_rollback();
}

}  // namespace fvb
