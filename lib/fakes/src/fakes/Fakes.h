#pragma once

// In-memory versions of every hardware interface, for tests.
// They record what was asked of them so tests can check it.

#include <algorithm>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "hal/Hardware.h"

namespace fvb {
namespace fakes {

class FakeAudio : public Audio {
public:
    bool play(const std::string& path) override {
        if (!canPlay) return false;
        playing = path;
        ++playCount;
        return true;
    }
    void stopPlayback() override { playing.clear(); }
    bool isPlaying() const override { return !playing.empty(); }
    void setVolume(uint8_t percent) override { volume = percent; }
    bool startRecording(const std::string& path) override {
        if (!canRecord) return false;
        recording = path;
        return true;
    }
    uint32_t stopRecording() override { recording.clear(); return nextRecordingMs; }
    bool isRecording() const override { return !recording.empty(); }
    uint8_t inputLevel() const override { return level; }
    void beep(uint16_t, uint32_t) override { ++beepCount; }
    void playSound(Sound sound, uint8_t volumePercent) override {
        if (!recording.empty()) return;
        sounds.push_back({sound, volumePercent});
    }

    int beepCount = 0;
    // Every alert sound asked for, with its volume, in order.
    std::vector<std::pair<Sound, uint8_t>> sounds;
    std::string playing;
    std::string recording;
    uint8_t volume = 0;
    uint8_t level = 0;
    uint32_t nextRecordingMs = 0;
    bool canPlay = true;
    bool canRecord = true;
    int playCount = 0;
};

class FakeDisplay : public Display {
public:
    uint16_t width() const override { return 320; }
    uint16_t height() const override { return 240; }
    void setOn(bool value) override { on = value; }
    void setBrightness(uint8_t percent) override { brightness = percent; }
    // A circle or piece of text drawn, and where.
    struct Circle {
        int16_t x, y, radius;
        Colour colour;
    };
    struct Text {
        int16_t x, y;
        std::string text;
        uint8_t size;
    };

    void clear() override {
        pending.clear();
        pendingShapes = 0;
        pendingCircles.clear();
        pendingTexts.clear();
    }
    void fillRect(int16_t, int16_t, int16_t, int16_t, Colour) override { ++pendingShapes; }
    void fillCircle(int16_t x, int16_t y, int16_t radius, Colour colour) override {
        ++pendingShapes;
        pendingCircles.push_back({x, y, radius, colour});
    }
    void fillTriangle(int16_t, int16_t, int16_t, int16_t, int16_t, int16_t, Colour) override { ++pendingShapes; }
    void drawText(int16_t x, int16_t y, const std::string& text, Colour, uint8_t size) override {
        pending.push_back(text);
        pendingTexts.push_back({x, y, text, size});
    }
    int16_t textWidth(const std::string& text, uint8_t size) const override {
        return static_cast<int16_t>(text.size() * 6 * size);
    }
    int16_t textHeight(uint8_t size) const override { return static_cast<int16_t>(8 * size); }
    void present() override {
        shown = pending;
        shownShapes = pendingShapes;
        shownCircles = pendingCircles;
        shownTexts = pendingTexts;
        ++presentCount;
    }

    bool shows(const std::string& text) const {
        return std::any_of(shown.begin(), shown.end(),
                           [&](const std::string& s) { return s.find(text) != std::string::npos; });
    }

    bool on = false;
    uint8_t brightness = 100;
    std::vector<std::string> pending;
    std::vector<std::string> shown;
    int pendingShapes = 0;
    int shownShapes = 0;  // shapes in the last screen shown
    std::vector<Circle> pendingCircles;
    std::vector<Circle> shownCircles;  // in the last screen shown, in the order drawn
    std::vector<Text> pendingTexts;
    std::vector<Text> shownTexts;
    int presentCount = 0;
};

class FakeFileStorage : public FileStorage {
public:
    bool isMounted() const override { return mounted; }
    bool exists(const std::string& path) const override { return files.count(path) > 0; }
    bool readFile(const std::string& path, std::string& contents) const override {
        auto it = files.find(path);
        if (it == files.end()) return false;
        contents = it->second;
        return true;
    }
    bool writeFile(const std::string& path, const std::string& contents) override {
        if (readOnly) return false;
        files[path] = contents;
        return true;
    }
    bool appendFile(const std::string& path, const std::string& contents) override {
        if (readOnly) return false;
        files[path] += contents;
        return true;
    }
    bool removeFile(const std::string& path) override { return !readOnly && files.erase(path) > 0; }
    bool renameFile(const std::string& from, const std::string& to) override {
        if (readOnly) return false;
        auto it = files.find(from);
        if (it == files.end()) return false;
        files[to] = it->second;
        files.erase(from);
        return true;
    }
    int64_t fileSize(const std::string& path) const override {
        auto it = files.find(path);
        return it == files.end() ? -1 : static_cast<int64_t>(it->second.size());
    }
    // Folders aren't modelled: a folder "exists" if any file is inside it.
    bool makeDir(const std::string&) override { return true; }
    bool removeDir(const std::string& path) override {
        const std::string prefix = path.back() == '/' ? path : path + "/";
        for (auto it = files.begin(); it != files.end();) {
            it = it->first.rfind(prefix, 0) == 0 ? files.erase(it) : std::next(it);
        }
        return true;
    }
    std::vector<std::string> listDir(const std::string& path) const override {
        const std::string prefix = path.back() == '/' ? path : path + "/";
        std::vector<std::string> names;
        for (const auto& entry : files) {
            if (entry.first.rfind(prefix, 0) != 0) continue;
            std::string rest = entry.first.substr(prefix.size());
            std::string name = rest.substr(0, rest.find('/'));
            if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        }
        return names;
    }
    uint64_t totalBytes() const override { return capacity; }
    uint64_t usedBytes() const override {
        uint64_t used = extraUsed;
        for (const auto& entry : files) used += entry.second.size();
        return used;
    }

    bool mounted = true;
    bool readOnly = false;  // set to make every change fail, like a locked or broken card
    uint64_t capacity = 16ULL * 1024 * 1024 * 1024;
    uint64_t extraUsed = 0;  // pretend space taken, so tests can fill a big card without big files
    std::map<std::string, std::string> files;
};

class FakeSettingsStore : public SettingsStore {
public:
    bool has(const std::string& key) const override { return values.count(key) > 0; }
    std::string getString(const std::string& key, const std::string& fallback) const override {
        auto it = values.find(key);
        return it == values.end() ? fallback : it->second;
    }
    bool setString(const std::string& key, const std::string& value) override {
        if (!isValidKey(key) || !isValidValue(value) || failWrites) return false;
        values[key] = value;
        return true;
    }
    int64_t getInt(const std::string& key, int64_t fallback) const override {
        auto it = values.find(key);
        return it == values.end() ? fallback : std::stoll(it->second);
    }
    bool setInt(const std::string& key, int64_t value) override { return setString(key, std::to_string(value)); }
    bool remove(const std::string& key) override { return values.erase(key) > 0; }

    std::map<std::string, std::string> values;
    bool failWrites = false;  // set to pretend the internal memory is broken
};

class FakeNetwork : public Network {
public:
    bool isConnected() const override { return connected; }
    int8_t signalStrength() const override { return connected ? -60 : 0; }
    HttpResponse request(const HttpRequest& req) override {
        requests.push_back(req);
        if (responses.empty()) return HttpResponse{0, "", "no fake response queued"};
        HttpResponse r = responses.front();
        responses.pop_front();
        if (req.onBodyChunk && r.status != 0) {
            // Hand the body over in small pieces, as a real download would.
            for (size_t i = 0; i < r.body.size(); i += chunkSize) {
                if (!req.onBodyChunk(r.body.data() + i, std::min(chunkSize, r.body.size() - i))) break;
            }
            r.body.clear();
        }
        return r;
    }

    bool connected = true;
    size_t chunkSize = 7;
    std::vector<HttpRequest> requests;
    std::deque<HttpResponse> responses;
};

class FakeClock : public Clock {
public:
    uint64_t millisSinceBoot() const override { return bootMs; }
    bool isTimeSet() const override { return timeSet; }
    int64_t unixTime() const override { return unixSeconds; }
    void sleepMs(uint32_t ms) override { bootMs += ms; unixSeconds += ms / 1000; }

    uint64_t bootMs = 0;
    bool timeSet = false;
    int64_t unixSeconds = 0;
};

class FakeLeds : public Leds {
public:
    FakeLeds() : pending(10, Colour{1, 1, 1}), shown(10, Colour{1, 1, 1}) {}
    uint8_t count() const override { return 10; }
    void setPixel(uint8_t index, Colour colour) override { if (index < pending.size()) pending[index] = colour; }
    void setAll(Colour colour) override { std::fill(pending.begin(), pending.end(), colour); }
    void show() override { shown = pending; ++showCount; }

    bool allShown(Colour colour) const {
        return std::all_of(shown.begin(), shown.end(), [&](Colour c) { return c == colour; });
    }

    std::vector<Colour> pending;
    std::vector<Colour> shown;
    int showCount = 0;
};

class FakePower : public Power {
public:
    int8_t batteryPercent() const override { return battery; }
    bool isCharging() const override { return charging; }
    bool isPluggedIn() const override { return pluggedIn; }

    int8_t battery = 100;
    bool charging = false;
    bool pluggedIn = true;
};

class FakeInput : public Input {
public:
    void update() override { ++updateCount; }
    bool pollEvent(InputEvent& event) override {
        if (queue.empty()) return false;
        event = queue.front();
        queue.pop_front();
        return true;
    }
    void press(Button button) {
        InputEvent e;
        e.type = InputEvent::Type::ButtonPress;
        e.button = button;
        queue.push_back(e);
    }
    void tap(int16_t x, int16_t y) {
        InputEvent e;
        e.type = InputEvent::Type::Tap;
        e.x = x;
        e.y = y;
        queue.push_back(e);
    }
    void swipe(SwipeDirection direction) {
        InputEvent e;
        e.type = InputEvent::Type::Swipe;
        e.swipe = direction;
        queue.push_back(e);
    }

    std::deque<InputEvent> queue;
    int updateCount = 0;
};

class FakeLogger : public Logger {
public:
    void log(Level level, const std::string& message) override { lines.emplace_back(level, message); }

    bool contains(const std::string& text) const {
        return std::any_of(lines.begin(), lines.end(),
                           [&](const auto& l) { return l.second.find(text) != std::string::npos; });
    }

    std::vector<std::pair<Level, std::string>> lines;
};

// All the fakes together, plus a Hardware that points at them.
struct FakeHardware {
    FakeAudio audio;
    FakeDisplay display;
    FakeFileStorage files;
    FakeSettingsStore settings;
    FakeNetwork network;
    FakeClock clock;
    FakeLeds leds;
    FakePower power;
    FakeInput input;
    FakeLogger log;

    Hardware hardware{audio, display, files, settings, network, clock, leds, power, input, log};
};

}  // namespace fakes
}  // namespace fvb
