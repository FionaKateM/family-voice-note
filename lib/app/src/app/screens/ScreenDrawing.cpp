// Drawing for the rough screens (see Screens.h). Plain shapes only: no photos
// or proper icons yet. Nothing a child needs depends on the text; the text is
// for parents and for trying things out.

#include <cmath>
#include <cstdio>
#include <string>

#include "app/Version.h"
#include "app/Names.h"
#include "app/screens/ScreenLayout.h"
#include "app/screens/Screens.h"
#include "app/storage/Bin.h"
#include "app/storage/Paths.h"
#include "app/time/PosixTimeZone.h"
#include "app/time/TimeChecks.h"
#include "app/time/TimeZones.h"

namespace fvb {

using namespace layout;

namespace {

const Colour kBackground{18, 22, 38};
const Colour kPanel{48, 58, 92};
const Colour kWhite{255, 255, 255};
const Colour kGrey{140, 146, 165};
const Colour kDimGrey{60, 66, 88};
const Colour kControl{62, 74, 112};       // the round buttons for scrolling and listening
const Colour kControlOff{32, 38, 58};     // the same, when there's nothing to do
const Colour kNoButton{96, 104, 130};     // "no" on the confirm screen: grey, not red
const Colour kRecordingBand{48, 4, 8};    // the bar along the top while recording
const Colour kRed{225, 50, 50};
const Colour kDarkRed{70, 8, 12};
const Colour kGreen{40, 175, 80};
const Colour kBlue{50, 120, 230};
const Colour kOrange{240, 150, 30};
const Colour kYellow{245, 210, 60};

// A colour per contact, so they're easy to tell apart before photos exist.
const Colour kContactColours[] = {
    {214, 96, 77}, {66, 146, 198}, {116, 170, 80}, {170, 110, 200},
    {230, 160, 50}, {60, 170, 160}, {200, 90, 150}, {120, 130, 210},
};

// The glow behind the photo of a contact with unread messages (ticket 2.10).
// Soft blue (red, gold and white were tried on the device first). Tune on the device.
const Colour kGlow{90, 170, 255};

// `a` mixed with `b`: 0 is all `a`, 255 all `b`.
Colour mix(Colour a, Colour b, int amount) {
    auto one = [amount](uint8_t x, uint8_t y) { return static_cast<uint8_t>(x + (y - x) * amount / 255); };
    return Colour{one(a.r, b.r), one(a.g, b.g), one(a.b, b.b)};
}

// A soft glow round a photo of `radius`: one-pixel rings fading smoothly out
// into the background, drawn before the photo. The fade eases off (strongest
// next to the photo, then tailing away), so there's no visible outer edge.
// About 11 pixels round the big photo, 6 round a side one, so the glow round
// the middle photo stays clear of the top of the screen.
void unreadGlow(Display& d, int16_t cx, int16_t cy, int16_t radius) {
    const int width = radius * 15 / 100 > 5 ? radius * 15 / 100 : 5;
    const int strongest = 150;  // out of 255: gentle, never the full colour
    for (int i = width; i >= 1; --i) {  // outermost (faintest) first
        const int left = width - i + 1;  // width next to the photo, 1 at the outer edge
        // Halfway between a straight fade and an eased one: soft at the edge
        // without fading away too soon.
        const int strength = strongest * (left * left + left * width) / (2 * width * width);
        d.fillRing(cx, cy, static_cast<int16_t>(radius + i - 1), static_cast<int16_t>(radius + i),
                   mix(kBackground, kGlow, strength));
    }
}

// "Zzz": three letters rising up and to the left, the last biggest, centred
// on (cx, cy). `scale` is in 82ths: 82 is the size on the big photo. The same
// letters are on an asleep contact's photo and on the quiet hours screen.
void zzz(Display& d, int16_t cx, int16_t cy, int scale) {
    struct Letter {
        const char* text;
        int dx, dy;  // centre, in 82ths of `scale`, from the middle of the three
        uint8_t size;
    };
    const Letter letters[] = {{"z", 19, 16, 2}, {"z", -3, 3, 2}, {"Z", -16, -19, 3}};
    for (const Letter& l : letters) {
        const int scaled = (l.size * scale + 41) / 82;  // rounded, so 78 keeps the same sizes as 82
        const uint8_t size = static_cast<uint8_t>(scaled > 1 ? scaled : 1);
        const int16_t x = static_cast<int16_t>(cx + l.dx * scale / 82 - d.textWidth(l.text, size) / 2);
        const int16_t y = static_cast<int16_t>(cy + l.dy * scale / 82 - d.textHeight(size) / 2);
        d.drawText(x, y, l.text, kWhite, size);
    }
}

// "Zzz" on top of an asleep contact's darkened photo, small, following the
// inside of its bottom left edge (each letter about 60/82 of the radius from
// the centre, 20, 45 and 70 degrees round from straight down). Well away from
// the unread badge, top right.
void sleepingLetters(Display& d, int16_t cx, int16_t cy, int16_t radius) {
    zzz(d, static_cast<int16_t>(cx - 39 * radius / 82), static_cast<int16_t>(cy + 39 * radius / 82), radius);
}

Colour dim(Colour c) { return Colour{static_cast<uint8_t>(c.r / 3), static_cast<uint8_t>(c.g / 3), static_cast<uint8_t>(c.b / 3)}; }

// A straight line `thickness` pixels wide. Smooth on the Core2.
void thickLine(Display& d, float x0, float y0, float x1, float y1, float thickness, Colour colour) {
    d.drawLine(x0, y0, x1, y1, thickness, colour);
}

void centredText(Display& d, int16_t centreX, int16_t y, const std::string& text, Colour colour, uint8_t size) {
    d.drawText(static_cast<int16_t>(centreX - d.textWidth(text, size) / 2), y, text, colour, size);
}

// Text cut down to fit `maxWidth`: at `size` if it fits, otherwise one size
// smaller, otherwise cut short with "..". `size` is set to the size to draw it
// at. Long names on small screens.
std::string fitted(Display& d, const std::string& text, int16_t maxWidth, uint8_t& size) {
    if (d.textWidth(text, size) <= maxWidth) return text;
    if (size > 1) --size;
    if (d.textWidth(text, size) <= maxWidth) return text;
    std::string cut = text;
    while (!cut.empty()) {
        // Drop one character from the end (all of its bytes, if it's not plain ASCII).
        do {
            cut.pop_back();
        } while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80);
        if (!cut.empty()) {
            const unsigned char last = static_cast<unsigned char>(cut.back());
            if (last >= 0xC0) cut.pop_back();  // a lead byte left on its own
        }
        while (!cut.empty() && cut.back() == ' ') cut.pop_back();
        if (d.textWidth(cut + "..", size) <= maxWidth) return cut + "..";
    }
    return "..";
}

// Pointing right if `right`, otherwise left. Centred on (cx, cy) by its width,
// then nudged a little towards the point: the point end is mostly empty, so
// exactly centred looks too far back. Draw it at the circle's centre, with no
// offset of your own.
void playTriangle(Display& d, int16_t cx, int16_t cy, int16_t size, bool right, Colour colour) {
    const int16_t s = size;
    const int16_t back = static_cast<int16_t>((s * 3 + 2) / 4);  // from the centre to the flat side
    const int16_t tip = static_cast<int16_t>(s * 3 / 2 - back);   // from the centre to the point
    if (right) {
        d.fillTriangle(cx - back, cy - s, cx - back, cy + s, cx + tip, cy, colour);
    } else {
        d.fillTriangle(cx + back, cy - s, cx + back, cy + s, cx - tip, cy, colour);
    }
}

// An open arrowhead, like < or >, for moving between contacts. Deliberately
// not a filled triangle, which means play. Pointing right if `right`.
void chevron(Display& d, int16_t cx, int16_t cy, int16_t size, bool right, Colour colour) {
    const float half = size / 2.0f;
    const float tipX = right ? cx + half : cx - half;
    const float backX = right ? cx - half : cx + half;
    thickLine(d, backX, cy - size, tipX, cy, 5, colour);
    thickLine(d, tipX, cy, backX, cy + size, 5, colour);
    d.fillCircle(static_cast<int16_t>(tipX), cy, 2, colour);  // rounds off the point
}

// The same, pointing up or down, for scrolling the conversation.
void chevronUpDown(Display& d, int16_t cx, int16_t cy, int16_t size, bool up, Colour colour) {
    const float half = size / 2.0f;
    const float tipY = up ? cy - half : cy + half;
    const float backY = up ? cy + half : cy - half;
    thickLine(d, cx - size, backY, cx, tipY, 5, colour);
    thickLine(d, cx, tipY, cx + size, backY, 5, colour);
    d.fillCircle(cx, static_cast<int16_t>(tipY), 2, colour);
}

void stopSquare(Display& d, int16_t cx, int16_t cy, int16_t half, Colour colour) {
    d.fillRect(cx - half, cy - half, half * 2, half * 2, colour);
}

void cross(Display& d, int16_t cx, int16_t cy, int16_t half, Colour colour) {
    thickLine(d, cx - half, cy - half, cx + half, cy + half, half / 2.5f, colour);
    thickLine(d, cx - half, cy + half, cx + half, cy - half, half / 2.5f, colour);
}

void tickMark(Display& d, int16_t cx, int16_t cy, int16_t half, Colour colour) {
    thickLine(d, cx - half, cy, cx - half / 3, cy + half * 2 / 3, half / 2.5f, colour);
    thickLine(d, cx - half / 3, cy + half * 2 / 3, cx + half, cy - half * 2 / 3, half / 2.5f, colour);
}

void binIcon(Display& d, int16_t cx, int16_t cy, int16_t radius) {
    // A bin, white on red: a lid with a handle, and a body that narrows at the bottom.
    d.fillCircle(cx, cy, radius, kRed);
    const float u = radius / 26.0f;  // drawn at 26 and scaled
    auto px = [&](float v) { return static_cast<int16_t>(std::lround(v * u)); };
    d.fillRect(cx - px(4), cy - px(14), px(8), px(3), kWhite);    // handle
    d.fillRect(cx - px(12), cy - px(11), px(24), px(4), kWhite);  // lid
    d.fillTriangle(cx - px(10), cy - px(5), cx + px(10), cy - px(5), cx + px(8), cy + px(13), kWhite);
    d.fillTriangle(cx - px(10), cy - px(5), cx + px(8), cy + px(13), cx - px(8), cy + px(13), kWhite);
}

// Send: a paper aeroplane flying up and to the right. Two wings meeting at the
// nose, the lower one a shade darker so the fold shows.
void paperPlane(Display& d, int16_t cx, int16_t cy, Colour colour) {
    const Colour fold{static_cast<uint8_t>(colour.r * 4 / 5), static_cast<uint8_t>(colour.g * 4 / 5),
                      static_cast<uint8_t>(colour.b * 4 / 5)};
    const int16_t noseX = cx + 17, noseY = cy - 15;
    const int16_t foldX = cx - 2, foldY = cy + 4;
    d.fillTriangle(noseX, noseY, cx - 19, cy - 1, foldX, foldY, colour);   // upper wing
    d.fillTriangle(noseX, noseY, foldX, foldY, cx + 2, cy + 19, fold);     // lower wing
    d.fillTriangle(foldX, foldY, cx + 2, cy + 19, cx - 6, cy + 10, fold);  // the tail tuck
}

// A speaker with sound coming out: a box, a cone, and two curved waves.
// `size` is about half its width.
void speakerIcon(Display& d, int16_t cx, int16_t cy, int16_t size, Colour colour) {
    const float u = size / 10.0f;
    auto px = [&](float v) { return static_cast<int16_t>(std::lround(v)); };
    const float left = cx - 9 * u;
    d.fillRect(px(left), px(cy - 3 * u), px(4 * u), px(6 * u), colour);                       // box
    d.fillTriangle(px(left + 2 * u), px(cy - 3 * u), px(left + 8 * u), px(cy - 8 * u),       // cone
                   px(left + 8 * u), px(cy + 8 * u), colour);
    d.fillTriangle(px(left + 2 * u), px(cy - 3 * u), px(left + 8 * u), px(cy + 8 * u), px(left + 2 * u),
                   px(cy + 3 * u), colour);
    // Waves: arcs made of short lines.
    for (int wave = 0; wave < 2; ++wave) {
        const float r = (5 + wave * 4) * u;
        const float ax = left + 8 * u;
        float lastX = 0, lastY = 0;
        for (int i = 0; i <= 6; ++i) {
            const float angle = -0.9f + 1.8f * i / 6;
            const float x = ax + r * std::cos(angle);
            const float y = cy + r * std::sin(angle);
            if (i > 0) thickLine(d, lastX, lastY, x, y, 2.2f * u, colour);
            lastX = x;
            lastY = y;
        }
    }
}

// A round button above one of the three buttons under the screen.
void control(Display& d, int index, int16_t radius, Colour fill) {
    d.fillCircle(kButtonX[index], kButtonHintY, radius, fill);
}

// The record button, and the stop button in the same place while recording:
// a white ring round red.
void recordControl(Display& d, bool stop) {
    d.fillCircle(kButtonX[1], kButtonHintY, kMainControlRadius, kWhite);
    d.fillCircle(kButtonX[1], kButtonHintY, kMainControlRadius - 5, kRed);
    if (stop) stopSquare(d, kButtonX[1], kButtonHintY, 9, kWhite);
}
std::string minutesSeconds(uint32_t ms) {
    const uint32_t seconds = (ms + 500) / 1000;
    char text[16];
    std::snprintf(text, sizeof(text), "%u:%02u", static_cast<unsigned>(seconds / 60), static_cast<unsigned>(seconds % 60));
    return text;
}

std::string firstLetter(const std::string& name) {
    if (name.empty()) return "?";
    const unsigned char c = static_cast<unsigned char>(name[0]);
    if (c >= 'a' && c <= 'z') return std::string(1, static_cast<char>(c - 'a' + 'A'));
    if (c < 0x80) return std::string(1, static_cast<char>(c));
    // A letter outside plain ASCII: keep the whole UTF-8 character together.
    size_t length = 1;
    while (length < name.size() && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80) ++length;
    return name.substr(0, length);
}

}  // namespace

std::string Screens::messageTimeText(int64_t time) const {
    if (time < Bin::kEarliestRealTime) return "--";  // stored before the clock was set
    LocalTime local;
    if (!timezones::toLocal(storage_.settings.timezone(), time, local)) {
        local = civil::split(time);  // timezone not confirmed yet: show UTC
    }
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                   "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char text[24];
    std::snprintf(text, sizeof(text), "%d %s %02d:%02d", local.day, months[(local.month + 11) % 12], local.hour,
                  local.minute);
    return text;
}

void Screens::draw() {
    // Quiet hours: dark, apart from the quiet hours screen after a tap.
    if (quiet_) {
        if (quietShownUntil_ == 0) return;
        drawQuiet();
        hw_.display.present();
        return;
    }
    // Dimmed: the holding screen, whatever is underneath it.
    if (dimmed_) {
        drawHolding();
        hw_.display.present();
        return;
    }
    switch (screen_) {
        case Screen::Starting: drawStarting(); break;
        case Screen::NoContacts: drawNoContacts(); break;
        case Screen::Home: drawHome(); break;
        case Screen::Contact: drawContact(); break;
        case Screen::Volume: drawVolume(); break;
        case Screen::Recording: drawRecording(); break;
        case Screen::Review: drawReview(); break;
        case Screen::ConfirmDelete: drawConfirm(); break;
    }
    hw_.display.present();
}

void Screens::drawStarting() {
    Display& d = hw_.display;
    d.clear();
    const std::string version = "version " + firmwareVersion();
    const std::string name = storage_.settings.childName();
    if (name.empty()) {
        // Not set up yet.
        centredText(d, kWidth / 2, 90, "Family Voice Box", kWhite, 2);
        centredText(d, kWidth / 2, 130, version, kGrey, 2);
        return;
    }
    const int16_t maxWidth = kWidth - 20;
    const std::string title = possessive(name) + " voice box";
    if (d.textWidth(title, 2) <= maxWidth) {
        centredText(d, kWidth / 2, 90, title, kWhite, 2);
        centredText(d, kWidth / 2, 130, version, kGrey, 2);
        return;
    }
    // A long name: "<name>'s" on one line and "voice box" under it.
    uint8_t size = 2;
    const std::string line = fitted(d, possessive(name), maxWidth, size);
    centredText(d, kWidth / 2, 70, line, kWhite, size);
    centredText(d, kWidth / 2, 105, "voice box", kWhite, 2);
    centredText(d, kWidth / 2, 145, version, kGrey, 2);
}

// The quiet hours screen, shown for a few seconds after a tap or press during
// quiet hours, dimmed: a big Zzz, the time the box works again, and in the
// last part of quiet hours a row of dots that go out one by one.
void Screens::drawQuiet() {
    Display& d = hw_.display;
    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, Colour{0, 0, 0});
    zzz(d, kWidth / 2, 66, 130);
    QuietHoursInfo info;
    if (!quietHoursInfo(storage_.settings, hw_.clock, info)) return;
    centredText(d, kWidth / 2, 118, formatHourMinute(info.endMinute), kWhite, 5);
    const int lit = quietCountdownDots(info);
    if (lit == 0) return;
    const int16_t gap = 26, radius = 7;
    const int16_t left = static_cast<int16_t>(kWidth / 2 - gap * (kQuietCountdownDots - 1) / 2);
    for (int i = 0; i < kQuietCountdownDots; ++i) {
        // Lit from the left; the rightmost goes out first.
        const int16_t x = static_cast<int16_t>(left + gap * i);
        d.fillCircle(x, 202, radius, i < lit ? kWhite : kDimGrey);
    }
}

// The holding screen while dimmed: "<name>'s voice box", white on black,
// nothing else. (No version, unlike the starting screen.)
void Screens::drawHolding() {
    Display& d = hw_.display;
    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, Colour{0, 0, 0});
    const std::string name = storage_.settings.childName();
    if (name.empty()) {
        centredText(d, kWidth / 2, 110, "Family Voice Box", kWhite, 2);
        return;
    }
    const int16_t maxWidth = kWidth - 20;
    const std::string title = possessive(name) + " voice box";
    if (d.textWidth(title, 2) <= maxWidth) {
        centredText(d, kWidth / 2, 110, title, kWhite, 2);
        return;
    }
    // A long name: "<name>'s" on one line and "voice box" under it.
    uint8_t size = 2;
    centredText(d, kWidth / 2, 90, fitted(d, possessive(name), maxWidth, size), kWhite, size);
    centredText(d, kWidth / 2, 125, "voice box", kWhite, 2);
}

void Screens::drawNoContacts() {
    Display& d = hw_.display;
    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kBackground);
    centredText(d, kWidth / 2, 80, "No contacts yet", kWhite, 2);
    centredText(d, kWidth / 2, 130, "Invite family through", kGrey, 1);
    centredText(d, kWidth / 2, 150, "the box's Telegram bot", kGrey, 1);
}

void Screens::drawPhoto(const Contact& contact, int16_t cx, int16_t cy, int16_t radius, bool dimmed) {
    Display& d = hw_.display;
    if (storage_.hasContactPhoto(contact.number) &&
        d.drawPhoto(paths::contactPhoto(contact.number), cx, cy, radius, dimmed)) {
        return;
    }
    const size_t colours = sizeof(kContactColours) / sizeof(kContactColours[0]);
    const Colour colour = kContactColours[(contact.number + colours - 1) % colours];
    d.fillCircle(cx, cy, radius, dimmed ? dim(colour) : colour);
    const uint8_t size = static_cast<uint8_t>(radius >= 50 ? 6 : radius >= 26 ? 3 : 2);
    const std::string letter = firstLetter(contact.name);
    if (d.drawInitial(letter, cx, cy, radius, dimmed ? kGrey : kWhite)) return;
    // No smooth font (the laptop build, or a letter the font doesn't have):
    // the pixel font. Its cell has a blank row under the letter, so centring
    // the cell leaves the letter half a dot high. Move it down.
    d.drawText(static_cast<int16_t>(cx - d.textWidth(letter, size) / 2),
               static_cast<int16_t>(cy - d.textHeight(size) / 2 + size / 2),
               letter, dimmed ? kGrey : kWhite, size);
}

// One item in the contacts list (a contact, or Volume), `slot` places from the
// current one (negative: earlier), drawn at `place`: 0 is the middle, 1 and -1
// the side positions, and anything in between while the list slides. With
// `decorations`, the badge, Zzz or red dot too.
void Screens::drawListItem(int slot, float place, bool decorations) {
    Display& d = hw_.display;
    const int count = static_cast<int>(contacts_.size()) + 1;  // + Volume, at the end
    int index = count - 1;
    for (int i = 0; i + 1 < count; ++i) {
        if (contacts_[i].contact.number == currentNumber_) index = i;
    }
    const int item = ((index + slot) % count + count) % count;

    const float away = std::fabs(place) < 1 ? std::fabs(place) : 1;
    const int16_t x = static_cast<int16_t>(std::lround(kPhotoX + kSideStep * place));
    const int16_t radius = static_cast<int16_t>(std::lround(kPhotoRadius - (kPhotoRadius - kSidePhotoRadius) * away));
    if (x + radius < 0 || x - radius > kWidth) return;  // off the screen

    if (item == count - 1) {
        drawVolumeItem(x, radius);
        return;
    }
    const ContactView& view = contacts_[item];
    if (decorations && slot == 0) {
        drawContactPhoto(view);  // the big one: glow, photo, Zzz and badge
        return;
    }
    // The glow moves with the photo while the list slides. Side contacts get no
    // badge or dot: the glow says there's something to hear.
    if (view.unread > 0) unreadGlow(d, x, kPhotoY, radius);
    drawPhoto(view.contact, x, kPhotoY, radius, view.asleep);
}

// The Volume item in the list: a speaker in a circle.
void Screens::drawVolumeItem(int16_t x, int16_t radius) {
    Display& d = hw_.display;
    d.fillCircle(x, kPhotoY, radius, kControl);
    speakerIcon(d, static_cast<int16_t>(x + radius / 8), kPhotoY, static_cast<int16_t>(radius * 6 / 10), kWhite);
}
// The middle contact's photo on the list: the red glow behind it if they have
// unread messages, "Zzz" on top if they're asleep, and the unread badge.
void Screens::drawContactPhoto(const ContactView& view) {
    Display& d = hw_.display;
    if (view.unread > 0) unreadGlow(d, kPhotoX, kPhotoY, kPhotoRadius);
    drawPhoto(view.contact, kPhotoX, kPhotoY, kPhotoRadius, view.asleep);

    // Asleep: the photo is darkened, with "Zzz" on top of it.
    if (view.asleep) sleepingLetters(d, kPhotoX, kPhotoY, kPhotoRadius);

    // Unread badge, top right of the photo.
    if (view.unread > 0) {
        const int16_t bx = kPhotoX + kPhotoRadius * 72 / 100;
        const int16_t by = kPhotoY - kPhotoRadius * 72 / 100;
        d.fillCircle(bx, by, 18, kRed);
        const std::string count = view.unread > 9 ? "9+" : std::to_string(view.unread);
        d.drawText(static_cast<int16_t>(bx - d.textWidth(count, 2) / 2), static_cast<int16_t>(by - d.textHeight(2) / 2),
                   count, kWhite, 2);
    }
}

// The contacts list: choosing who to talk to. Nothing plays or records here.
void Screens::drawHome() {
    Display& d = hw_.display;
    const ContactView* view = current();
    if (view == nullptr && !isVolumeSelected()) return;

    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kBackground);

    // Sliding: everything starts one place back the way it came from, and moves
    // to where it belongs. Eased, so it slows down as it arrives.
    float offset = 0;
    const bool slide = sliding();
    if (slide) {
        const float t = static_cast<float>(hw_.clock.millisSinceBoot() - slideStart_) / kSlideMs;
        const float eased = 1 - (1 - t) * (1 - t);
        offset = slideDirection_ * (1 - eased);
    }

    // Furthest first, so the middle one is drawn on top. With one contact,
    // the list is just them and Volume, so Volume shows on both sides.
    for (int slot : {-2, 2, -1, 1}) {
        drawListItem(slot, slot + offset, !slide);
    }
    drawListItem(0, offset, !slide);

    // The bottom row: move either way (‹ ›), with the name between them, over
    // the middle button that opens it.
    chevron(d, kButtonX[0], kButtonHintY, 12, false, kGrey);
    chevron(d, kButtonX[2], kButtonHintY, 12, true, kGrey);
    uint8_t size = 2;
    const std::string name = fitted(d, view != nullptr ? view->contact.name : "Volume", kListNameWidth, size);
    centredText(d, kWidth / 2, static_cast<int16_t>(kButtonHintY - d.textHeight(size) / 2), name, kWhite, size);
}

// The bar along the top of a contact's screens: their name and small photo on
// the right, so it's always clear who this is with. The back arrow only on
// their own screen.
void Screens::drawHeader(const ContactView& view, Colour band, bool backArrow) {
    Display& d = hw_.display;
    d.fillRect(0, 0, kWidth, kTopIconsBottom, band);
    if (backArrow) chevron(d, 20, kBarPhotoY, 10, false, kWhite);
    drawPhoto(view.contact, kBarPhotoX, kBarPhotoY, kBarPhotoRadius, view.asleep);
    // The name ends just left of the photo, and mustn't reach the back arrow
    // (or the zzZ, when there is one).
    const int16_t nameRight = static_cast<int16_t>(kBarPhotoX - kBarPhotoRadius - 10);
    const int16_t nameRoom = static_cast<int16_t>(nameRight - (backArrow ? 44 : 12) - (view.asleep ? 48 : 0));
    uint8_t size = 2;
    const std::string name = fitted(d, view.contact.name, nameRoom, size);
    const int16_t nameX = static_cast<int16_t>(nameRight - d.textWidth(name, size));
    d.drawText(nameX, static_cast<int16_t>(kBarPhotoY - d.textHeight(size) / 2), name, kWhite, size);
    if (view.asleep) {  // zzZ just before the name
        const int16_t zx = static_cast<int16_t>(nameX - 44);
        d.drawText(zx, static_cast<int16_t>(kBarPhotoY - 2), "z", kWhite, 1);
        d.drawText(static_cast<int16_t>(zx + 7), static_cast<int16_t>(kBarPhotoY - 10), "z", kWhite, 2);
        d.drawText(static_cast<int16_t>(zx + 19), static_cast<int16_t>(kBarPhotoY - 20), "Z", kWhite, 3);
    }
}

// The volume screen: a row of bars, quieter, done and louder.
void Screens::drawVolume() {
    Display& d = hw_.display;
    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kBackground);

    // The bar: back on the left, "Volume" and a small speaker on the right.
    d.fillRect(0, 0, kWidth, kTopIconsBottom, kPanel);
    chevron(d, 20, kBarPhotoY, 10, false, kWhite);
    d.fillCircle(kBarPhotoX, kBarPhotoY, kBarPhotoRadius, kControl);
    speakerIcon(d, static_cast<int16_t>(kBarPhotoX + 2), kBarPhotoY, 10, kWhite);
    const int16_t titleX = static_cast<int16_t>(kBarPhotoX - kBarPhotoRadius - 10 - d.textWidth("Volume", 2));
    d.drawText(titleX, static_cast<int16_t>(kBarPhotoY - d.textHeight(2) / 2), "Volume", kWhite, 2);

    // Ten bars, getting taller, lit up to the volume. Easy to read without words.
    const int level = (storage_.settings.voiceVolume() + kVolumeStep / 2) / kVolumeStep;  // 1 to 10
    const int16_t barW = 18, gap = 7, baseY = 158;
    const int16_t startX = static_cast<int16_t>((kWidth - (10 * barW + 9 * gap)) / 2);
    for (int i = 0; i < 10; ++i) {
        const int16_t h = static_cast<int16_t>(14 + i * 8);
        const int16_t x = static_cast<int16_t>(startX + i * (barW + gap));
        d.fillRoundRect(x, static_cast<int16_t>(baseY - h), barW, h, 4, i < level ? kGreen : kControlOff);
    }
    centredText(d, kWidth / 2, 166, std::to_string(level * kVolumeStep) + "%", kGrey, 1);

    // Quieter, done, louder.
    const bool canGoDown = level * kVolumeStep > kMinVolume;
    const bool canGoUp = level < 10;
    control(d, 0, kControlRadius, canGoDown ? kControl : kControlOff);
    thickLine(d, kButtonX[0] - 10, kButtonHintY, kButtonX[0] + 10, kButtonHintY, 5, canGoDown ? kWhite : kDimGrey);
    control(d, 1, kMainControlRadius, kGreen);
    tickMark(d, kButtonX[1], kButtonHintY, 13, kWhite);
    control(d, 2, kControlRadius, canGoUp ? kControl : kControlOff);
    thickLine(d, kButtonX[2] - 10, kButtonHintY, kButtonX[2] + 10, kButtonHintY, 5, canGoUp ? kWhite : kDimGrey);
    thickLine(d, kButtonX[2], kButtonHintY - 10, kButtonX[2], kButtonHintY + 10, 5, canGoUp ? kWhite : kDimGrey);
}

// One contact's own screen, laid out like a chat: the bar along the top, their
// voice notes as bubbles, and round buttons for older, record and newer.
void Screens::drawContact() {
    Display& d = hw_.display;
    const ContactView* view = current();
    if (view == nullptr) return;

    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kBackground);
    drawHeader(*view, kPanel, true);

    // A window of voice notes, oldest at the top, scrolled back scroll_ from the
    // newest. With fewer than fit, they sit at the bottom, by the record
    // button, like a chat.
    bubbles_.clear();
    const auto messages = storage_.messages.messages(view->contact.number);  // oldest first
    if (scroll_ > maxScroll()) scroll_ = maxScroll();  // messages were cleared out
    const size_t shown = messages.size() < kBubblesShown ? messages.size() : kBubblesShown;
    const size_t first = messages.size() - shown - scroll_;
    int16_t top = static_cast<int16_t>(kBubblesTop + (kBubblesShown - shown) * (kBubbleHeight + kBubbleGap));
    for (size_t i = first; i < first + shown; ++i) {
        drawBubble(messages[i], top);
        top = static_cast<int16_t>(top + kBubbleHeight + kBubbleGap);
    }

    // Older (up), record, newer (down). A round button is dark when there's
    // nothing more that way.
    const bool canGoOlder = scroll_ < maxScroll();
    const bool canGoNewer = scroll_ > 0;
    control(d, 0, kControlRadius, canGoOlder ? kControl : kControlOff);
    chevronUpDown(d, kButtonX[0], static_cast<int16_t>(kButtonHintY - 2), 10, true, canGoOlder ? kWhite : kDimGrey);
    recordControl(d, false);
    control(d, 2, kControlRadius, canGoNewer ? kControl : kControlOff);
    chevronUpDown(d, kButtonX[2], static_cast<int16_t>(kButtonHintY + 2), 10, false, canGoNewer ? kWhite : kDimGrey);

    // Newer unheard messages below the window: a red dot on the down button.
    bool unreadBelow = false;
    for (size_t i = first + shown; i < messages.size(); ++i) {
        unreadBelow = unreadBelow || messages[i].status == StoredMessage::Status::Unread;
    }
    if (unreadBelow) {
        d.fillCircle(static_cast<int16_t>(kButtonX[2] + 18), static_cast<int16_t>(kButtonHintY - 18), 7, kRed);
    }

    if (infoOpen_) drawContactInfo(*view);
}

// The details pop-up, for grown-ups: their time, asleep or awake, and the
// messages each way on this box.
void Screens::drawContactInfo(const ContactView& view) {
    Display& d = hw_.display;
    const int16_t left = 14, top = 16, w = kWidth - 28, h = kHeight - 32, r = 12;

    // A rounded panel with a light edge, over the conversation.
    d.fillRoundRect(left, top, w, h, r, kGrey);
    d.fillRoundRect(static_cast<int16_t>(left + 2), static_cast<int16_t>(top + 2), static_cast<int16_t>(w - 4),
                    static_cast<int16_t>(h - 4), static_cast<int16_t>(r - 2), kBackground);

    // Photo, name and where they are.
    drawPhoto(view.contact, 54, 56, 26, view.asleep);
    uint8_t nameSize = 2;
    const std::string name = fitted(d, view.contact.name, kWidth - 30 - 92, nameSize);
    d.drawText(92, static_cast<int16_t>(nameSize == 2 ? 38 : 44), name, kWhite, nameSize);
    const TimeZoneInfo* zone = timezones::find(view.contact.timezone);
    if (zone != nullptr) d.drawText(92, 62, zone->city, kGrey, 1);

    // The details, a label on the left and the answer on the right.
    const bool timeKnown = hw_.clock.isTimeSet();
    const int64_t now = timeKnown ? unixNow() : 0;
    LocalTime theirs;
    const bool theirTimeKnown = timeKnown && zone != nullptr && timezones::toLocal(view.contact.timezone, now, theirs);

    std::string timeThere = "--:--";
    if (theirTimeKnown) {
        timeThere = formatHourMinute(theirs);
        // A different day there from here: say which.
        LocalTime here;
        if (timezones::toLocal(storage_.settings.timezone(), now, here) && here.weekday != theirs.weekday) {
            timeThere += " " + weekdayName(theirs.weekday).substr(0, 3);
        }
    }
    // Asleep or awake in big print, and when that changes in small print after it.
    std::string sleep = "Not known";
    std::string sleepDetail;
    if (theirTimeKnown) {
        sleep = view.asleep ? "Asleep" : "Awake";
        sleepDetail = view.asleep ? "up at " + formatHourMinute(view.contact.sleepEnd)
                                  : "bedtime " + formatHourMinute(view.contact.sleepStart);
    }

    const auto messages = storage_.messages.messages(view.contact.number);
    size_t received = 0, sent = 0, waiting = 0;
    int64_t last = 0;
    for (const auto& m : messages) {
        if (m.direction == StoredMessage::Direction::Received) ++received;
        else ++sent;
        if (m.status == StoredMessage::Status::Waiting) ++waiting;
        if (m.time > last) last = m.time;
    }
    std::string sentText = std::to_string(sent);
    if (waiting > 0) sentText += ", " + std::to_string(waiting) + " waiting";

    const struct {
        const char* label;
        std::string value;
        std::string detail;  // small print after the value
        Colour colour;
    } rows[] = {
        {"Time there", timeThere, "", kWhite},
        {"Sleep", sleep, sleepDetail, view.asleep ? kGrey : kWhite},
        {"Received", std::to_string(received), "", kWhite},
        {"Sent", sentText, "", waiting > 0 ? kYellow : kWhite},
        {"Last", messages.empty() ? std::string("None yet") : messageTimeText(last), "", kWhite},
    };
    int16_t y = 94;
    for (const auto& row : rows) {
        d.drawText(30, static_cast<int16_t>(y + 4), row.label, kGrey, 1);
        d.drawText(104, y, row.value, row.colour, 2);
        if (!row.detail.empty()) {
            d.drawText(static_cast<int16_t>(104 + d.textWidth(row.value, 2) + 8), static_cast<int16_t>(y + 4), row.detail,
                       kGrey, 1);
        }
        y = static_cast<int16_t>(y + 24);
    }
}

// One voice note as a bubble: received ones on the left in grey, the child's on
// the right in blue. A play symbol, a waveform as long as the message, and the
// length in small print for grown-ups. Red dot: not heard yet. Yellow dot: not
// sent yet.
void Screens::drawBubble(const StoredMessage& m, int16_t top) {
    Display& d = hw_.display;
    const bool received = m.direction == StoredMessage::Direction::Received;
    const bool playingThis = playing_ == Playing::Message && playingMessage_ == m.id;

    const uint32_t ms = m.durationMs < kBubbleFullWidthMs ? m.durationMs : kBubbleFullWidthMs;
    const int16_t w = static_cast<int16_t>(kBubbleMinWidth + (kBubbleMaxWidth - kBubbleMinWidth) * ms / kBubbleFullWidthMs);
    const int16_t x = received ? kBubbleMargin : static_cast<int16_t>(kWidth - kBubbleMargin - w);
    const int16_t h = kBubbleHeight;
    const int16_t r = h / 2;
    const int16_t cy = static_cast<int16_t>(top + r);
    const Colour fill = received ? (playingThis ? Colour{105, 118, 160} : Colour{72, 82, 118})
                                 : (playingThis ? Colour{90, 160, 255} : kBlue);

    // A pill: one rounded rectangle, so the round ends are exactly as tall as the middle.
    d.fillRoundRect(x, top, w, h, r, fill);

    // Play (or stop) in a white circle at the start.
    const int16_t px = static_cast<int16_t>(x + r);
    d.fillCircle(px, cy, 14, kWhite);
    if (playingThis) {
        stopSquare(d, px, cy, 5, fill);
    } else {
        playTriangle(d, px, cy, 7, true, fill);
    }

    // The length, small, at the end.
    const std::string length = minutesSeconds(m.durationMs);
    const int16_t lengthX = static_cast<int16_t>(x + w - r - d.textWidth(length, 1) + 4);
    d.drawText(lengthX, static_cast<int16_t>(cy - d.textHeight(1) / 2), length, kWhite, 1);

    // A waveform between the two: bars of different heights, the same every
    // time for the same message.
    const Colour bars = received ? Colour{160, 170, 200} : Colour{190, 215, 255};
    uint32_t seed = m.id * 2654435761u + (received ? 7u : 13u);
    for (int16_t bx = static_cast<int16_t>(px + 22); bx + 3 < lengthX - 6; bx = static_cast<int16_t>(bx + 6)) {
        seed = seed * 1103515245u + 12345u;
        const int16_t bh = static_cast<int16_t>(4 + (seed >> 16) % 15);
        d.fillRect(bx, static_cast<int16_t>(cy - bh / 2), 3, bh, bars);
    }

    if (m.status == StoredMessage::Status::Unread) {
        d.fillCircle(static_cast<int16_t>(x + w - 6), static_cast<int16_t>(top + 5), 6, kRed);
    } else if (m.status == StoredMessage::Status::Waiting) {
        d.fillCircle(static_cast<int16_t>(x + 6), static_cast<int16_t>(top + 5), 6, kYellow);
    }

    bubbles_.push_back(BubbleArea{x, top, w, h, m.id});
}

void Screens::drawRecording() {
    Display& d = hw_.display;
    const uint64_t elapsed = hw_.clock.millisSinceBoot() - recordingStarted_;
    const uint64_t limit = static_cast<uint64_t>(storage_.settings.maxRecordingSeconds()) * 1000;

    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kDarkRed);

    // The same bar as the contact's screen, in dark red, with the time so far
    // on the left and the time left as a line along its bottom edge.
    if (const ContactView* view = current()) drawHeader(*view, kRecordingBand, false);
    d.drawText(14, static_cast<int16_t>(kBarPhotoY - d.textHeight(2) / 2), minutesSeconds(static_cast<uint32_t>(elapsed)),
               kWhite, 2);
    const int16_t left = limit > elapsed ? static_cast<int16_t>(kWidth * (limit - elapsed) / limit) : 0;
    d.fillRect(0, kTopIconsBottom - 4, left, 4, kWhite);

    // A circle that grows with the child's voice and gently breathes even when quiet.
    const float breathe = 4.0f * std::sin(static_cast<float>(elapsed) / 300.0f);
    const int16_t radius = static_cast<int16_t>(36 + hw_.audio.inputLevel() * 0.2f + breathe);
    d.fillCircle(kWidth / 2, 112, static_cast<int16_t>(radius + 8), kWhite);
    d.fillCircle(kWidth / 2, 112, radius, kRed);

    // Stop, where record was.
    recordControl(d, true);
}
void Screens::drawReview() {
    Display& d = hw_.display;
    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kBackground);

    if (const ContactView* view = current()) drawHeader(*view, kPanel, false);

    // The recording, drawn as bars with its length under them. Not a real
    // waveform: just something to look at. They move while it plays back.
    const uint64_t now = hw_.clock.millisSinceBoot();
    for (int i = 0; i < 24; ++i) {
        int height = 10 + static_cast<int>((i * 37 + recordedMs_ / 97) % 40);
        if (playing_ == Playing::Recording) height = 10 + static_cast<int>((i * 37 + now / 80) % 40);
        d.fillRect(static_cast<int16_t>(40 + i * 10), static_cast<int16_t>(104 - height / 2), 6,
                   static_cast<int16_t>(height), kGrey);
    }
    centredText(d, kWidth / 2, 140, minutesSeconds(recordedMs_), kWhite, 2);

    // Listen, send, delete: one above each button.
    control(d, 0, kControlRadius, playing_ == Playing::Recording ? kBlue : kControl);
    if (playing_ == Playing::Recording) {
        stopSquare(d, kButtonX[0], kButtonHintY, 8, kWhite);
    } else {
        playTriangle(d, kButtonX[0], kButtonHintY, 11, true, kWhite);
    }
    const int16_t y = kButtonHintY;
    control(d, 1, kMainControlRadius, kGreen);
    paperPlane(d, kButtonX[1], y, kWhite);
    binIcon(d, kButtonX[2], kButtonHintY, kControlRadius);
}
void Screens::drawConfirm() {
    Display& d = hw_.display;
    d.clear();
    d.fillRect(0, 0, kWidth, kHeight, kBackground);
    if (const ContactView* view = current()) drawHeader(*view, kPanel, false);

    // What's being asked about: delete, with a question mark.
    binIcon(d, kWidth / 2 - 24, 112, 40);
    d.drawText(kWidth / 2 + 32, 90, "?", kWhite, 4);

    // No on the left (grey, so it doesn't look like delete), yes on the right.
    control(d, 0, kMainControlRadius, kNoButton);
    cross(d, kButtonX[0], kButtonHintY, 12, kWhite);
    control(d, 2, kMainControlRadius, kGreen);
    tickMark(d, kButtonX[2], kButtonHintY, 14, kWhite);
}

}  // namespace fvb
