// Draws the box's screens to pictures, without the device, to check layouts.
// Uses the laptop build's in-memory screen (PixelCanvas), so text is the pixel
// font, not the Core2's smooth font, and photos show as initials. Layout,
// colours and shapes are the same as on the box.
//
//   scripts/render-screens.sh            pictures in render-out/, and a contact sheet
#include <cstdio>
#include <string>
#include "app/screens/Screens.h"
#include "app/storage/Paths.h"
#include "app/storage/Storage.h"
#include "fakes/Fakes.h"
#include "platform/desktop/PixelCanvas.h"
using namespace fvb;
constexpr int64_t kNow = 1795946400;  // 2026-11-29 10:00 UTC
std::string outFolder = ".";

void save(const PixelCanvas& c, const std::string& name) {
    FILE* f = std::fopen((outFolder + "/" + name + ".ppm").c_str(), "wb");
    std::fprintf(f, "P6 320 240 255\n");
    for (int y = 0; y < 240; ++y) for (int x = 0; x < 320; ++x) {
        uint32_t p = c.shownPixel(x, y);
        unsigned char rgb[3] = {(unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc > 1) outFolder = argv[1];
    fakes::FakeHardware fh;
    PixelCanvas canvas;
    Hardware hw{fh.audio, canvas, fh.files, fh.settings, fh.network, fh.clock, fh.leds, fh.power, fh.input, fh.log};
    Storage storage(fh.files, fh.settings);
    fh.clock.timeSet = true;
    fh.clock.unixSeconds = kNow;
    storage.settings.setTimezone("Asia/Bangkok");
    storage.settings.setChildName("Child");
    auto add = [&](const char* name, const char* tz) {
        Contact c; static int64_t id = 1000; c.telegramId = ++id; c.name = name; c.timezone = tz;
        return storage.people.addContact(c);
    };
    auto msg = [&](uint32_t contact, bool received, StoredMessage::Status st, uint32_t ms, int64_t t) {
        fh.files.writeFile(paths::kDownload, "a");
        StoredMessage m; m.direction = received ? StoredMessage::Direction::Received : StoredMessage::Direction::Sent;
        m.status = st; m.time = t; m.durationMs = ms;
        return storage.messages.add(contact, m, paths::kDownload);
    };
    const uint32_t g = add("Cousin Isabella-Rose", "Europe/London");
    add("Godmother Alexandra Fitzgerald", "Europe/London");
    const uint32_t u = add("Uncle Christopher", "America/New_York");
    msg(g, true, StoredMessage::Status::Heard, 12000, kNow - 9000);
    msg(g, false, StoredMessage::Status::Delivered, 45000, kNow - 7000);
    msg(g, true, StoredMessage::Status::Unread, 8000, kNow - 3000);
    msg(g, false, StoredMessage::Status::Waiting, 90000, kNow - 100);
    msg(u, true, StoredMessage::Status::Heard, 5000, kNow - 3000);
    msg(u, true, StoredMessage::Status::Unread, 4000, kNow - 1000);  // asleep with a badge: Zzz and badge together
    for (int i = 0; i < 4; ++i) msg(g, i % 2 == 0, StoredMessage::Status::Heard, 6000 + 9000 * i, kNow - 20000 + i * 100);

    Screens screens(hw, storage);
    auto deliver = [&] { InputEvent e; while (fh.input.pollEvent(e)) screens.handle(e); screens.tick(); };
    screens.begin();
    fh.clock.bootMs += Screens::kStartingScreenMs; screens.tick();
    save(canvas, "01-list");
    fh.input.press(Button::Middle); deliver();
    save(canvas, "02-contact");
    fh.input.tap(250, 24); deliver();
    save(canvas, "03-details");
    fh.input.tap(10, 100); deliver();
    fh.input.press(Button::Middle); deliver();  // record
    fh.audio.level = 60;
    fh.clock.bootMs += 12400; screens.tick();
    save(canvas, "04-recording");
    fh.audio.nextRecordingMs = 12400;
    fh.input.press(Button::Middle); deliver();  // stop
    save(canvas, "05-review");
    fh.input.press(Button::Right); deliver();  // delete?
    save(canvas, "06-confirm-delete");
    fh.input.press(Button::Left); deliver();   // no
    fh.input.press(Button::Right); deliver();  // delete?
    fh.input.press(Button::Right); deliver();  // yes, back to the contact
    fh.input.tap(20, 20); deliver();           // back to the list
    fh.input.press(Button::Left); deliver();   // Volume
    fh.clock.bootMs += 1000; screens.tick();
    save(canvas, "07-list-volume");
    fh.input.press(Button::Middle); deliver();
    save(canvas, "08-volume");
    fh.input.press(Button::Middle); deliver();
    fh.input.press(Button::Left); deliver();   // the asleep contact, mid-slide
    fh.clock.bootMs += 90; screens.tick();
    save(canvas, "09-list-sliding");
    fh.clock.bootMs += 1000; screens.tick();
    save(canvas, "10-list-asleep");
    fh.input.press(Button::Left); deliver();   // Cousin, with an unread message, now on the side
    fh.clock.bootMs += 1000; screens.tick();
    save(canvas, "11-list-unread-side");
    fh.clock.bootMs += storage.settings.idleDimSeconds() * 1000; screens.tick();
    save(canvas, "12-holding");
    fh.input.press(Button::Left); deliver();   // wake
    // Quiet hours, pretending (as /quiettest does): 100 minutes left of a
    // 12-hour night, so 6 of the 10 dots are lit; then 5 hours left, no dots.
    storage.settings.pretendQuietHours(kNow + 100 * 60, 12 * 60);
    fh.clock.bootMs += Screens::kQuietCheckMs; screens.tick();
    fh.input.press(Button::Left); deliver();
    save(canvas, "13-quiet-countdown");
    storage.settings.pretendQuietHours(kNow + 300 * 60, 12 * 60);
    fh.input.press(Button::Left); deliver();
    fh.clock.bootMs += Screens::kRefreshMs; screens.tick();
    save(canvas, "14-quiet");
    return 0;
}
