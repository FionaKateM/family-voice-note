// A demo of the box's screens with pretend contacts, for trying out screen
// designs on the device:
//
//   pio run -e core2-demo -t upload
//
// Eight pretend contacts, some with unread messages, one asleep, with history
// both ways. Everything is kept in memory: the SD card and the box's saved
// settings aren't touched, so installing the real firmware afterwards
// (pio run -e core2 -t upload) brings back the real contacts, Wi-Fi and bot.
//
// Nothing really plays or records, and there's no Telegram. Pressing play
// shows the playing screen for a few seconds; recording shows the recording
// screen for as long as it runs. Pretend contacts have no photos, so they
// show as coloured circles with initials.

#include <M5Unified.h>
#include <sys/time.h>

#include <string>

#include "app/App.h"
#include "app/storage/Paths.h"
#include "fakes/Fakes.h"
#include "platform/core2/Core2Hardware.h"

namespace {

// Pretend sound: "plays" for a few seconds, "records" for as long as it's left.
class DemoAudio : public fvb::Audio {
public:
    bool play(const std::string&) override {
        playUntil_ = millis() + kPlayMs;
        return true;
    }
    void stopPlayback() override { playUntil_ = 0; }
    bool isPlaying() const override { return millis() < playUntil_; }
    void setVolume(uint8_t) override {}
    bool startRecording(const std::string&) override {
        recordStart_ = millis();
        recording_ = true;
        return true;
    }
    uint32_t stopRecording() override {
        recording_ = false;
        return millis() - recordStart_;
    }
    bool isRecording() const override { return recording_; }
    // A wobbling level, so the LEDs and screen have something to react to.
    uint8_t inputLevel() const override { return recording_ ? static_cast<uint8_t>(40 + (millis() / 90) % 50) : 0; }

private:
    static constexpr uint32_t kPlayMs = 4000;
    uint32_t playUntil_ = 0;
    uint32_t recordStart_ = 0;
    bool recording_ = false;
};

DemoAudio audio;
fvb::Core2Display display;
fvb::fakes::FakeFileStorage files;
fvb::fakes::FakeSettingsStore settings;
fvb::fakes::FakeNetwork network;
fvb::Core2Clock clock_;
fvb::Core2Leds leds;
fvb::Core2Power power;
fvb::Core2Input input;
fvb::Core2SerialLogger logger;

fvb::Hardware hardware{audio, display, files, settings, network, clock_, leds, power, input, logger};
fvb::App app(hardware);

// The demo's clock: 5pm in Bangkok on the day it was built (the real clock
// isn't set, because there's no Wi-Fi). Any fixed time works.
constexpr int64_t kDemoTime = 1795946400;  // 2026-11-29 10:00 UTC = 17:00 in Bangkok

struct PretendContact {
    const char* name;
    const char* timezone;
    uint16_t sleepStart;  // minutes after midnight, their time
    uint16_t sleepEnd;
    int unread;
    int heard;
    int sent;
};

// Names of different lengths, up to the 30 characters allowed, one with an
// accent. One asleep (Uncle Christopher, in New York, where it's the middle of
// the night), a few with unread messages, and a mix of history.
const PretendContact kContacts[] = {
    {"Granny", "Europe/London", 21 * 60, 9 * 60, 2, 3, 2},
    {"Grandad Bob", "Europe/London", 21 * 60, 9 * 60, 0, 2, 1},
    {"Auntie Jo", "Europe/Madrid", 21 * 60, 9 * 60, 1, 0, 0},
    {"Uncle Christopher", "America/New_York", 21 * 60, 9 * 60, 0, 1, 1},
    {"Tío Javier", "Europe/Madrid", 21 * 60, 9 * 60, 0, 0, 0},
    {"Cousin Isabella-Rose", "Europe/Madrid", 21 * 60, 9 * 60, 3, 1, 2},
    {"Godmother Alexandra Fitzgerald", "Europe/London", 21 * 60, 9 * 60, 0, 4, 4},  // 30, the most allowed
    {"Big cousin Sam", "Australia/Sydney", 22 * 60, 7 * 60, 1, 0, 1},
};

void addMessage(uint32_t contact, fvb::StoredMessage::Direction direction, fvb::StoredMessage::Status status,
                int64_t time) {
    files.writeFile(fvb::paths::kDownload, "pretend audio");
    fvb::StoredMessage m;
    m.direction = direction;
    m.status = status;
    m.time = time;
    m.durationMs = 8000;
    app.storage().messages.add(contact, m, fvb::paths::kDownload);
}

void addPretendContacts() {
    auto& storage = app.storage();
    storage.settings.setChildName("Child");
    storage.settings.setTimezone("Asia/Bangkok");
    int64_t telegramId = 1000;
    for (const auto& p : kContacts) {
        fvb::Contact c;
        c.telegramId = ++telegramId;
        c.name = p.name;
        c.timezone = p.timezone;
        c.sleepStart = p.sleepStart;
        c.sleepEnd = p.sleepEnd;
        const uint32_t number = storage.people.addContact(c);
        if (number == 0) continue;
        // Oldest first, an hour apart, ending just before now.
        int64_t t = kDemoTime - 3600LL * (p.unread + p.heard + p.sent + 1);
        for (int i = 0; i < p.heard; ++i) {
            addMessage(number, fvb::StoredMessage::Direction::Received, fvb::StoredMessage::Status::Heard, t += 3600);
        }
        for (int i = 0; i < p.sent; ++i) {
            addMessage(number, fvb::StoredMessage::Direction::Sent, fvb::StoredMessage::Status::Delivered, t += 3600);
        }
        for (int i = 0; i < p.unread; ++i) {
            addMessage(number, fvb::StoredMessage::Direction::Received, fvb::StoredMessage::Status::Unread, t += 3600);
        }
    }
}

}  // namespace

void setup() {
    auto config = M5.config();
    M5.begin(config);
    Serial.begin(115200);

    // Set the clock to the demo time, so asleep and message times make sense.
    struct timeval tv;
    tv.tv_sec = static_cast<time_t>(kDemoTime);
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);

    leds.begin();
    display.begin(true);
    network.connected = true;  // so the screens don't show the offline sign

    addPretendContacts();
    app.begin();
    logger.info("Screen demo: 8 pretend contacts. Nothing here is saved, and nothing is sent.");
}

void loop() {
    app.tick();
    delay(10);
}
