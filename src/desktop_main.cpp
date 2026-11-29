// Entry point for the laptop version of the box.
//
//   .pio/build/desktop/program                 run until Ctrl+C (press it twice to quit
//                                              without waiting). Once a bot token has been
//                                              saved, the box answers on Telegram
//   .pio/build/desktop/program --data <folder> use a different data folder
//   .pio/build/desktop/program --ticks <n>     stop after n loops (used by CI)
//   .pio/build/desktop/program --setup <file>  copy a setup file onto the pretend SD card
//                                              first, e.g. --setup secrets/setup.txt
//   .pio/build/desktop/program --scale <n>     make the window n times the real screen size
//                                              (default 2)
//   .pio/build/desktop/program --try-telegram  run a test bot against real Telegram
//                                              instead of the box (see docs/telegram.md)
//   .pio/build/desktop/program --wifi <name>   pretend to be on this Wi-Fi network (default
//                                              "Laptop"). A name the box hasn't seen before
//                                              makes it check which country it's in, as it
//                                              does on the device after moving
//   .pio/build/desktop/program --battery <n>   pretend to be on battery at n%, to try the
//                                              low battery alerts (20%, 10% and 5%)
//   .pio/build/desktop/program --offline-hours <n>
//                                              pretend the box was last online n hours ago,
//                                              to try the offline alert (over 24 hours)
//   .pio/build/desktop/program --release-folder <folder>
//                                              look for updates in a folder made by
//                                              scripts/make-release.sh instead of on GitHub
//   .pio/build/desktop/program --undo-update   act as if the last pretend update didn't
//                                              start properly, so the box went back to the
//                                              version it was on before
//
// The box's screen opens in a window. Keys 1, 2 and 3 (or the left, down and
// right arrows) are the three buttons. Click the screen to tap it, drag across
// it to swipe. Closing the window stops the box. Sound needs ffmpeg installed.
//
// --setup copies the file rather than moving it, because the box deletes setup.txt
// from its card once read. Your original stays where it is.
//
// The data folder (default "desktop-data") holds:
//   sdcard/  stands in for the SD card
//   nvs/     stands in for the ESP32's internal memory
//   firmware/ the last pretend update (see DesktopFirmwareInstaller)

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "app/App.h"
#include "app/Version.h"
#include "app/bot/Bot.h"
#include "app/invites/InviteFlows.h"
#include "app/messages/Messaging.h"
#include "app/settings/AdminSettings.h"
#include "app/settings/MovedCountry.h"
#include "app/time/Location.h"
#include "app/updates/Updates.h"
#include "platform/desktop/DesktopAudio.h"
#include "platform/desktop/DesktopBasics.h"
#include "platform/desktop/DesktopFileStorage.h"
#include "platform/desktop/DesktopFirmwareInstaller.h"
#include "platform/desktop/DesktopNetwork.h"
#include "platform/desktop/DesktopRandom.h"
#include "platform/desktop/DesktopSettingsStore.h"
#include "platform/desktop/DesktopWindow.h"
#include "platform/desktop/PixelCanvas.h"
#include "platform/desktop/StopRequest.h"
#include "platform/desktop/TryTelegram.h"
#include "telegram/TelegramClient.h"

int main(int argc, char** argv) {
    std::filesystem::path dataFolder = "desktop-data";
    long maxTicks = -1;
    std::filesystem::path setupFile;
    bool tryTelegram = false;
    int windowScale = 2;
    std::string wifiName = "Laptop";
    int battery = -1;       // -1: plugged in, as a laptop normally is
    long offlineHours = 0;  // 0: don't pretend
    std::string releaseFolder;
    bool undoUpdate = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            dataFolder = argv[++i];
        } else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) {
            maxTicks = std::atol(argv[++i]);
        } else if (std::strcmp(argv[i], "--setup") == 0 && i + 1 < argc) {
            setupFile = argv[++i];
        } else if (std::strcmp(argv[i], "--wifi") == 0 && i + 1 < argc) {
            wifiName = argv[++i];
        } else if (std::strcmp(argv[i], "--battery") == 0 && i + 1 < argc) {
            battery = std::atoi(argv[++i]);
            if (battery < 0 || battery > 100) battery = -1;
        } else if (std::strcmp(argv[i], "--offline-hours") == 0 && i + 1 < argc) {
            offlineHours = std::atol(argv[++i]);
        } else if (std::strcmp(argv[i], "--release-folder") == 0 && i + 1 < argc) {
            std::error_code ec;
            releaseFolder = std::filesystem::absolute(argv[++i], ec).string();
        } else if (std::strcmp(argv[i], "--undo-update") == 0) {
            undoUpdate = true;
        } else if (std::strcmp(argv[i], "--try-telegram") == 0) {
            tryTelegram = true;
        } else if (std::strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            windowScale = std::atoi(argv[++i]);
            if (windowScale < 1 || windowScale > 6) windowScale = 2;
        } else {
            std::fprintf(stderr,
                         "Usage: %s [--data <folder>] [--ticks <n>] [--setup <file>] [--scale <n>] [--wifi <name>]\n"
                         "          [--battery <n>] [--offline-hours <n>] [--release-folder <folder>] [--undo-update]\n"
                         "          [--try-telegram]\n",
                         argv[0]);
            return 2;
        }
    }

    fvb::installStopHandler();
    fvb::setDeviceDescription("Laptop (desktop build)");

    fvb::DesktopFileStorage files(dataFolder / "sdcard");
    fvb::DesktopSettingsStore settings(dataFolder / "nvs");
    fvb::DesktopNetwork network;
    network.setWifiName(wifiName);
    fvb::DesktopClock clock;
    fvb::DesktopLeds leds;
    fvb::DesktopPower power;
    if (battery >= 0) {
        power.battery = static_cast<int8_t>(battery);
        power.pluggedIn = false;
    }
    fvb::DesktopLogger logger;

    // After a pretend update, act as that version (unless this build is newer).
    fvb::DesktopFirmwareInstaller installer(dataFolder / "firmware", logger);
    if (undoUpdate) installer.forget();
    const std::string pretendVersion = installer.installedVersion();
    if (fvb::version::isNewer(pretendVersion, fvb::kFirmwareVersion)) {
        fvb::setPretendFirmwareVersion(pretendVersion);
    } else if (!pretendVersion.empty()) {
        installer.forget();
    }

    if (!setupFile.empty()) {
        std::error_code ec;
        std::filesystem::copy_file(setupFile, dataFolder / "sdcard" / "setup.txt",
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            std::fprintf(stderr, "Couldn't copy %s: %s\n", setupFile.string().c_str(), ec.message().c_str());
            return 2;
        }
    }

    if (tryTelegram) return fvb::runTelegramTryOut(dataFolder);

    // The screen, buttons and LEDs, in a window.
    fvb::PixelCanvas display;
    fvb::DesktopWindow window(display, leds);
    std::string windowError;
    if (!window.open(windowScale, windowError)) {
        std::fprintf(stderr, "Couldn't open the window: %s\n", windowError.c_str());
        return 1;
    }
    fvb::DesktopWindowInput input(window);
    fvb::DesktopAudio audio(dataFolder / "sdcard", logger);
    audio.begin();  // if sound doesn't work, the box carries on without it

    fvb::Hardware hardware{audio, display, files, settings, network, clock, leds, power, input, logger};
    fvb::App app(hardware);

    app.begin();
    if (offlineHours > 0) app.housekeeping().setLastOnline(clock.unixTime() - offlineHours * 3600);

    // Telegram runs on its own thread, the way the device will run network work
    // on its own core (ticket 2.3). Waiting for messages happens without the lock;
    // anything that touches storage or sends replies holds it, and so does tick().
    std::mutex boxLock;
    std::thread telegramThread;
    fvb::telegram::TelegramClient telegramClient(network, files, logger, app.storage().settings.botToken());
    fvb::Bot bot(telegramClient, app.storage(), settings, clock, logger);
    fvb::DesktopRandom random;
    fvb::InviteFlows inviteFlows(bot, app.storage(), settings, random);
    fvb::AdminSettings adminSettings(bot, app.storage(), inviteFlows, files, network, power);
    fvb::MovedCountry movedCountry(bot, telegramClient, app.storage(), settings, logger);
    bool locationChecked = false;
    fvb::Updates updates(bot, telegramClient, app.storage(), settings, clock, logger, network, installer,
                         releaseFolder.empty() ? fvb::ReleaseLocation::github()
                                               : fvb::ReleaseLocation::folder(releaseFolder));
    adminSettings.setUpdateHandler([&updates](fvb::Context& ctx) { updates.ask(ctx); });
    bool updateReported = false;

    // Sending (the outbox, downloads, 👀 reactions, copies for admins) has its own
    // connection and thread, so it never waits behind the bot's long poll.
    fvb::DesktopNetwork sendNetwork;
    fvb::telegram::TelegramClient sendClient(sendNetwork, files, logger, app.storage().settings.botToken());
    fvb::Messaging messaging(bot, sendClient, app.storage(), clock, logger);
    std::thread messagingThread;

    // Ctrl+C abandons a request only while connecting or waiting for new
    // messages. A reply that's being sent is let finish, so a message is never
    // marked as handled with its answer cut off.
    std::atomic<bool> telegramWaiting{false};
    network.setCancelCheck([&telegramWaiting] { return fvb::stopRequested() && telegramWaiting.load(); });

    if (app.storage().settings.hasBotToken()) {
        telegramThread = std::thread([&] {
            while (!fvb::stopRequested() && bot.state() != fvb::Bot::State::TokenRejected) {
                uint32_t waitMs;
                if (bot.state() == fvb::Bot::State::NotConnected) {
                    telegramWaiting = true;
                    waitMs = bot.connect();
                    telegramWaiting = false;
                } else if (bot.state() == fvb::Bot::State::Connected) {
                    std::lock_guard<std::mutex> lock(boxLock);
                    bot.resume();
                    waitMs = 0;
                } else if (!updateReported) {
                    // Once connected after starting: say how an update went, if
                    // there was one, and keep the firmware that's running.
                    updateReported = true;
                    std::lock_guard<std::mutex> lock(boxLock);
                    updates.afterStart();
                    waitMs = 0;
                } else if (!locationChecked) {
                    // Once connected: if this is a different Wi-Fi network from
                    // last time, check whether the box has moved country. Asking
                    // the location service is slow, so it's done without the lock.
                    locationChecked = true;
                    bool check;
                    {
                        std::lock_guard<std::mutex> lock(boxLock);
                        check = movedCountry.shouldCheck(network.wifiName());
                    }
                    if (check) {
                        const fvb::LocationGuess guess = fvb::LocationService(network).guess();
                        std::lock_guard<std::mutex> lock(boxLock);
                        movedCountry.check(network.wifiName(), guess);
                    }
                    waitMs = 0;
                } else {
                    // Checking for and installing updates. Talking to GitHub
                    // happens without the lock, like the location check.
                    fvb::Updates::Task updateTask;
                    {
                        std::lock_guard<std::mutex> lock(boxLock);
                        updateTask = updates.prepare();
                    }
                    if (updateTask.kind != fvb::Updates::Task::Kind::None) {
                        const fvb::Updates::Result result = updates.run(updateTask);
                        std::lock_guard<std::mutex> lock(boxLock);
                        updates.finish(updateTask, result);  // stops the program after an install
                        continue;
                    }

                    std::vector<fvb::telegram::Update> received;
                    telegramWaiting = true;
                    waitMs = bot.poll(received);
                    telegramWaiting = false;
                    // Anything just received is left for next time: Telegram
                    // sends it again because the box never confirmed it.
                    if (fvb::stopRequested()) break;
                    std::lock_guard<std::mutex> lock(boxLock);
                    bot.handle(received);
                }
                // Wait in small pieces so Ctrl+C is noticed quickly.
                for (uint32_t waited = 0; waited < waitMs && !fvb::stopRequested(); waited += 100) {
                    clock.sleepMs(100);
                }
            }
        });
    }

    if (app.storage().settings.hasBotToken()) {
        messagingThread = std::thread([&] {
            while (!fvb::stopRequested()) {
                // Choosing and recording hold the lock; talking to Telegram doesn't,
                // so the screen keeps moving during an upload. An upload already
                // under way is let finish when Ctrl+C is pressed, so a voice note
                // is never sent twice.
                fvb::Messaging::Task task;
                uint32_t waitMs;
                {
                    std::lock_guard<std::mutex> lock(boxLock);
                    waitMs = messaging.prepare(task);
                }
                if (task.kind != fvb::Messaging::Task::Kind::None) {
                    messaging.run(task);
                    std::lock_guard<std::mutex> lock(boxLock);
                    messaging.finish(task);
                    continue;
                }
                for (uint32_t waited = 0; waited < waitMs && !fvb::stopRequested(); waited += 100) {
                    clock.sleepMs(100);
                }
            }
        });
    }

    while (!fvb::stopRequested() && (maxTicks < 0 || static_cast<long>(app.tickCount()) < maxTicks)) {
        {
            std::lock_guard<std::mutex> lock(boxLock);
            app.tick();
        }
        clock.sleepMs(10);
    }

    fvb::requestStop();  // for when --ticks ran out rather than Ctrl+C
    if (telegramThread.joinable()) telegramThread.join();
    if (messagingThread.joinable()) messagingThread.join();
    logger.info("Stopped after " + std::to_string(app.tickCount()) + " loops");
    return 0;
}
