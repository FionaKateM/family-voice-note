#include "platform/core2/Core2Hardware.h"

#include <Adafruit_NeoPixel.h>
#include <M5Unified.h>
#include <sys/time.h>

namespace fvb {

// ---- Bus lock ----

namespace {
SemaphoreHandle_t busMutex() {
    static SemaphoreHandle_t mutex = xSemaphoreCreateRecursiveMutex();
    return mutex;
}
}  // namespace

BusLock::BusLock() { xSemaphoreTakeRecursive(busMutex(), portMAX_DELAY); }
BusLock::~BusLock() { xSemaphoreGiveRecursive(busMutex()); }

// ---- Random numbers ----

uint32_t Core2Random::next() { return esp_random(); }

// ---- Clock ----

uint64_t Core2Clock::millisSinceBoot() const { return millis(); }

bool Core2Clock::isTimeSet() const {
    // Anything before 2024 means the clock hasn't been set from the internet yet.
    return unixTime() > 1704067200;
}

int64_t Core2Clock::unixTime() const {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return tv.tv_sec;
}

void Core2Clock::sleepMs(uint32_t ms) { delay(ms); }

void Core2PlaceholderFirmwareInstaller::restart() { ESP.restart(); }

void Core2Clock::startInternetTime() {
    // Offsets of 0: the system clock stays in UTC.
    configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
}

// ---- Logger ----

void Core2SerialLogger::log(Level level, const std::string& message) {
    static const char* names[] = {"debug", "info", "warning", "error"};
    Serial.printf("[%s] %s\n", names[static_cast<int>(level)], message.c_str());
}

// ---- Power ----

int8_t Core2Power::batteryPercent() const { return static_cast<int8_t>(M5.Power.getBatteryLevel()); }

bool Core2Power::isCharging() const { return M5.Power.isCharging() == m5::Power_Class::is_charging; }

bool Core2Power::isPluggedIn() const { return M5.Power.getVBUSVoltage() > 4000; }

// ---- Display ----

namespace {
// Where drawing goes: the picture in memory if there is one, otherwise the screen.
lgfx::LovyanGFX& target(void* canvas) {
    if (canvas != nullptr) return *static_cast<M5Canvas*>(canvas);
    return M5.Display;
}
}  // namespace

bool Core2Display::begin(bool buffered) {
    if (!buffered) return true;
    BusLock lock;
    auto* canvas = new M5Canvas(&M5.Display);
    canvas->setPsram(true);
    canvas->setColorDepth(16);
    if (canvas->createSprite(M5.Display.width(), M5.Display.height()) == nullptr) {
        delete canvas;
        return false;
    }
    canvas_ = canvas;
    return true;
}

uint16_t Core2Display::width() const {
    BusLock lock;
    return M5.Display.width();
}
uint16_t Core2Display::height() const {
    BusLock lock;
    return M5.Display.height();
}

void Core2Display::setOn(bool on) {
    BusLock lock;
    M5.Display.setBrightness(on ? brightness_ * 255 / 100 : 0);
}

void Core2Display::setBrightness(uint8_t percent) {
    BusLock lock;
    brightness_ = percent > 100 ? 100 : percent;
    M5.Display.setBrightness(brightness_ * 255 / 100);
}

void Core2Display::clear() {
    BusLock lock;
    target(canvas_).fillScreen(TFT_BLACK);
}

static uint16_t toColour565(Colour c) { return M5.Display.color565(c.r, c.g, c.b); }

void Core2Display::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, Colour colour) {
    BusLock lock;
    target(canvas_).fillRect(x, y, w, h, toColour565(colour));
}

void Core2Display::fillCircle(int16_t centreX, int16_t centreY, int16_t radius, Colour colour) {
    BusLock lock;
    target(canvas_).fillCircle(centreX, centreY, radius, toColour565(colour));
}

void Core2Display::fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2,
                                Colour colour) {
    BusLock lock;
    target(canvas_).fillTriangle(x0, y0, x1, y1, x2, y2, toColour565(colour));
}

void Core2Display::drawText(int16_t x, int16_t y, const std::string& text, Colour colour, uint8_t size) {
    BusLock lock;
    auto& gfx = target(canvas_);
    gfx.setTextColor(toColour565(colour));  // no background, so text can sit on shapes
    gfx.setTextSize(size);
    gfx.drawString(text.c_str(), x, y);
}

int16_t Core2Display::textWidth(const std::string& text, uint8_t size) const {
    BusLock lock;
    auto& gfx = target(canvas_);
    gfx.setTextSize(size);
    return static_cast<int16_t>(gfx.textWidth(text.c_str()));
}

int16_t Core2Display::textHeight(uint8_t size) const {
    BusLock lock;
    auto& gfx = target(canvas_);
    gfx.setTextSize(size);
    return static_cast<int16_t>(gfx.fontHeight());
}

void Core2Display::present() {
    if (canvas_ == nullptr) return;  // drawing already went straight to the screen
    BusLock lock;
    static_cast<M5Canvas*>(canvas_)->pushSprite(0, 0);
}

// ---- Input ----

void Core2Input::push(const InputEvent& event) {
    if (count_ == kQueueSize) return;  // drop if nobody is reading
    queue_[(head_ + count_) % kQueueSize] = event;
    ++count_;
}

void Core2Input::update() {
    M5.update();

    InputEvent e;
    e.type = InputEvent::Type::ButtonPress;
    if (M5.BtnA.wasPressed()) { e.button = Button::Left; push(e); }
    if (M5.BtnB.wasPressed()) { e.button = Button::Middle; push(e); }
    if (M5.BtnC.wasPressed()) { e.button = Button::Right; push(e); }

    // Taps and swipes on the screen itself. Touches that start on the three
    // buttons under the screen are left to the button checks above.
    const auto touch = M5.Touch.getDetail();
    if (touch.base_y < kScreenBottom) {
        if (touch.wasClicked()) {
            InputEvent tap;
            tap.type = InputEvent::Type::Tap;
            tap.x = touch.x;
            tap.y = touch.y;
            push(tap);
        } else if (touch.wasFlicked()) {
            const int dx = touch.distanceX();
            const int dy = touch.distanceY();
            InputEvent swipe;
            swipe.type = InputEvent::Type::Swipe;
            if (abs(dx) >= abs(dy)) {
                swipe.swipe = dx < 0 ? SwipeDirection::Left : SwipeDirection::Right;
            } else {
                swipe.swipe = dy < 0 ? SwipeDirection::Up : SwipeDirection::Down;
            }
            push(swipe);
        }
    }
}

bool Core2Input::pollEvent(InputEvent& event) {
    if (count_ == 0) return false;
    event = queue_[head_];
    head_ = (head_ + 1) % kQueueSize;
    --count_;
    return true;
}

// ---- LEDs ----

namespace {
// The M5GO Bottom2 base's LEDs are on pin 25.
constexpr int kLedPin = 25;
constexpr uint8_t kLedCount = 10;
// Full brightness is harsh close up and draws a lot of power. Ticket 2.5
// decides the real level; this keeps testing comfortable.
constexpr uint8_t kLedBrightness = 40;  // out of 255
Adafruit_NeoPixel ledStrip(kLedCount, kLedPin, NEO_GRB + NEO_KHZ800);
}  // namespace

void Core2Leds::begin() {
    ledStrip.begin();
    ledStrip.setBrightness(kLedBrightness);
    ledStrip.clear();
    ledStrip.show();
}

void Core2Leds::setPixel(uint8_t index, Colour colour) {
    if (index < kLedCount) ledStrip.setPixelColor(index, colour.r, colour.g, colour.b);
}

void Core2Leds::setAll(Colour colour) {
    for (uint8_t i = 0; i < kLedCount; ++i) setPixel(i, colour);
}

void Core2Leds::show() { ledStrip.show(); }

// ---- Which Core2 ----

std::string core2Description() {
    switch (M5.Power.getType()) {
        case m5::Power_Class::pmic_axp192:
            return "M5Stack Core2 (first version, AXP192 power chip)";
        case m5::Power_Class::pmic_axp2101:
            return "M5Stack Core2 v1.1 (AXP2101 power chip)";
        default:
            return "M5Stack Core2 (power chip not recognised)";
    }
}

}  // namespace fvb
