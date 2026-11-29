#pragma once

// Core2 versions of the hardware interfaces.
//
// Everything except installing updates is real as of ticket 2.2. Sound is in
// Core2Audio.h. Installing updates comes in ticket 2.7; until then it's a
// placeholder.

#include "hal/FirmwareInstaller.h"
#include "hal/Hardware.h"
#include "hal/Random.h"

#include <string>
#include <vector>

namespace fvb {

// The screen and the SD card share one connection (the SPI bus). Anything that
// uses either holds this lock for as long as it needs the bus, so two tasks
// (the screen on one, sound or Telegram on another) never use it at once.
// It can be taken again by a task that already holds it.
class BusLock {
public:
    BusLock();
    ~BusLock();
    BusLock(const BusLock&) = delete;
    BusLock& operator=(const BusLock&) = delete;
};

class Core2Clock : public Clock {
public:
    uint64_t millisSinceBoot() const override;
    bool isTimeSet() const override;
    int64_t unixTime() const override;
    void sleepMs(uint32_t ms) override;

    // Starts setting the clock from internet time servers (NTP), and keeps it
    // right from then on (the ESP32 checks again every hour). The clock is kept
    // in UTC; local time is worked out by app/time, never by the C library.
    // Call once Wi-Fi is connected (ticket 2.4). Safe to call again on reconnect.
    void startInternetTime();
};

class Core2SerialLogger : public Logger {
public:
    void log(Level level, const std::string& message) override;
};

class Core2Power : public Power {
public:
    int8_t batteryPercent() const override;
    bool isCharging() const override;
    bool isPluggedIn() const override;
};

// The screen. With begin(true), everything is drawn into a picture of the
// whole screen held in PSRAM, and present() sends the finished picture to the
// screen in one go, so it never flickers. Without it (the hardware check),
// drawing goes straight to the screen.
class Core2Display : public Display {
public:
    // Call once after M5.begin(). False if there wasn't memory for the picture,
    // in which case drawing goes straight to the screen.
    bool begin(bool buffered);

    uint16_t width() const override;
    uint16_t height() const override;
    void setOn(bool on) override;
    void setBrightness(uint8_t percent) override;
    void clear() override;
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, Colour colour) override;
    void fillCircle(int16_t centreX, int16_t centreY, int16_t radius, Colour colour) override;
    void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, Colour colour) override;
    void drawLine(float x0, float y0, float x1, float y1, float thickness, Colour colour) override;
    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, Colour colour) override;
    void drawText(int16_t x, int16_t y, const std::string& text, Colour colour = Colour{255, 255, 255},
                  uint8_t size = 2) override;
    int16_t textWidth(const std::string& text, uint8_t size = 2) const override;
    int16_t textHeight(uint8_t size = 2) const override;
    void present() override;
    bool drawPhoto(const std::string& path, int16_t centreX, int16_t centreY, int16_t radius, bool dimmed) override;
    bool drawInitial(const std::string& letter, int16_t centreX, int16_t centreY, int16_t radius,
                     Colour colour) override;

private:
    // A photo already decoded and cropped to a circle, so redrawing the home
    // screen every second doesn't decode the JPEG every time.
    struct CachedPhoto {
        std::string key;     // path, and whether it's dimmed
        int64_t fileSize = 0;  // to notice when the photo is replaced
        void* sprite = nullptr;  // an M5Canvas
        uint32_t lastUsed = 0;
    };
    // Enough for every contact at both sizes, so swiping never waits on a decode.
    static constexpr int kPhotoCacheSize = 24;
    CachedPhoto photos_[kPhotoCacheSize];
    uint32_t photoUses_ = 0;

    // Where each letter's ink sits, measured once per letter and size, so it
    // can be centred exactly: key "<letter>|<font>", value its centre's offset
    // from the point it's drawn at.
    struct InkCentre {
        std::string key;
        int16_t dx = 0, dy = 0;
    };
    std::vector<InkCentre> inkCentres_;

    void* canvas_ = nullptr;  // an M5Canvas, kept out of this header
    uint8_t brightness_ = 70;
};

class Core2Input : public Input {
public:
    void update() override;
    bool pollEvent(InputEvent& event) override;

private:
    static constexpr int kQueueSize = 8;
    // Taps and swipes below this line are on the three touch buttons, which
    // M5Unified reports as button presses instead.
    static constexpr int16_t kScreenBottom = 240;
    void push(const InputEvent& event);
    InputEvent queue_[kQueueSize];
    int head_ = 0;
    int count_ = 0;
};

// ---- SD card ----

// The microSD card, formatted FAT32. Shares its connection (the SPI bus) with
// the screen, so every method holds the BusLock.
class Core2FileStorage : public FileStorage {
public:
    // Call once after M5.begin(). Returns false if there's no card, or it can't be read.
    bool begin();

    bool isMounted() const override { return mounted_; }
    bool exists(const std::string& path) const override;
    bool readFile(const std::string& path, std::string& contents) const override;
    bool writeFile(const std::string& path, const std::string& contents) override;
    bool appendFile(const std::string& path, const std::string& contents) override;
    bool removeFile(const std::string& path) override;
    bool renameFile(const std::string& from, const std::string& to) override;
    int64_t fileSize(const std::string& path) const override;
    bool makeDir(const std::string& path) override;
    bool removeDir(const std::string& path) override;
    std::vector<std::string> listDir(const std::string& path) const override;
    uint64_t totalBytes() const override;
    uint64_t usedBytes() const override;

private:
    bool write(const std::string& path, const std::string& contents, bool append);
    bool removeTree(const std::string& path);
    bool mounted_ = false;
};

// ---- Internal memory (NVS) ----

class Core2SettingsStore : public SettingsStore {
public:
    // Call once in setup(). Internal memory isn't ready while global objects are
    // being made, so this can't happen in the constructor.
    bool begin();

    bool has(const std::string& key) const override;
    std::string getString(const std::string& key, const std::string& fallback = "") const override;
    bool setString(const std::string& key, const std::string& value) override;
    int64_t getInt(const std::string& key, int64_t fallback = 0) const override;
    bool setInt(const std::string& key, int64_t value) override;
    bool remove(const std::string& key) override;

private:
    bool ready_ = false;
};

// ---- Wi-Fi and HTTPS ----

// Makes secure connections keep their memory in PSRAM rather than the small
// internal memory. Call once at start-up, before any HTTPS request.
void core2UsePsramForTls();

// Joins a Wi-Fi network, waiting up to timeoutMs. Remembering several networks
// and the setup hotspot come in ticket 2.4.
bool core2JoinWifi(const std::string& name, const std::string& password, uint32_t timeoutMs);

// HTTPS requests over Wi-Fi. Each Core2Network keeps its own connection open
// between requests, so the box can have one for the long poll and one for
// sending, as the desktop build does. Servers are checked against the root
// certificates in RootCertificates.h, and plain HTTP is refused.
class Core2Network : public Network {
public:
    Core2Network();
    ~Core2Network() override;

    bool isConnected() const override;
    int8_t signalStrength() const override;
    std::string wifiName() const override;
    HttpResponse request(const HttpRequest& request) override;

private:
    struct Connection;  // the TLS client and HTTP client, kept out of this header
    Connection* connection_;
};

// ---- LEDs ----

// The 10 RGB LEDs on the M5GO Bottom2 base (the one with the side light bars).
class Core2Leds : public Leds {
public:
    void begin();
    uint8_t count() const override { return 10; }
    void setPixel(uint8_t index, Colour colour) override;
    void setAll(Colour colour) override;
    void show() override;
};

// The ESP32's hardware random number generator, for invite codes. Truly
// random once Wi-Fi is on (it uses radio noise).
class Core2Random : public Random {
public:
    uint32_t next() override;
};

// Which Core2 this is, for /status. The two hardware versions use different
// power chips, which M5Unified tells apart. Call after M5.begin().
std::string core2Description();

// ---- Placeholders ----


// Installing over the air comes in ticket 2.7 (using the ESP32's two app
// slots and its automatic rollback). Until then it refuses, but restarting
// works.
class Core2PlaceholderFirmwareInstaller : public FirmwareInstaller {
public:
    bool begin(size_t, const std::string&, std::string& error) override {
        error = "installing updates on the device isn't built yet";
        return false;
    }
    bool write(const uint8_t*, size_t) override { return false; }
    bool finish(std::string& error) override {
        error = "installing updates on the device isn't built yet";
        return false;
    }
    void abort() override {}
    void restart() override;
    void markGood() override {}
};

}  // namespace fvb
