// Hardware check for the Core2 (ticket 2.1).
//
//   pio run -e core2-check -t upload
//
// Shows a list on screen of each part of the device and whether it works:
// which Core2 it is, the SD card, internal memory, the setup file, Wi-Fi, the
// clock, Telegram and the battery. Then touch the screen and the three buttons
// to check them: the bottom rows show what was pressed, and the LEDs change
// colour.
//
// It reads setup.txt the same way the real firmware does, so the Wi-Fi and bot
// token are saved and the file is deleted. Installing the real firmware
// afterwards (pio run -e core2 -t upload) keeps them.
//
// No card reader? If there's no setup.txt and nothing saved yet, paste the
// contents of setup.txt into pio device monitor instead, then press Enter on an
// empty line (or type END). The check writes it to the SD card as /setup.txt
// and reads it from there, exactly as if it had been put on the card.
//
// Sound (ticket 2.2), using the three buttons:
//   left    start recording, press again to stop. The recording is sent to the
//           first admin on Telegram as a voice note.
//   middle  play the recording back
//   right   play the newest voice note sent to the bot (send one first)
// After each, the serial port shows how hard the processor worked and how much
// memory was free.
//
// The loud test sound (ticket 2.6), for measuring the hearing safety cap: type
// loud into pio device monitor and press Enter. It plays about 10 seconds of
// steady hiss at 100% voice volume, through the voice channel and levelling,
// exactly as the loudest voice note would. Type stop to end it early. The cap
// is kHearingSafetyCapDb in lib/app/src/app/audio/Volume.h.
//
// Everything shown is also written to the USB serial port (pio device monitor).
// Nothing secret is shown or logged: no token, no Wi-Fi password, no IDs.

#include <M5Unified.h>

#include <cctype>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "app/Version.h"
#include "app/audio/TestSound.h"
#include "app/audio/Volume.h"
#include "app/storage/Paths.h"
#include "app/storage/Storage.h"
#include "app/storage/TextRecord.h"
#include "platform/core2/Core2Audio.h"
#include "platform/core2/Core2Hardware.h"
#include "telegram/TelegramClient.h"

namespace {

constexpr uint32_t kWifiTryMs = 15000;
constexpr uint32_t kClockWaitMs = 15000;

fvb::Core2Display display;
fvb::Core2FileStorage files;
fvb::Core2SettingsStore settings;
fvb::Core2Network network;
fvb::Core2Clock clock_;
fvb::Core2Leds leds;
fvb::Core2Power power;
fvb::Core2Input input;
fvb::Core2SerialLogger logger;
fvb::Core2Audio audio(logger);
fvb::Storage storage(files, settings);
std::unique_ptr<fvb::telegram::TelegramClient> telegram;

constexpr const char* kRecordingPath = "/check/recording.mp3";
constexpr const char* kVoicePath = "/check/voice.ogg";

const fvb::Colour kWhite{255, 255, 255};
const fvb::Colour kGrey{150, 150, 150};
const fvb::Colour kGood{60, 200, 60};
const fvb::Colour kBad{240, 60, 60};
const fvb::Colour kWaiting{240, 170, 0};

enum Row { Model, SdCard, Memory, Setup, Wifi, Clock, Telegram, Battery, Touch, Buttons, Sound, kRowCount };
const char* const kLabels[kRowCount] = {"Model", "SD card",  "Memory",  "Setup", "Wi-Fi",  "Clock",
                                        "Telegram", "Battery", "Touch", "Buttons", "Sound"};
constexpr int16_t kRowHeight = 21;
constexpr int16_t kValueX = 112;

// About as many characters as fit beside the labels at text size 2.
constexpr size_t kMaxValueChars = 17;

void showRow(Row row, const std::string& text, fvb::Colour colour) {
    const std::string value = text.size() > kMaxValueChars ? text.substr(0, kMaxValueChars - 2) + ".." : text;
    const int16_t y = static_cast<int16_t>(row * kRowHeight);
    display.fillRect(kValueX, y, static_cast<int16_t>(display.width() - kValueX), kRowHeight, fvb::Colour{});
    display.drawText(kValueX, static_cast<int16_t>(y + 4), value, colour);
    logger.info(std::string(kLabels[row]) + ": " + text);
}

void drawLabels() {
    display.clear();
    for (int i = 0; i < kRowCount; ++i) {
        display.drawText(4, static_cast<int16_t>(i * kRowHeight + 4), kLabels[i], kGrey);
    }
}

void checkSdCard() {
    if (!files.begin()) {
        showRow(SdCard, "not found", kBad);
        return;
    }
    const uint64_t mb = 1000ULL * 1000ULL;
    const bool canWrite = files.writeFile("/check/test.txt", "hello") && files.removeDir("/check");
    showRow(SdCard,
            fvb::text::thousands(files.totalBytes() / mb) + " MB" + (canWrite ? "" : ", can't write"),
            canWrite ? kGood : kBad);
}

void checkMemory() {
    const bool ok = settings.begin() && settings.setInt("chk", 42) && settings.getInt("chk") == 42 &&
                    settings.remove("chk");
    showRow(Memory, ok ? "OK" : "not working", ok ? kGood : kBad);
}

// Setup pasted over the USB cable, for when there's no card reader to hand.
bool waitingForPaste = false;
std::string pasteLine;
std::string pastedText;
int pastedLines = 0;
bool lastWasCarriageReturn = false;
uint32_t lastPasteHelpMs = 0;
constexpr uint32_t kPasteHelpEveryMs = 15000;
constexpr size_t kMaxPasteLine = 512;

void printPasteHelp() {
    logger.info("No setup.txt yet. To set up over the cable: paste the contents of your setup.txt");
    logger.info("here, then press Enter on an empty line (or type END and press Enter).");
    lastPasteHelpMs = millis();
}

void waitForPaste() {
    waitingForPaste = true;
    pasteLine.clear();
    pastedText.clear();
    pastedLines = 0;
    printPasteHelp();
}

// Returns true if there's now a bot token saved.
bool readSetupFile() {
    if (!files.isMounted()) {
        showRow(Setup, storage.settings.hasBotToken() ? "saved earlier" : "no SD card", kWaiting);
        return storage.settings.hasBotToken();
    }
    const fvb::SetupResult result = storage.applySetupFile();
    for (const auto& w : result.warnings) logger.warning("setup.txt: " + w);
    for (const auto& p : result.problems) logger.error("setup.txt: " + p);
    switch (result.outcome) {
        case fvb::SetupResult::Outcome::Applied:
            showRow(Setup, result.fileDeleted ? "read and saved" : "saved, not deleted", kGood);
            waitingForPaste = false;
            return true;
        case fvb::SetupResult::Outcome::Rejected:
            showRow(Setup, "has problems", kBad);  // the details are on the serial port
            waitForPaste();
            return false;
        case fvb::SetupResult::Outcome::NoFile:
            if (storage.settings.hasBotToken()) {
                showRow(Setup, "saved earlier", kGood);
                return true;
            }
            showRow(Setup, "paste in terminal", kWaiting);
            waitForPaste();
            return false;
    }
    return false;
}

std::string trimmed(const std::string& text) {
    const size_t start = text.find_first_not_of(" \t");
    if (start == std::string::npos) return "";
    const size_t end = text.find_last_not_of(" \t");
    return text.substr(start, end - start + 1);
}

std::string lowered(std::string text) {
    for (char& c : text) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return text;
}

// Typed commands: "loud" plays the test sound, "stop" ends it. Returns true if
// the line was one.
bool runCommand(const std::string& line) {
    const std::string command = lowered(line);
    if (command == "loud") {
        if (audio.isRecording()) {
            logger.info("Stop recording first (left button), then type loud again.");
            return true;
        }
        if (audio.playTestSound()) {
            showRow(Sound, "TEST SOUND " + std::to_string(fvb::audio::kTestSoundSeconds) + "s", kWaiting);
            logger.info("Measure now, 0.5 m from the speaker. Target: no more than 80 to 85 dBA.");
        } else {
            showRow(Sound, "can't play (serial)", kBad);
        }
        return true;
    }
    if (command == "stop") {
        audio.stopPlayback();
        return true;
    }
    return false;
}

void joinWifi();
void waitForClock();
void checkTelegram();

void finishPaste() {
    logger.info("Got " + std::to_string(pastedLines) + " lines. Saving them as setup.txt on the SD card.");
    const bool written = files.writeFile(fvb::paths::kSetupFile, pastedText);
    pastedText.clear();
    pastedLines = 0;
    if (!written) {
        logger.error("Couldn't write setup.txt to the SD card. Is the card in?");
        showRow(Setup, "can't write card", kBad);
        printPasteHelp();
        return;
    }
    if (readSetupFile()) {
        joinWifi();
        waitForClock();
        checkTelegram();
    }
}

// Reads whatever has arrived on the serial port. Only the names before each =
// are echoed back, never the values, so nothing secret ends up on screen.
void pollPastedSetup() {
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        // Lines can end in \n, \r or \r\n depending on the terminal.
        if (c == '\n' && lastWasCarriageReturn) {
            lastWasCarriageReturn = false;
            continue;
        }
        lastWasCarriageReturn = (c == '\r');
        if (c != '\n' && c != '\r') {
            if (pasteLine.size() < kMaxPasteLine) pasteLine += c;
            continue;
        }
        const std::string line = trimmed(pasteLine);
        pasteLine.clear();
        if (line.empty() || line == "END") {
            if (pastedLines > 0) finishPaste();
            continue;
        }
        if (pastedLines == 0 && runCommand(line)) continue;
        pastedText += line + "\n";
        ++pastedLines;
        if (line[0] == '#') continue;
        const size_t equals = line.find('=');
        logger.info(equals == std::string::npos ? "Got a line with no = in it (it'll be flagged)"
                                                : "Got " + line.substr(0, equals));
    }
    if (pastedLines == 0 && pasteLine.empty() && millis() - lastPasteHelpMs >= kPasteHelpEveryMs) printPasteHelp();
}

// Once set up, the serial port only takes commands (see runCommand).
std::string commandLine;

void pollCommands() {
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c != '\n' && c != '\r') {
            if (commandLine.size() < kMaxPasteLine) commandLine += c;
            continue;
        }
        const std::string line = trimmed(commandLine);
        commandLine.clear();
        if (!line.empty() && !runCommand(line)) logger.info("Type loud and press Enter to play the test sound.");
    }
}

void joinWifi() {
    const auto known = storage.settings.wifiNetworks();
    if (known.empty()) {
        showRow(Wifi, "none saved", kBad);
        return;
    }
    for (const auto& wifi : known) {
        showRow(Wifi, "trying " + wifi.ssid, kWaiting);
        if (fvb::core2JoinWifi(wifi.ssid, wifi.password, kWifiTryMs)) {
            showRow(Wifi, wifi.ssid + " " + std::to_string(network.signalStrength()) + "dBm", kGood);
            clock_.startInternetTime();
            return;
        }
    }
    showRow(Wifi, "couldn't join", kBad);
}

std::string clockText() {
    const time_t now = static_cast<time_t>(clock_.unixTime());
    struct tm utc;
    gmtime_r(&now, &utc);
    char text[24];
    strftime(text, sizeof(text), "%H:%M:%S UTC", &utc);
    return text;
}

void waitForClock() {
    if (!network.isConnected()) {
        showRow(Clock, "needs Wi-Fi", kWaiting);
        return;
    }
    showRow(Clock, "setting...", kWaiting);
    const uint32_t start = millis();
    while (!clock_.isTimeSet() && millis() - start < kClockWaitMs) delay(200);
    if (!clock_.isTimeSet()) showRow(Clock, "not set", kBad);
}

void checkTelegram() {
    if (!storage.settings.hasBotToken()) {
        showRow(Telegram, "no bot token", kBad);
        return;
    }
    if (!network.isConnected()) {
        showRow(Telegram, "needs Wi-Fi", kWaiting);
        return;
    }
    showRow(Telegram, "asking...", kWaiting);
    telegram.reset(new fvb::telegram::TelegramClient(network, files, logger, storage.settings.botToken()));
    fvb::telegram::BotInfo info;
    if (telegram->getMe(info)) {
        showRow(Telegram, "@" + info.username, kGood);
    } else {
        logger.error("Telegram: " + telegram->lastError().description);
        showRow(Telegram, "failed (see serial)", kBad);
    }
}

std::string batteryText() {
    const int8_t level = power.batteryPercent();
    std::string text = level < 0 ? "can't read" : std::to_string(level) + "%";
    if (power.isCharging()) text += " charging";
    else if (power.isPluggedIn()) text += " plugged in";
    else text += " on battery";
    return text;
}

// ---- Live part: battery, clock, touch, buttons and LEDs ----

uint32_t lastRefreshMs = 0;
uint32_t ledsChangedMs = 0;
uint32_t lastChaseMs = 0;
uint8_t chaseStep = 0;
std::string lastBattery;

void chaseLeds() {
    // One LED at a time going round, so a dead LED is easy to spot.
    for (uint8_t i = 0; i < leds.count(); ++i) {
        leds.setPixel(i, i == chaseStep ? fvb::Colour{255, 140, 0} : fvb::Colour{20, 10, 0});
    }
    leds.show();
    chaseStep = static_cast<uint8_t>((chaseStep + 1) % leds.count());
}

void flashLeds(fvb::Colour colour) {
    leds.setAll(colour);
    leds.show();
    ledsChangedMs = millis();
}

const char* swipeName(fvb::SwipeDirection d) {
    switch (d) {
        case fvb::SwipeDirection::Left: return "left";
        case fvb::SwipeDirection::Right: return "right";
        case fvb::SwipeDirection::Up: return "up";
        case fvb::SwipeDirection::Down: return "down";
    }
    return "?";
}

// ---- Sound ----

bool wasPlaying = false;

std::string kb(size_t bytes) { return fvb::text::thousands(bytes / 1024) + " KB"; }

void logSoundStats(const char* what) {
    const fvb::Core2Audio::Stats st = audio.stats();
    std::string line = std::string(what) + ": ";
    if (std::string(what) == "Playing") {
        line += "decoding and levelling took " + std::to_string(st.decodeMsPerSecond) +
                " ms per second of sound (levelling " + std::to_string(st.levelMsPerSecond) +
                " ms), speaker ran dry " + std::to_string(st.underruns) + " times";
    } else {
        line += "encoding took " + std::to_string(st.encodeMsPerSecond) + " ms per second of sound (levelling " +
                std::to_string(st.recordLevelMsPerSecond) + " ms)";
    }
    line += ". Free memory: " + kb(st.freeInternal) + " internal, " + kb(st.freePsram) + " PSRAM";
    logger.info(line);
}

void toggleRecording() {
    if (audio.isPlaying()) audio.stopPlayback();
    if (!audio.isRecording()) {
        files.makeDir("/check");
        if (audio.startRecording(kRecordingPath)) {
            showRow(Sound, "recording (left: stop)", kWaiting);
            logSoundStats("Recording started");
        } else {
            showRow(Sound, "can't record (serial)", kBad);
        }
        return;
    }
    const uint32_t ms = audio.stopRecording();
    leds.setAll(fvb::Colour{});
    leds.show();
    logSoundStats("Recording");
    if (ms == 0) {
        showRow(Sound, "recording failed", kBad);
        return;
    }
    const std::string length = std::to_string(ms / 1000) + "." + std::to_string(ms % 1000 / 100) + "s";
    logger.info("Recorded " + length + ", " + fvb::text::thousands(files.fileSize(kRecordingPath)) + " bytes");
    const auto admins = storage.people.admins();
    if (!telegram || admins.empty() || !network.isConnected()) {
        showRow(Sound, "recorded " + length, kGood);
        return;
    }
    showRow(Sound, "sending " + length, kWaiting);
    const int seconds = static_cast<int>((ms + 500) / 1000);
    if (telegram->sendVoiceFile(admins.front().telegramId, kRecordingPath, seconds < 1 ? 1 : seconds)) {
        showRow(Sound, "sent " + length, kGood);
    } else {
        logger.error("Sending the recording: " + telegram->lastError().description);
        showRow(Sound, "send failed (serial)", kBad);
    }
}

void playRecording() {
    if (audio.isRecording()) return;
    if (!files.exists(kRecordingPath)) {
        showRow(Sound, "record one first", kWaiting);
        return;
    }
    if (audio.play(kRecordingPath)) showRow(Sound, "playing recording", kGood);
    else showRow(Sound, "can't play (serial)", kBad);
}

void playNewestVoiceNote() {
    if (audio.isRecording()) return;
    if (!telegram || !network.isConnected()) {
        showRow(Sound, "needs Telegram", kBad);
        return;
    }
    showRow(Sound, "checking Telegram", kWaiting);
    std::vector<fvb::telegram::Update> updates;
    if (!telegram->getUpdates(updates, 0)) {
        logger.error("Telegram: " + telegram->lastError().description);
        showRow(Sound, "Telegram failed", kBad);
        return;
    }
    std::string fileId;
    for (const auto& u : updates) {
        if (u.type == fvb::telegram::Update::Type::Message && u.message.kind == fvb::telegram::MessageKind::Voice) {
            fileId = u.message.file.fileId;
        }
    }
    if (fileId.empty()) {
        // Nothing new: play the last one fetched, if there is one.
        if (!files.exists(kVoicePath)) {
            showRow(Sound, "send bot a voice note", kWaiting);
            return;
        }
    } else {
        showRow(Sound, "downloading", kWaiting);
        files.makeDir("/check");
        if (!telegram->downloadFile(fileId, kVoicePath)) {
            logger.error("Downloading: " + telegram->lastError().description);
            showRow(Sound, "download failed", kBad);
            return;
        }
        logger.info("Downloaded a voice note, " + fvb::text::thousands(files.fileSize(kVoicePath)) + " bytes");
    }
    if (audio.play(kVoicePath)) showRow(Sound, "playing voice note", kGood);
    else showRow(Sound, "can't play (serial)", kBad);
}

void showRecordingLevel() {
    // How loud the mic is, as a bar of LEDs.
    const uint8_t lit = static_cast<uint8_t>(audio.inputLevel() * leds.count() / 100);
    for (uint8_t i = 0; i < leds.count(); ++i) {
        leds.setPixel(i, i < lit ? fvb::Colour{0, 200, 0} : fvb::Colour{});
    }
    leds.show();
}

}  // namespace

void setup() {
    auto config = M5.config();
    config.serial_baudrate = 0;  // started below, with room for a pasted setup.txt
    M5.begin(config);
    fvb::core2UsePsramForTls();  // before any HTTPS
    Serial.setRxBufferSize(1024);
    Serial.begin(115200);
    leds.begin();
    audio.begin();
    flashLeds(fvb::Colour{255, 255, 255});  // all ten should light white

    drawLabels();
    logger.info("Hardware check, firmware " + fvb::firmwareVersion());

    fvb::setDeviceDescription(fvb::core2Description());
    const bool newVersion = M5.Power.getType() == m5::Power_Class::pmic_axp2101;
    showRow(Model, newVersion ? "Core2 v1.1" : "Core2 (v1.0)", kWhite);
    logger.info(fvb::deviceDescription());

    checkSdCard();
    checkMemory();
    readSetupFile();
    joinWifi();
    waitForClock();
    checkTelegram();

    showRow(Touch, "tap or swipe", kGrey);
    showRow(Buttons, "press each one", kGrey);
    showRow(Sound, "L rec  M play  R note", kGrey);
    logger.info("Sound: left button records (press again to stop and send it to you), middle plays it back,");
    logger.info("right plays the newest voice note sent to the bot.");
    logger.info("To measure the hearing safety cap, type loud and press Enter (stop ends it early).");
}

void loop() {
    if (waitingForPaste) pollPastedSetup();
    else pollCommands();
    input.update();
    fvb::InputEvent event;
    while (input.pollEvent(event)) {
        switch (event.type) {
            case fvb::InputEvent::Type::Tap:
                showRow(Touch, "tap at " + std::to_string(event.x) + "," + std::to_string(event.y), kGood);
                display.fillCircle(event.x, event.y, 6, kGood);
                flashLeds(fvb::Colour{255, 255, 255});
                break;
            case fvb::InputEvent::Type::Swipe:
                showRow(Touch, std::string("swipe ") + swipeName(event.swipe), kGood);
                flashLeds(fvb::Colour{160, 0, 255});
                break;
            case fvb::InputEvent::Type::ButtonPress:
                if (event.button == fvb::Button::Left) {
                    showRow(Buttons, "left (red)", kGood);
                    flashLeds(fvb::Colour{255, 0, 0});
                    toggleRecording();
                } else if (event.button == fvb::Button::Middle) {
                    showRow(Buttons, "middle (green)", kGood);
                    flashLeds(fvb::Colour{0, 255, 0});
                    playRecording();
                } else {
                    showRow(Buttons, "right (blue)", kGood);
                    flashLeds(fvb::Colour{0, 0, 255});
                    playNewestVoiceNote();
                }
                break;
        }
    }

    const uint32_t now = millis();
    if (now - lastRefreshMs >= 1000) {
        lastRefreshMs = now;
        if (clock_.isTimeSet()) {
            // Straight to the screen, not the log, so the serial port isn't flooded.
            display.fillRect(kValueX, Clock * kRowHeight, static_cast<int16_t>(display.width() - kValueX), kRowHeight,
                             fvb::Colour{});
            display.drawText(kValueX, static_cast<int16_t>(Clock * kRowHeight + 4), clockText(), kGood);
        }
        const std::string battery = batteryText();
        if (battery != lastBattery) {
            lastBattery = battery;
            const int8_t level = power.batteryPercent();
            showRow(Battery, battery, level >= 0 && level < 20 ? kBad : kWhite);
        }
    }
    if (wasPlaying && !audio.isPlaying()) {
        logSoundStats("Playing");
        showRow(Sound, "finished playing", kGood);
    }
    wasPlaying = audio.isPlaying();

    // While recording, the LEDs show how loud the mic is. Otherwise a press
    // shows its colour for a second, then the LEDs go back to the chase.
    if (audio.isRecording()) {
        if (now - lastChaseMs >= 60) {
            lastChaseMs = now;
            showRecordingLevel();
        }
    } else if (now - ledsChangedMs >= 1000 && now - lastChaseMs >= 150) {
        lastChaseMs = now;
        chaseLeds();
    }

    delay(10);
}
