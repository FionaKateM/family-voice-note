// Entry point for the real device (M5Stack Core2).
//
// The same box as the desktop build (src/desktop_main.cpp), on real hardware:
//   - the screens run in loop(), on core 1
//   - Telegram (the bot's long poll and replies) runs on a task of its own
//   - sending (the outbox, downloads, reactions, copies for admins) runs on
//     another, with its own connection, so it never waits behind the long poll
//   - sound decodes and encodes on core 0 (see Core2Audio)
//
// As on the laptop, one lock (boxLock) is held by anything that touches the
// box's storage or sends replies, and by each loop of the screens. Waiting for
// Telegram and uploading happen without it, so the screen keeps moving. The
// screen and SD card also share a lower-level lock (BusLock), so two tasks
// never use that connection at once.
//
// Updates (ticket 2.7): see Core2FirmwareInstaller for installing and going
// back. The update test build (pio run -e core2-updatetest) is this same file
// with FVB_UPDATE_TEST defined: it looks for updates in a GitHub pre-release
// that no real box ever looks at, and its version and any deliberate fault come
// from build flags (see platformio.ini and docs/updates.md).
//
// Ticket 2.4 adds the full Wi-Fi setup (the setup hotspot when no known network
// works). Until then the box tries its known networks at start-up and again
// whenever Wi-Fi drops.

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include <mutex>

#include "app/App.h"
#include "app/Version.h"
#include "app/bot/Bot.h"
#include "app/invites/InviteFlows.h"
#include "app/messages/Messaging.h"
#include "app/settings/AdminSettings.h"
#include "app/settings/MovedCountry.h"
#include "app/time/Location.h"
#include "app/updates/Updates.h"
#include "platform/core2/Core2Audio.h"
#include "platform/core2/Core2FirmwareInstaller.h"
#include "platform/core2/Core2Hardware.h"
#include "telegram/TelegramClient.h"

#if (defined(FVB_TEST_BREAK_CRASH) || defined(FVB_TEST_BREAK_CRASH_EARLY) || defined(FVB_TEST_BREAK_NO_TELEGRAM)) && \
    !defined(FVB_UPDATE_TEST)
#error "Deliberate faults are only for the core2-updatetest build"
#endif

// The Arduino framework normally tells the bootloader a new version is fine the
// moment it starts. Returning true stops it, so the bootloader still goes back
// if the new version crashes before setup() gets going; setup() then takes over
// (Core2FirmwareInstaller::startUp).
extern "C" bool verifyRollbackLater() { return true; }

namespace {

// How long to try each known Wi-Fi network.
constexpr uint32_t kWifiTryMs = 15000;
// How long to wait before trying Wi-Fi again after it's dropped.
constexpr uint32_t kWifiRetryMs = 30000;

// Stack sizes. Making a secure (TLS) connection needs a good deal of stack.
constexpr uint32_t kTelegramStack = 20 * 1024;
constexpr uint32_t kSendingStack = 20 * 1024;
constexpr UBaseType_t kNetworkPriority = 1;  // the same as loop()
constexpr BaseType_t kNetworkCore = 1;

fvb::Core2Display display;
fvb::Core2FileStorage files;
fvb::Core2SettingsStore settings;
fvb::Core2Network network;      // the bot's long poll and replies
fvb::Core2Network sendNetwork;  // sending, on its own connection
fvb::Core2Clock clock_;
fvb::Core2Leds leds;
fvb::Core2Power power;
fvb::Core2Input input;
fvb::Core2SerialLogger logger;
fvb::Core2Audio audio(logger);
fvb::Core2Random random_;
fvb::Core2FirmwareInstaller installer(settings, logger);

fvb::Hardware hardware{audio, display, files, settings, network, clock_, leds, power, input, logger};
fvb::App app(hardware);

std::mutex boxLock;

// Made in setup(), once the bot token has been read from internal memory.
fvb::telegram::TelegramClient* telegramClient = nullptr;
fvb::telegram::TelegramClient* sendClient = nullptr;
fvb::Bot* bot = nullptr;
fvb::InviteFlows* inviteFlows = nullptr;
fvb::AdminSettings* adminSettings = nullptr;
fvb::MovedCountry* movedCountry = nullptr;
fvb::Updates* updates = nullptr;
fvb::Messaging* messaging = nullptr;

uint32_t lastWifiTryMs = 0;

void joinKnownWifi() {
    lastWifiTryMs = millis();
    std::vector<fvb::WifiNetwork> known;
    {
        std::lock_guard<std::mutex> lock(boxLock);
        known = app.storage().settings.wifiNetworks();
    }
    for (const auto& wifi : known) {
        logger.info("Trying Wi-Fi network " + wifi.ssid);
        if (fvb::core2JoinWifi(wifi.ssid, wifi.password, kWifiTryMs)) {
            logger.info("On Wi-Fi, signal " + std::to_string(network.signalStrength()) + " dBm");
            clock_.startInternetTime();
            return;
        }
    }
    logger.warning(known.empty() ? "No Wi-Fi networks saved. Put a setup.txt with WIFI_SSID on the SD card."
                                 : "Couldn't join any known Wi-Fi network");
}

void waitMs(uint32_t ms) {
    if (ms > 0) vTaskDelay(pdMS_TO_TICKS(ms));
}

// The bot: the long poll, and everything that answers what arrives.
void telegramTask(void*) {
    bool updateReported = false;
    bool locationChecked = false;
    while (bot->state() != fvb::Bot::State::TokenRejected) {
        if (!network.isConnected()) {
            waitMs(1000);
            continue;
        }
        uint32_t wait;
        if (bot->state() == fvb::Bot::State::NotConnected) {
            wait = bot->connect();
        } else if (bot->state() == fvb::Bot::State::Connected) {
            std::lock_guard<std::mutex> lock(boxLock);
            bot->resume();
            wait = 0;
        } else if (!updateReported) {
            // Once connected after starting: say how an update went, if there was one.
            updateReported = true;
            std::lock_guard<std::mutex> lock(boxLock);
            updates->afterStart();
            wait = 0;
        } else if (!locationChecked) {
            // Once connected: if this is a different Wi-Fi network from last
            // time, check whether the box has moved country.
            locationChecked = true;
            bool check;
            {
                std::lock_guard<std::mutex> lock(boxLock);
                check = movedCountry->shouldCheck(network.wifiName());
            }
            if (check) {
                const fvb::LocationGuess guess = fvb::LocationService(network).guess();
                std::lock_guard<std::mutex> lock(boxLock);
                movedCountry->check(network.wifiName(), guess);
            }
            wait = 0;
        } else {
            fvb::Updates::Task updateTask;
            {
                std::lock_guard<std::mutex> lock(boxLock);
                updateTask = updates->prepare();
            }
            if (updateTask.kind != fvb::Updates::Task::Kind::None) {
                const fvb::Updates::Result result = updates->run(updateTask);
                std::lock_guard<std::mutex> lock(boxLock);
                updates->finish(updateTask, result);
                continue;
            }
            std::vector<fvb::telegram::Update> received;
            wait = bot->poll(received);
            std::lock_guard<std::mutex> lock(boxLock);
            bot->handle(received);
        }
        waitMs(wait);
    }
    logger.error("Telegram turned down the bot token. Put a setup.txt with a new BOT_TOKEN on the SD card.");
    vTaskDelete(nullptr);
}

// Sending: the outbox, downloads, reactions and copies for admins.
void sendingTask(void*) {
    while (true) {
        if (!network.isConnected()) {
            waitMs(1000);
            continue;
        }
        fvb::Messaging::Task task;
        uint32_t wait;
        {
            std::lock_guard<std::mutex> lock(boxLock);
            wait = messaging->prepare(task);
        }
        if (task.kind != fvb::Messaging::Task::Kind::None) {
            messaging->run(task);
            std::lock_guard<std::mutex> lock(boxLock);
            messaging->finish(task);
            continue;
        }
        waitMs(wait < 100 ? 100 : wait);
    }
}

void logMemory(const char* when) {
    logger.info(std::string("Free memory ") + when + ": " +
                std::to_string(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024) +
                " KB internal, " + std::to_string(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024) + " KB PSRAM");
}

}  // namespace

void setup() {
    Serial.begin(115200);
    if (!settings.begin()) logger.error("Internal memory (NVS) couldn't be opened");
#ifdef FVB_TEST_BREAK_CRASH_EARLY
    // Update test: crash before our own code can count starts, so only the
    // bootloader can send the box back.
    logger.error("UPDATE TEST: crashing on purpose before start-up checks");
    delay(500);
    abort();
#endif
    // As early as possible: is this a new version on trial? May go back to the
    // previous version straight away.
    installer.startUp();
#ifdef FVB_TEST_BREAK_CRASH
    logger.error("UPDATE TEST: crashing on purpose in 3 seconds");
    delay(3000);
    abort();
#endif

    auto config = M5.config();
    M5.begin(config);
    fvb::core2UsePsramForTls();  // before any HTTPS

    fvb::setDeviceDescription(fvb::core2Description());
    logger.info("Family Voice Box " + fvb::firmwareVersion() + " on " + fvb::deviceDescription());

#ifdef FVB_UPDATE_TEST
    logger.warning(std::string("UPDATE TEST BUILD: updates come from the \"") +
                   fvb::ReleaseLocation::kUpdateTestTag + "\" pre-release. Type update to install from it.");
#endif
    if (!files.begin()) logger.warning("No SD card found");
    leds.begin();
    audio.begin();
    if (!display.begin(true)) logger.warning("No memory for the screen picture, so the screen will flicker");

    app.begin();  // reads setup.txt from the SD card, if there is one
    joinKnownWifi();

    if (!app.storage().settings.hasBotToken()) {
        logger.warning("No bot token yet, so Telegram is off. Put a setup.txt on the SD card and restart.");
        logMemory("at start");
        return;
    }

    const std::string token = app.storage().settings.botToken();
    telegramClient = new fvb::telegram::TelegramClient(network, files, logger, token);
    sendClient = new fvb::telegram::TelegramClient(sendNetwork, files, logger, token);
    bot = new fvb::Bot(*telegramClient, app.storage(), settings, clock_, logger);
    inviteFlows = new fvb::InviteFlows(*bot, app.storage(), settings, random_);
    adminSettings = new fvb::AdminSettings(*bot, app.storage(), *inviteFlows, files, network, power);
    movedCountry = new fvb::MovedCountry(*bot, *telegramClient, app.storage(), settings, logger);
#ifdef FVB_UPDATE_TEST
    const fvb::ReleaseLocation releases = fvb::ReleaseLocation::updateTest();
#else
    const fvb::ReleaseLocation releases = fvb::ReleaseLocation::github();
#endif
    updates = new fvb::Updates(*bot, *telegramClient, app.storage(), settings, clock_, logger, network, installer,
                               releases);
    adminSettings->setUpdateHandler([](fvb::Context& ctx) { updates->ask(ctx); });
    messaging = new fvb::Messaging(*bot, *sendClient, app.storage(), clock_, logger);

#ifdef FVB_TEST_BREAK_NO_TELEGRAM
    logger.error("UPDATE TEST: not starting Telegram on purpose");
#else
    if (xTaskCreatePinnedToCore(telegramTask, "telegram", kTelegramStack, nullptr, kNetworkPriority, nullptr,
                                kNetworkCore) != pdPASS) {
        logger.error("Couldn't start the Telegram task (not enough memory)");
    }
#endif
    if (xTaskCreatePinnedToCore(sendingTask, "sending", kSendingStack, nullptr, kNetworkPriority, nullptr,
                                kNetworkCore) != pdPASS) {
        logger.error("Couldn't start the sending task (not enough memory)");
    }
    logMemory("at start");
}

#ifdef FVB_UPDATE_TEST
// Update test: typing "update" into the serial monitor installs whatever is in
// the update-test pre-release, as if the first admin had pressed Yes.
void pollTestCommands() {
    static std::string line;
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c != '\n' && c != '\r') {
            if (line.size() < 32) line += c;
            continue;
        }
        if (line == "update" && updates != nullptr) {
            std::lock_guard<std::mutex> lock(boxLock);
            const auto admins = app.storage().people.admins();
            if (admins.empty()) {
                logger.warning("UPDATE TEST: no admin to tell");
            } else {
                logger.info("UPDATE TEST: checking the update-test pre-release");
                updates->checkAndInstall(admins.front().telegramId, "The update test");
            }
        }
        line.clear();
    }
}
#endif

void loop() {
    {
        std::lock_guard<std::mutex> lock(boxLock);
        app.tick();
        // A new version on trial goes back if it can't reach Telegram in time.
        installer.tick(network.isConnected(), millis());
    }
#ifdef FVB_UPDATE_TEST
    pollTestCommands();
#endif
    if (!network.isConnected() && millis() - lastWifiTryMs > kWifiRetryMs) joinKnownWifi();

    static uint32_t lastMemoryLogMs = 0;
    if (millis() - lastMemoryLogMs > 5 * 60 * 1000) {
        lastMemoryLogMs = millis();
        logMemory("now");
    }
    delay(10);
}
