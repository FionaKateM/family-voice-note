#pragma once

#include <cmath>
#include <cstdint>
#include <string>

#include "hal/Colour.h"

namespace fvb {

// The 320x240 screen. (0, 0) is the top left corner.
//
// Deliberately basic: shapes, text and round photos for the screens. Ticket
// 2.5 decides whether this grows further (nicer fonts) or LVGL takes over drawing.
class Display {
public:
    virtual ~Display() = default;

    virtual uint16_t width() const = 0;
    virtual uint16_t height() const = 0;

    // Turns the backlight off for quiet hours. Drawing still works while off.
    virtual void setOn(bool on) = 0;
    virtual void setBrightness(uint8_t percent) = 0;

    // Fills the whole screen with black.
    virtual void clear() = 0;
    virtual void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, Colour colour) = 0;
    virtual void fillCircle(int16_t centreX, int16_t centreY, int16_t radius, Colour colour) = 0;
    virtual void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2,
                              Colour colour) = 0;

    // A rectangle with rounded corners, exactly w by h. A radius of half the
    // height makes a pill. Smooth on displays that can; this default is made of
    // rectangles and circles, sized so the corners never stick out.
    virtual void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, Colour colour) {
        const int16_t most = static_cast<int16_t>(((w < h ? w : h) - 1) / 2);
        const int16_t r = radius < most ? radius : most;
        fillRect(static_cast<int16_t>(x + r), y, static_cast<int16_t>(w - 2 * r), h, colour);
        fillRect(x, static_cast<int16_t>(y + r), w, static_cast<int16_t>(h - 2 * r), colour);
        fillCircle(static_cast<int16_t>(x + r), static_cast<int16_t>(y + r), r, colour);
        fillCircle(static_cast<int16_t>(x + w - 1 - r), static_cast<int16_t>(y + r), r, colour);
        fillCircle(static_cast<int16_t>(x + r), static_cast<int16_t>(y + h - 1 - r), r, colour);
        fillCircle(static_cast<int16_t>(x + w - 1 - r), static_cast<int16_t>(y + h - 1 - r), r, colour);
    }

    // A ring: the band between `innerRadius` and `outerRadius`, centred on
    // (centreX, centreY). Used for the unread glow, drawn as many thin rings.
    // This default fills the whole outer circle, which is right when rings are
    // drawn from the outside in (each covers the middle of the last); displays
    // that can fill just the band do, which is much less work.
    virtual void fillRing(int16_t centreX, int16_t centreY, int16_t innerRadius, int16_t outerRadius, Colour colour) {
        (void)innerRadius;
        fillCircle(centreX, centreY, outerRadius, colour);
    }

    // A straight line `thickness` pixels wide. Displays that can draw smooth
    // (anti-aliased) lines do; this default makes it from two triangles.
    virtual void drawLine(float x0, float y0, float x1, float y1, float thickness, Colour colour) {
        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length == 0) return;
        const float ox = -dy / length * thickness / 2;
        const float oy = dx / length * thickness / 2;
        auto px = [](float v) { return static_cast<int16_t>(std::lround(v)); };
        fillTriangle(px(x0 + ox), px(y0 + oy), px(x1 + ox), px(y1 + oy), px(x1 - ox), px(y1 - oy), colour);
        fillTriangle(px(x0 + ox), px(y0 + oy), px(x1 - ox), px(y1 - oy), px(x0 - ox), px(y0 - oy), colour);
    }

    // Text with its top left corner at (x, y). Size 1 is small print, 2 is
    // normal, and bigger sizes are for single letters or numbers.
    virtual void drawText(int16_t x, int16_t y, const std::string& text, Colour colour = Colour{255, 255, 255},
                          uint8_t size = 2) = 0;
    // How wide drawText would make this text, in pixels. Used for centring.
    virtual int16_t textWidth(const std::string& text, uint8_t size = 2) const = 0;
    virtual int16_t textHeight(uint8_t size = 2) const = 0;

    // Draws a JPEG photo from the SD card as a circle, cropped to fill it, with
    // its centre at (centreX, centreY). Dimmed photos are drawn darker (asleep).
    // False if this display can't draw photos or the file isn't a JPEG it can
    // read; the screens then draw a coloured circle with an initial instead.
    virtual bool drawPhoto(const std::string& path, int16_t centreX, int16_t centreY, int16_t radius, bool dimmed) {
        (void)path;
        (void)centreX;
        (void)centreY;
        (void)radius;
        (void)dimmed;
        return false;
    }

    // Draws a single letter (a contact's initial, when they have no photo) in a
    // smooth font, its ink centred on (centreX, centreY), sized for a circle of
    // `radius`. False if this display has no smooth font; the screens then use
    // drawText instead.
    virtual bool drawInitial(const std::string& letter, int16_t centreX, int16_t centreY, int16_t radius,
                             Colour colour) {
        (void)letter;
        (void)centreX;
        (void)centreY;
        (void)radius;
        (void)colour;
        return false;
    }

    // Sends everything drawn since the last present() to the screen.
    virtual void present() = 0;
};

}  // namespace fvb
