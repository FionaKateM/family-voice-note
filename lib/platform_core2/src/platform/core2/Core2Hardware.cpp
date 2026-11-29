#include "platform/core2/Core2Hardware.h"

#include <Adafruit_NeoPixel.h>
#include <M5Unified.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <sys/stat.h>
#include <sys/time.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/screens/JpegSize.h"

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

// Circles, triangles and lines are anti-aliased: their edges blend into what's
// behind them, rather than stepping pixel by pixel.
void Core2Display::fillCircle(int16_t centreX, int16_t centreY, int16_t radius, Colour colour) {
    BusLock lock;
    target(canvas_).fillSmoothCircle(centreX, centreY, radius, toColour565(colour));
}

void Core2Display::fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2,
                                Colour colour) {
    BusLock lock;
    auto& gfx = target(canvas_);
    const uint16_t c = toColour565(colour);
    gfx.fillTriangle(x0, y0, x1, y1, x2, y2, c);
    // There's no smooth triangle, so smooth its edges with thin smooth lines.
    gfx.drawSmoothLine(x0, y0, x1, y1, c);
    gfx.drawSmoothLine(x1, y1, x2, y2, c);
    gfx.drawSmoothLine(x2, y2, x0, y0, c);
}

void Core2Display::fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, Colour colour) {
    BusLock lock;
    const int16_t most = static_cast<int16_t>((w < h ? w : h) / 2);
    target(canvas_).fillSmoothRoundRect(x, y, w, h, radius < most ? radius : most, toColour565(colour));
}

void Core2Display::drawLine(float x0, float y0, float x1, float y1, float thickness, Colour colour) {
    BusLock lock;
    target(canvas_).drawWideLine(static_cast<int32_t>(std::lround(x0)), static_cast<int32_t>(std::lround(y0)),
                                 static_cast<int32_t>(std::lround(x1)), static_cast<int32_t>(std::lround(y1)),
                                 thickness / 2, toColour565(colour));
}

namespace {

// Text in smooth fonts. The screens ask for sizes 1 to 6 (the built-in pixel
// font's sizes, 8 pixels high per size); each is the nearest real size of
// DejaVu Sans, never scaled. DejaVu only has plain English letters, so text with
// anything else in it (accents, other alphabets) uses IPA Gothic, which has
// them, at the nearest size.
bool plainAscii(const std::string& text) {
    for (unsigned char c : text) {
        if (c >= 0x80) return false;
    }
    return true;
}

const lgfx::IFont* fontFor(const std::string& text, uint8_t size) {
    if (plainAscii(text)) {
        switch (size) {
            case 0:
            case 1: return &fonts::DejaVu9;
            case 2: return &fonts::DejaVu18;
            case 3: return &fonts::DejaVu24;
            case 4: return &fonts::DejaVu40;
            case 5: return &fonts::DejaVu40;
            case 6: return &fonts::DejaVu56;
            default: return &fonts::DejaVu72;
        }
    }
    switch (size) {
        case 0:
        case 1: return &fonts::lgfxJapanGothicP_12;
        case 2: return &fonts::lgfxJapanGothicP_20;
        case 3: return &fonts::lgfxJapanGothicP_24;
        case 4: return &fonts::lgfxJapanGothicP_32;
        default: return &fonts::lgfxJapanGothicP_40;
    }
}

}  // namespace

void Core2Display::drawText(int16_t x, int16_t y, const std::string& text, Colour colour, uint8_t size) {
    BusLock lock;
    auto& gfx = target(canvas_);
    gfx.setFont(fontFor(text, size));
    gfx.setTextSize(1);
    gfx.setTextDatum(textdatum_t::top_left);
    gfx.setTextColor(toColour565(colour));  // no background, so text can sit on shapes
    gfx.drawString(text.c_str(), x, y);
}

int16_t Core2Display::textWidth(const std::string& text, uint8_t size) const {
    BusLock lock;
    auto& gfx = target(canvas_);
    gfx.setFont(fontFor(text, size));
    gfx.setTextSize(1);
    return static_cast<int16_t>(gfx.textWidth(text.c_str()));
}

int16_t Core2Display::textHeight(uint8_t size) const {
    BusLock lock;
    auto& gfx = target(canvas_);
    gfx.setFont(fontFor("A", size));
    gfx.setTextSize(1);
    return static_cast<int16_t>(gfx.fontHeight());
}

void Core2Display::present() {
    if (canvas_ == nullptr) return;  // drawing already went straight to the screen
    BusLock lock;
    static_cast<M5Canvas*>(canvas_)->pushSprite(0, 0);
}

namespace {

// Pixels outside the circle are this colour, and left out when the photo is
// drawn. A pure magenta that no photo pixel will be after the circle is cut.
constexpr uint16_t kTransparent = 0xF81F;

// Makes a decoded, circle-cropped photo. Returns nullptr if the file can't be
// read or isn't a JPEG the decoder understands (it can't do progressive ones).
M5Canvas* makePhoto(const std::string& path, int16_t radius, bool dimmed) {
    // Read the file into PSRAM.
    uint8_t* data = nullptr;
    size_t size = 0;
    {
        BusLock lock;
        File f = SD.open(path.c_str(), FILE_READ);
        if (!f) return nullptr;
        size = f.size();
        if (size > 0 && size < 512 * 1024) {
            data = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (data != nullptr && f.read(data, size) != size) {
                heap_caps_free(data);
                data = nullptr;
            }
        }
        f.close();
    }
    if (data == nullptr) return nullptr;

    uint16_t w = 0, h = 0;
    const int16_t diameter = static_cast<int16_t>(radius * 2);
    auto* sprite = new M5Canvas(&M5.Display);
    sprite->setPsram(true);
    sprite->setColorDepth(16);
    bool ok = jpegSize(data, size, w, h) && sprite->createSprite(diameter, diameter) != nullptr;
    if (ok) {
        sprite->fillSprite(TFT_BLACK);
        // Scale so the shorter side fills the circle, and centre it: the photo
        // is cropped, never squashed or shown with gaps.
        const float scale = static_cast<float>(diameter) / (w < h ? w : h);
        const int32_t offX = static_cast<int32_t>((w * scale - diameter) / 2);
        const int32_t offY = static_cast<int32_t>((h * scale - diameter) / 2);
        ok = sprite->drawJpg(data, size, 0, 0, diameter, diameter, offX, offY, scale, scale);
    }
    heap_caps_free(data);
    if (!ok) {
        delete sprite;
        return nullptr;
    }

    // Asleep: darker.
    if (dimmed) {
        for (int16_t y = 0; y < diameter; ++y) {
            for (int16_t x = 0; x < diameter; ++x) {
                const uint16_t c = sprite->readPixel(x, y);
                const uint8_t r = ((c >> 11) & 0x1F) * 2 / 5, g = ((c >> 5) & 0x3F) * 2 / 5, b = (c & 0x1F) * 2 / 5;
                sprite->drawPixel(x, y, static_cast<uint16_t>((r << 11) | (g << 5) | b));
            }
        }
    }
    // Cut out the circle: everything outside it becomes transparent.
    for (int16_t y = 0; y < diameter; ++y) {
        const float dy = y + 0.5f - radius;
        const float half = std::sqrt(std::max(0.0f, static_cast<float>(radius) * radius - dy * dy));
        const int16_t left = static_cast<int16_t>(std::lround(radius - half));
        const int16_t right = static_cast<int16_t>(std::lround(radius + half));
        if (left > 0) sprite->fillRect(0, y, left, 1, kTransparent);
        if (right < diameter) sprite->fillRect(right, y, diameter - right, 1, kTransparent);
    }
    return sprite;
}

}  // namespace

// Each photo is decoded once, at the size of the big photo on the contacts
// list, and kept. Other sizes (the side contacts, the top bar, the sizes in
// between while the list slides) are scaled down from it, smoothly. Decoding
// is the slow part, so it never happens mid-slide.
// The same as kPhotoRadius in lib/app/src/app/screens/ScreenLayout.h.
constexpr int16_t kPhotoDecodeRadius = 78;

uint16_t blend565(uint16_t a, uint16_t b, float amountOfB) {
    auto mixed = [amountOfB](int x, int y) { return static_cast<int>(x + (y - x) * amountOfB + 0.5f); };
    const int r = mixed((a >> 11) & 0x1F, (b >> 11) & 0x1F);
    const int g = mixed((a >> 5) & 0x3F, (b >> 5) & 0x3F);
    const int bl = mixed(a & 0x1F, b & 0x1F);
    return static_cast<uint16_t>((r << 11) | (g << 5) | bl);
}

// A photo's round edge is cut pixel by pixel, which looks jagged against
// what's behind it (most of all the unread glow). These smooth it: before the
// photo goes on, remember what's under the edge; afterwards, blend each edge
// pixel between that and the photo by how much of the pixel the circle covers.
struct EdgePixel {
    int16_t x, y;
    float cover;  // 0 outside the circle, 1 inside
    int16_t inX, inY;  // the next pixel in towards the centre: certainly photo
    uint16_t behind;
};

std::vector<EdgePixel> edgeOf(lgfx::LovyanGFX& gfx, int16_t cx, int16_t cy, int16_t radius) {
    std::vector<EdgePixel> edge;
    const float r = static_cast<float>(radius);
    const float inner = (r - 1.0f) * (r - 1.0f), outer = (r + 1.0f) * (r + 1.0f);
    for (int16_t y = static_cast<int16_t>(cy - radius - 1); y <= cy + radius + 1; ++y) {
        if (y < 0 || y >= gfx.height()) continue;
        for (int16_t x = static_cast<int16_t>(cx - radius - 1); x <= cx + radius + 1; ++x) {
            if (x < 0 || x >= gfx.width()) continue;
            const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;  // the photo's pixels are centred this way
            const float d2 = dx * dx + dy * dy;
            if (d2 <= inner || d2 >= outer) continue;
            const float d = std::sqrt(d2);
            const float cover = std::min(1.0f, std::max(0.0f, r + 0.5f - d));
            if (cover <= 0.0f || cover >= 1.0f) continue;
            EdgePixel p;
            p.x = x;
            p.y = y;
            p.cover = cover;
            p.inX = static_cast<int16_t>(x - std::lround(dx / d * 1.5f));
            p.inY = static_cast<int16_t>(y - std::lround(dy / d * 1.5f));
            p.behind = gfx.readPixel(x, y);
            edge.push_back(p);
        }
    }
    return edge;
}

void smoothEdge(lgfx::LovyanGFX& gfx, const std::vector<EdgePixel>& edge) {
    // Read every photo colour first, so a pixel already smoothed isn't used.
    std::vector<uint16_t> photo(edge.size());
    for (size_t i = 0; i < edge.size(); ++i) photo[i] = gfx.readPixel(edge[i].inX, edge[i].inY);
    for (size_t i = 0; i < edge.size(); ++i) {
        gfx.drawPixel(edge[i].x, edge[i].y, blend565(edge[i].behind, photo[i], edge[i].cover));
    }
}

bool Core2Display::drawPhoto(const std::string& path, int16_t centreX, int16_t centreY, int16_t radius, bool dimmed) {
    if (radius <= 0) return false;
    const std::string key = path + (dimmed ? "|dim" : "");
    struct stat st;
    if (stat(("/sd" + path).c_str(), &st) != 0) return false;
    const int64_t fileSize = st.st_size;

    CachedPhoto* found = nullptr;
    CachedPhoto* oldest = &photos_[0];
    for (auto& p : photos_) {
        if (p.key == key && p.sprite != nullptr) found = &p;
        if (p.lastUsed < oldest->lastUsed) oldest = &p;
    }
    if (found != nullptr && found->fileSize != fileSize) {  // the photo has been replaced
        delete static_cast<M5Canvas*>(found->sprite);
        found->sprite = nullptr;
        found->key.clear();
        found = nullptr;
    }
    if (found == nullptr) {
        M5Canvas* sprite = makePhoto(path, kPhotoDecodeRadius, dimmed);
        if (sprite == nullptr) return false;
        if (oldest->sprite != nullptr) delete static_cast<M5Canvas*>(oldest->sprite);
        oldest->key = key;
        oldest->fileSize = fileSize;
        oldest->sprite = sprite;
        found = oldest;
    }
    found->lastUsed = ++photoUses_;

    BusLock lock;
    auto& gfx = target(canvas_);
    auto* sprite = static_cast<M5Canvas*>(found->sprite);
    const std::vector<EdgePixel> edge = edgeOf(gfx, centreX, centreY, radius);
    if (radius == kPhotoDecodeRadius) {
        sprite->pushSprite(&gfx, centreX - radius, centreY - radius, kTransparent);
    } else {
        const float zoom = static_cast<float>(radius) / kPhotoDecodeRadius;
        sprite->pushRotateZoomWithAA(&gfx, centreX, centreY, 0, zoom, zoom, kTransparent);
    }
    smoothEdge(gfx, edge);
    return true;
}

void Core2Display::fillRing(int16_t centreX, int16_t centreY, int16_t innerRadius, int16_t outerRadius, Colour colour) {
    BusLock lock;
    // Only the band, not the whole circle. Not smoothed, which doesn't matter
    // here: the glow's rings sit next to rings of nearly the same colour. The
    // band reaches to `outerRadius` itself, overlapping the next ring out by a
    // pixel so there are no gaps (rings are drawn from the outside in, so the
    // overlap is drawn over).
    target(canvas_).fillArc(centreX, centreY, outerRadius, innerRadius, 0, 360, toColour565(colour));
}

bool Core2Display::drawInitial(const std::string& letter, int16_t centreX, int16_t centreY, int16_t radius,
                               Colour colour) {
    // DejaVu Sans at its own size, never scaled, so the edges stay smooth.
    // The fonts only have plain letters and numbers; anything else falls back.
    if (letter.size() != 1 || static_cast<unsigned char>(letter[0]) < 0x21 ||
        static_cast<unsigned char>(letter[0]) > 0x7E) {
        return false;
    }
    const lgfx::GFXfont* font = &fonts::DejaVu18;
    int fontIndex = 18;
    if (radius >= 60) {
        font = &fonts::DejaVu72;
        fontIndex = 72;
    } else if (radius >= 30) {
        font = &fonts::DejaVu40;
        fontIndex = 40;
    } else if (radius >= 24) {
        font = &fonts::DejaVu24;
        fontIndex = 24;
    }

    BusLock lock;
    const std::string key = letter + "|" + std::to_string(fontIndex);
    const InkCentre* found = nullptr;
    for (const auto& c : inkCentres_) {
        if (c.key == key) found = &c;
    }
    if (found == nullptr) {
        // Draw it once off-screen and find where the ink is.
        M5Canvas scratch(&M5.Display);
        scratch.setColorDepth(1);
        const int16_t size = static_cast<int16_t>(fontIndex * 3 / 2);
        if (scratch.createSprite(size, size) == nullptr) return false;
        scratch.fillSprite(0);
        scratch.setFont(font);
        scratch.setTextDatum(textdatum_t::top_left);
        scratch.setTextColor(1);
        scratch.drawString(letter.c_str(), 0, 0);
        int16_t minX = size, minY = size, maxX = -1, maxY = -1;
        for (int16_t y = 0; y < size; ++y) {
            for (int16_t x = 0; x < size; ++x) {
                if (scratch.readPixel(x, y) == 0) continue;
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
        scratch.deleteSprite();
        if (maxX < 0) return false;  // nothing drawn
        inkCentres_.push_back(InkCentre{key, static_cast<int16_t>((minX + maxX + 1) / 2),
                                        static_cast<int16_t>((minY + maxY + 1) / 2)});
        found = &inkCentres_.back();
    }

    auto& gfx = target(canvas_);
    gfx.setFont(font);
    gfx.setTextDatum(textdatum_t::top_left);
    gfx.setTextSize(1);
    gfx.setTextColor(toColour565(colour));
    gfx.drawString(letter.c_str(), centreX - found->dx, centreY - found->dy);
    return true;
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
