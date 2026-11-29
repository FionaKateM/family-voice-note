// The rough child screens (ticket 1.11): moving between contacts, recording,
// review, history and playing. Checks the rules, not the look.

#include <unity.h>

#include <algorithm>
#include <string>

#include "app/Version.h"
#include "app/screens/ScreenLayout.h"
#include "app/screens/Screens.h"
#include "app/storage/Paths.h"
#include "app/storage/Storage.h"
#include "fakes/Fakes.h"

using namespace fvb;
using namespace fvb::fakes;
using Screen = Screens::Screen;

void setUp() {}
void tearDown() {}

namespace {

constexpr int64_t kNow = 1793543525;  // 2026-11-01 14:32:05 UTC

struct Box {
    FakeHardware hw;
    Storage storage{hw.files, hw.settings};
    Screens screens{hw.hardware, storage};

    Box() {
        hw.clock.timeSet = true;
        hw.clock.unixSeconds = kNow;
    }

    uint32_t addContact(const std::string& name) {
        Contact c;
        c.telegramId = 1000 + static_cast<int64_t>(storage.people.contacts().size());
        c.name = name;
        return storage.people.addContact(c);
    }

    uint32_t addMessage(uint32_t contact, StoredMessage::Direction direction, StoredMessage::Status status,
                        int64_t time = kNow) {
        hw.files.writeFile(paths::kDownload, "audio");
        StoredMessage m;
        m.direction = direction;
        m.status = status;
        m.time = time;
        m.durationMs = 5000;
        m.telegramMessageId = 600 + static_cast<int64_t>(storage.messages.messages(contact).size());
        return storage.messages.add(contact, m, paths::kDownload);
    }

    uint32_t addUnread(uint32_t contact, int64_t time = kNow) {
        return addMessage(contact, StoredMessage::Direction::Received, StoredMessage::Status::Unread, time);
    }

    // Starts up and waits for the home screen.
    void start() {
        screens.begin();
        wait(Screens::kStartingScreenMs);
    }

    void wait(uint32_t ms) {
        hw.clock.bootMs += ms;
        screens.tick();
    }

    void press(Button button) {
        hw.input.press(button);
        deliver();
    }
    void tap(int16_t x, int16_t y) {
        hw.input.tap(x, y);
        deliver();
    }
    void swipe(SwipeDirection direction) {
        hw.input.swipe(direction);
        deliver();
    }
    void deliver() {
        InputEvent e;
        while (hw.input.pollEvent(e)) screens.handle(e);
        screens.tick();
    }

    // Taps the nth bubble on a contact's screen, counting from the top.
    void tapBubble(size_t n) {
        int16_t x = 0, y = 0;
        TEST_ASSERT_TRUE_MESSAGE(screens.bubbleCentre(n, x, y), "no bubble there");
        tap(x, y);
    }

    // Opens the current contact's screen from the list.
    void open() {
        if (screens.screen() == Screens::Screen::Home) press(Button::Middle);
    }

    // Presses record, "says" something for `ms`, and presses stop.
    void record(uint32_t ms) {
        press(Button::Middle);
        hw.files.writeFile(paths::kRecording, "mp3");  // what the mic would have written
        hw.audio.nextRecordingMs = ms;
        wait(ms);
        press(Button::Middle);
    }

    // The playing message reaches its end.
    void finishPlaying() {
        hw.audio.playing.clear();
        screens.tick();
    }

    size_t unread(uint32_t contact) const { return storage.messages.unreadCount(contact); }
};

constexpr int16_t kPhotoX = 160;
constexpr int16_t kPhotoY = 92;

}  // namespace

// ---- Starting up and moving between contacts ----

void test_start_up_screen_uses_the_childs_name() {
    Box box;
    box.storage.settings.setChildName("Child");
    box.addContact("Granny");
    box.screens.begin();
    TEST_ASSERT_TRUE(box.hw.display.shows("Child's voice box"));
    TEST_ASSERT_TRUE(box.hw.display.shows("version " + firmwareVersion()));
    TEST_ASSERT_FALSE(box.hw.display.shows("Family Voice Box"));
}

void test_start_up_screen_splits_a_long_name() {
    Box box;
    box.storage.settings.setChildName("Childwithaverylongname");
    box.addContact("Granny");
    box.screens.begin();
    TEST_ASSERT_TRUE(box.hw.display.shows("Childwithaverylongname's"));
    TEST_ASSERT_TRUE(box.hw.display.shows("voice box"));
}

void test_starts_with_name_and_version_then_home() {
    Box box;
    box.addContact("Granny");
    box.screens.begin();
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Starting);
    TEST_ASSERT_TRUE(box.hw.display.shows("Child's voice box"));

    box.wait(Screens::kStartingScreenMs - 1);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Starting);
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_TRUE(box.hw.display.shows("Granny"));
}

void test_no_contacts_screen_until_one_is_added() {
    Box box;
    box.start();
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::NoContacts);
    TEST_ASSERT_TRUE(box.hw.display.shows("No contacts yet"));

    // The bot adds a contact; the screen notices on its next look.
    const uint32_t granny = box.addContact("Granny");
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(granny, box.screens.currentContact());
}

void test_buttons_and_swipes_move_between_contacts_and_wrap_round() {
    Box box;
    const uint32_t a = box.addContact("Granny");
    const uint32_t b = box.addContact("Grandad");
    const uint32_t c = box.addContact("Auntie");
    box.start();
    TEST_ASSERT_EQUAL(a, box.screens.currentContact());

    box.press(Button::Right);
    TEST_ASSERT_EQUAL(b, box.screens.currentContact());
    TEST_ASSERT_TRUE(box.hw.display.shows("Grandad"));
    box.swipe(SwipeDirection::Left);
    TEST_ASSERT_EQUAL(c, box.screens.currentContact());
    box.press(Button::Right);  // after the last contact: Volume
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());
    TEST_ASSERT_TRUE(box.hw.display.shows("Volume"));
    box.press(Button::Right);  // and round to the first
    TEST_ASSERT_EQUAL(a, box.screens.currentContact());
    box.press(Button::Left);
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());
    box.press(Button::Left);
    TEST_ASSERT_EQUAL(c, box.screens.currentContact());
    box.swipe(SwipeDirection::Right);
    TEST_ASSERT_EQUAL(b, box.screens.currentContact());
}

void test_tapping_the_side_contacts_moves_to_them() {
    Box box;
    const uint32_t a = box.addContact("Granny");
    const uint32_t b = box.addContact("Grandad");
    const uint32_t c = box.addContact("Auntie");
    box.start();
    TEST_ASSERT_TRUE(box.hw.display.shows("Granny"));
    box.tap(282, 92);  // the next one, on the right
    TEST_ASSERT_EQUAL(b, box.screens.currentContact());
    box.tap(38, 92);  // the previous one, on the left
    TEST_ASSERT_EQUAL(a, box.screens.currentContact());
    box.tap(38, 92);  // before the first: Volume
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());
    box.tap(38, 92);  // then the last contact
    TEST_ASSERT_EQUAL(c, box.screens.currentContact());
}

void test_asleep_contact_shows_zzz() {
    Box box;
    Contact c;
    c.telegramId = 2000;
    c.name = "Granny";
    c.timezone = "Europe/London";
    c.sleepStart = 14 * 60;  // it's 14:32 in London (UTC in November)
    c.sleepEnd = 15 * 60;
    box.storage.people.addContact(c);
    box.storage.settings.setTimezone("Europe/London");
    box.start();
    TEST_ASSERT_TRUE(box.hw.display.shows("Z"));

    // Awake once their sleep hours are over.
    Box awake;
    awake.addContact("Grandad");
    awake.storage.settings.setTimezone("Europe/London");
    awake.start();
    TEST_ASSERT_FALSE(awake.hw.display.shows("Z"));
}

void test_list_arrows_and_ring_can_be_tapped() {
    Box box;
    const uint32_t a = box.addContact("Granny");
    const uint32_t b = box.addContact("Grandad");
    box.addContact("Auntie");
    box.start();
    box.tap(267, 212);  // right arrow
    TEST_ASSERT_EQUAL(b, box.screens.currentContact());
    box.tap(53, 212);  // left arrow
    TEST_ASSERT_EQUAL(a, box.screens.currentContact());
    box.tap(160, 212);  // the ring opens
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
}

void test_with_one_contact_volume_is_either_side() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.tap(38, 92);  // left: Volume
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());
    box.tap(38, 92);  // left again: back round to Granny
    TEST_ASSERT_FALSE(box.screens.isVolumeSelected());
    box.tap(282, 92);  // right: Volume
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());
}

void test_swiping_up_on_the_list_does_nothing() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.swipe(SwipeDirection::Up);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    box.tap(20, 20);  // where the history icon was
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
}

void test_new_contact_does_not_move_the_child_along() {
    Box box;
    box.addContact("Granny");
    const uint32_t b = box.addContact("Grandad");
    box.start();
    box.press(Button::Right);

    box.addContact("Auntie");
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(b, box.screens.currentContact());
}

void test_removed_contact_falls_back_to_the_first() {
    Box box;
    const uint32_t a = box.addContact("Granny");
    const uint32_t b = box.addContact("Grandad");
    box.start();
    box.press(Button::Right);

    box.storage.removeContact(b);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(a, box.screens.currentContact());
}

void test_input_ignored_while_starting() {
    Box box;
    box.addContact("Granny");
    box.screens.begin();
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());
}

// ---- The contacts list and a contact's screen ----

void test_list_only_moves_and_opens() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    TEST_ASSERT_TRUE(box.hw.display.shows("1"));  // unread badge on the list
    box.tap(kPhotoX, kPhotoY);  // opens, doesn't play
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());
    box.tap(20, 20);  // back
    box.press(Button::Middle);  // opens, doesn't record
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());
}

void test_opening_shows_the_contact_on_screen() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    box.start();
    box.swipe(SwipeDirection::Left);
    box.open();
    TEST_ASSERT_EQUAL(grandad, box.screens.currentContact());
    TEST_ASSERT_TRUE(box.hw.display.shows("Grandad"));
}

void test_back_to_the_list_with_the_arrow_or_a_swipe_not_the_left_button() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.press(Button::Left);  // free for now
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    box.tap(20, 20);  // the back arrow
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    box.open();
    box.swipe(SwipeDirection::Right);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
}

void test_contact_screen_left_alone_goes_back_to_the_list() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.wait(Screens::kContactTimeoutMs - 1);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
}

void test_contact_screen_waits_while_playing() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);  // play
    box.wait(Screens::kContactTimeoutMs + 1000);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
}

void test_removed_contact_screen_goes_back_to_the_list() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addContact("Grandad");
    box.start();
    box.open();
    box.storage.removeContact(granny);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
}

// ---- The details pop-up ----

void test_tapping_the_name_or_photo_opens_details_and_anything_closes_them() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tap(250, 24);  // the name, in the bar
    TEST_ASSERT_TRUE(box.screens.isInfoOpen());
    box.press(Button::Middle);  // closes it, doesn't record
    TEST_ASSERT_FALSE(box.screens.isInfoOpen());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());

    box.tap(292, 24);  // the photo
    TEST_ASSERT_TRUE(box.screens.isInfoOpen());
    box.tapBubble(0);  // closes it, doesn't play
    TEST_ASSERT_FALSE(box.screens.isInfoOpen());
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());

    box.tap(250, 24);
    box.tap(20, 20);  // even the back arrow only closes it
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
}

void test_details_show_their_time_sleep_and_message_counts() {
    Box box;
    Contact c;
    c.telegramId = 2000;
    c.name = "Granny";
    c.timezone = "Europe/London";
    const uint32_t granny = box.storage.people.addContact(c);
    box.storage.settings.setTimezone("Asia/Tokyo");  // the box is 9 hours ahead
    box.storage.settings.setQuietHours(0, 0);        // 23:32 there: not quiet hours for this test
    box.addUnread(granny, kNow - 60);
    box.addUnread(granny, kNow - 30);
    box.addMessage(granny, StoredMessage::Direction::Sent, StoredMessage::Status::Waiting, kNow);
    box.start();
    box.open();
    box.tap(250, 24);
    TEST_ASSERT_TRUE(box.hw.display.shows("London"));
    TEST_ASSERT_TRUE(box.hw.display.shows("14:32"));      // their time (UTC in November)
    TEST_ASSERT_FALSE(box.hw.display.shows("14:32 "));    // same day as the box's? Tokyo is 23:32, same day
    TEST_ASSERT_TRUE(box.hw.display.shows("Awake"));
    TEST_ASSERT_TRUE(box.hw.display.shows("bedtime 21:00"));
    TEST_ASSERT_TRUE(box.hw.display.shows("Received"));
    TEST_ASSERT_TRUE(box.hw.display.shows("1, 1 waiting"));
}

void test_details_say_a_different_day_there() {
    Box box;
    Contact c;
    c.telegramId = 2000;
    c.name = "Uncle";
    c.timezone = "Pacific/Auckland";  // 13 hours ahead of London in November: 03:32 tomorrow
    box.storage.people.addContact(c);
    box.storage.settings.setTimezone("Europe/London");
    box.start();
    box.open();
    box.tap(250, 24);
    TEST_ASSERT_TRUE(box.hw.display.shows("03:32 "));  // with the day after it
}

void test_leaving_the_screen_closes_details() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.tap(250, 24);
    box.wait(Screens::kContactTimeoutMs);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    box.open();
    TEST_ASSERT_FALSE(box.screens.isInfoOpen());
}

// ---- Recording and review ----

void test_middle_button_starts_recording() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Recording);
    TEST_ASSERT_EQUAL_STRING(paths::kRecording, box.hw.audio.recording.c_str());
}

void test_recording_that_will_not_start_stays_on_the_contact() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.hw.audio.canRecord = false;
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_TRUE(box.hw.log.contains("Couldn't start recording"));
}

void test_short_recording_is_thrown_away() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(Screens::kShortestRecordingMs - 1);

    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_FALSE(box.hw.files.exists(paths::kRecording));
    TEST_ASSERT_TRUE(box.storage.bin.entries().empty());  // not worth binning
    TEST_ASSERT_TRUE(box.storage.outbox.empty());
}

void test_recording_long_enough_goes_to_review() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(Screens::kShortestRecordingMs);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_EQUAL(Screens::kShortestRecordingMs, box.screens.reviewDurationMs());
}

void test_tapping_anywhere_stops_recording() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.press(Button::Middle);
    box.hw.audio.nextRecordingMs = 3000;
    box.tap(10, 10);
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
}

void test_recording_stops_at_the_time_limit() {
    Box box;
    box.addContact("Granny");
    box.storage.settings.setMaxRecordingSeconds(10);
    box.start();
    box.open();
    box.press(Button::Middle);
    box.hw.audio.nextRecordingMs = 10000;

    box.wait(9900);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Recording);
    box.wait(100);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());
}

void test_send_puts_recording_in_outbox_and_history_then_back_to_the_contact() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.press(Button::Middle);  // send

    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_EQUAL(1, box.storage.outbox.size());
    const auto messages = box.storage.messages.messages(granny);
    TEST_ASSERT_EQUAL(1, messages.size());
    TEST_ASSERT_TRUE(messages[0].direction == StoredMessage::Direction::Sent);
    TEST_ASSERT_TRUE(messages[0].status == StoredMessage::Status::Waiting);
    TEST_ASSERT_EQUAL(4000, messages[0].durationMs);
    TEST_ASSERT_FALSE(box.hw.files.exists(paths::kRecording));
}

void test_send_goes_to_the_contact_on_screen() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    box.start();
    box.press(Button::Right);  // move along the list to Grandad
    box.open();
    box.record(4000);
    box.tap(160, 200);  // the send icon

    TEST_ASSERT_EQUAL(1, box.storage.outbox.size());
    TEST_ASSERT_EQUAL(grandad, box.storage.outbox.entries()[0].contact);
}

void test_send_failure_stays_on_review() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.hw.files.readOnly = true;
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.hw.log.contains("Couldn't save the recording"));
}

void test_listen_plays_the_recording_back() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.press(Button::Left);
    TEST_ASSERT_EQUAL_STRING(paths::kRecording, box.hw.audio.playing.c_str());
    TEST_ASSERT_TRUE(box.screens.isPlayingRecording());

    box.press(Button::Left);  // stop
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());

    box.press(Button::Left);
    box.finishPlaying();
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.storage.messages.messages(granny).empty());
}

void test_delete_asks_first_and_no_goes_back() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.press(Button::Right);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::ConfirmDelete);

    box.press(Button::Left);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.hw.files.exists(paths::kRecording));

    box.press(Button::Right);
    box.press(Button::Middle);  // middle is no as well
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
}

void test_delete_yes_moves_recording_to_bin() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.press(Button::Right);
    box.press(Button::Right);

    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_EQUAL(1, box.storage.bin.entries().size());
    TEST_ASSERT_FALSE(box.hw.files.exists(paths::kRecording));
    TEST_ASSERT_TRUE(box.storage.outbox.empty());
}

void test_confirm_by_tapping_tick_and_cross() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.tap(267, 200);  // delete icon
    box.tap(50, 190);   // cross
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    box.tap(267, 200);
    box.tap(270, 190);  // tick
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_EQUAL(1, box.storage.bin.entries().size());
}

void test_review_waits_until_sent_or_deleted() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    // Left alone for half an hour: still waiting, nothing binned or sent. The
    // screen dims, and a tap only brightens it, staying on review.
    box.wait(30 * 60 * 1000);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
    TEST_ASSERT_EQUAL(0, box.storage.bin.entries().size());
    TEST_ASSERT_TRUE(box.storage.outbox.empty());
    TEST_ASSERT_TRUE(box.hw.files.exists(paths::kRecording));
    box.press(Button::Middle);  // wakes only: doesn't send
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.storage.outbox.empty());
    box.press(Button::Middle);  // now it sends
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_FALSE(box.storage.outbox.empty());
}

void test_delete_question_waits_too_and_wakes_on_it() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    box.press(Button::Right);  // delete?
    box.wait(30 * 60 * 1000);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::ConfirmDelete);
    box.press(Button::Right);  // wakes only: doesn't delete
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::ConfirmDelete);
    TEST_ASSERT_EQUAL(0, box.storage.bin.entries().size());
}

// ---- Playing on a contact's screen ----

void test_tapping_a_bubble_plays_it_and_marks_it_heard_at_the_end() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    const uint32_t first = box.addUnread(granny, kNow - 60);
    box.addUnread(granny, kNow);
    box.start();
    TEST_ASSERT_TRUE(box.hw.display.shows("2"));  // unread badge, on the list
    box.open();

    box.tapBubble(0);  // play
    TEST_ASSERT_EQUAL(first, box.screens.playingMessage());
    TEST_ASSERT_EQUAL(2, box.unread(granny));  // not heard until the end

    box.finishPlaying();
    TEST_ASSERT_EQUAL(0, box.screens.playingMessage());
    TEST_ASSERT_EQUAL(1, box.unread(granny));
    StoredMessage m;
    box.storage.messages.find(granny, first, m);
    TEST_ASSERT_TRUE(m.status == StoredMessage::Status::Heard);

    // And the 👀 is queued for Telegram, on that message.
    const auto jobs = box.storage.jobs.jobs();
    TEST_ASSERT_EQUAL(1, jobs.size());
    TEST_ASSERT_TRUE(jobs[0].kind == Job::Kind::Reaction);
    TEST_ASSERT_EQUAL(m.telegramMessageId, jobs[0].telegramMessageId);
    TEST_ASSERT_EQUAL(granny, jobs[0].contact);
}

void test_stopping_early_does_not_mark_heard() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);  // play
    box.tapBubble(0);  // stop
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());
    box.screens.tick();
    TEST_ASSERT_EQUAL(1, box.unread(granny));
    TEST_ASSERT_TRUE(box.storage.jobs.empty());  // no 👀
}

void test_going_back_to_the_list_stops_playing_without_marking_heard() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addContact("Grandad");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);  // play
    TEST_ASSERT_FALSE(box.hw.audio.playing.empty());
    box.tap(20, 20);  // back
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());
    TEST_ASSERT_EQUAL(1, box.unread(granny));
}

void test_tapping_the_newest_bubble_plays_it() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addMessage(granny, StoredMessage::Direction::Received, StoredMessage::Status::Heard, kNow - 60);
    const uint32_t newest = box.addMessage(granny, StoredMessage::Direction::Sent, StoredMessage::Status::Delivered);
    box.start();
    box.open();
    box.tapBubble(1);  // the newest, at the bottom
    TEST_ASSERT_EQUAL(newest, box.screens.playingMessage());

    box.finishPlaying();  // a sent message stays as it was
    StoredMessage m;
    box.storage.messages.find(granny, newest, m);
    TEST_ASSERT_TRUE(m.status == StoredMessage::Status::Delivered);
}

void test_message_that_will_not_play_is_left_unread() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.hw.audio.canPlay = false;
    box.tapBubble(0);  // play
    TEST_ASSERT_EQUAL(0, box.screens.playingMessage());
    box.screens.tick();
    TEST_ASSERT_EQUAL(1, box.unread(granny));
    TEST_ASSERT_TRUE(box.hw.log.contains("Couldn't play"));
}

void test_recording_stops_playback_first() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);  // play
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Recording);
    TEST_ASSERT_EQUAL(1, box.unread(granny));
}

void test_contact_screen_shows_the_last_three_messages_as_bubbles() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    for (int i = 0; i < 5; ++i) box.addUnread(granny, kNow - 3600 * (5 - i));
    box.start();
    box.open();
    // Three bubbles, each with its length.
    size_t lengths = 0;
    for (const auto& text : box.hw.display.shown) lengths += text == "0:05" ? 1 : 0;
    TEST_ASSERT_EQUAL(3, lengths);
}

void test_tapping_a_bubble_plays_that_message_and_tapping_again_stops_it() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny, kNow - 60);
    const uint32_t sent = box.addMessage(granny, StoredMessage::Direction::Sent, StoredMessage::Status::Delivered, kNow);
    box.start();
    box.open();
    // Two messages sit at the bottom: theirs above (left), the child's below (right).
    // Bubble rows start at 56 and are 46 apart, so with three shown the last
    // two are at 102 and 148.
    box.tap(300, 148 + 19);  // the child's own message, on the right
    TEST_ASSERT_EQUAL(sent, box.screens.playingMessage());
    box.tap(300, 148 + 19);  // again: stop
    TEST_ASSERT_EQUAL(0, box.screens.playingMessage());
    box.tap(20, 102 + 19);  // theirs, on the left
    TEST_ASSERT_NOT_EQUAL(0, box.screens.playingMessage());
    TEST_ASSERT_NOT_EQUAL(sent, box.screens.playingMessage());
}

void test_tapping_between_bubbles_does_nothing() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tap(160, 70);  // empty space above the one bubble
    TEST_ASSERT_TRUE(box.hw.audio.playing.empty());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
}

// ---- Scrolling the conversation ----

void test_buttons_scroll_older_and_newer_and_stop_at_the_ends() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    for (int i = 0; i < 6; ++i) {
        box.addMessage(granny, StoredMessage::Direction::Received, StoredMessage::Status::Heard, kNow - 600 * (6 - i));
    }
    box.start();
    box.open();
    TEST_ASSERT_EQUAL(0, box.screens.conversationScroll());  // the newest
    box.press(Button::Right);  // newer: already there
    TEST_ASSERT_EQUAL(0, box.screens.conversationScroll());
    for (int i = 0; i < 5; ++i) box.press(Button::Left);  // older, past the oldest
    TEST_ASSERT_EQUAL(3, box.screens.conversationScroll());  // 6 messages, 3 on screen
    box.press(Button::Right);
    TEST_ASSERT_EQUAL(2, box.screens.conversationScroll());
}

void test_arrows_can_be_tapped_and_swipes_scroll_too() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    for (int i = 0; i < 6; ++i) {
        box.addMessage(granny, StoredMessage::Direction::Received, StoredMessage::Status::Heard, kNow - 600 * (6 - i));
    }
    box.start();
    box.open();
    box.tap(53, 212);  // up arrow: older
    TEST_ASSERT_EQUAL(1, box.screens.conversationScroll());
    box.swipe(SwipeDirection::Down);  // pull down: older
    TEST_ASSERT_EQUAL(2, box.screens.conversationScroll());
    box.swipe(SwipeDirection::Up);  // newer
    TEST_ASSERT_EQUAL(1, box.screens.conversationScroll());
    box.tap(267, 212);  // down arrow: newer
    TEST_ASSERT_EQUAL(0, box.screens.conversationScroll());
}

void test_tapping_the_record_hint_records() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.tap(160, 212);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Recording);
}

void test_opens_at_the_oldest_unheard_message() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addMessage(granny, StoredMessage::Direction::Received, StoredMessage::Status::Heard, kNow - 7000);
    const uint32_t oldestUnheard = box.addUnread(granny, kNow - 6000);
    for (int i = 0; i < 5; ++i) box.addUnread(granny, kNow - 1000 * (5 - i));
    box.start();
    box.open();
    // 7 messages; the oldest unheard is the second oldest. Scrolled back 3,
    // the screen shows messages 2 to 4 of 7, with it at the top.
    TEST_ASSERT_EQUAL(3, box.screens.conversationScroll());
    box.tapBubble(0);
    TEST_ASSERT_EQUAL(oldestUnheard, box.screens.playingMessage());
}

void test_after_sending_the_newest_messages_show() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    for (int i = 0; i < 6; ++i) {
        box.addMessage(granny, StoredMessage::Direction::Received, StoredMessage::Status::Heard, kNow - 600 * (6 - i));
    }
    box.start();
    box.open();
    box.press(Button::Left);
    box.press(Button::Left);
    box.record(4000);
    box.press(Button::Middle);  // send
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
    TEST_ASSERT_EQUAL(0, box.screens.conversationScroll());
}

// ---- Volume ----

void test_volume_opens_from_the_list_and_changes_in_steps_with_a_beep() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.press(Button::Left);    // Volume
    box.press(Button::Middle);  // open
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Volume);
    TEST_ASSERT_EQUAL(70, box.storage.settings.voiceVolume());

    box.press(Button::Right);  // louder
    TEST_ASSERT_EQUAL(80, box.storage.settings.voiceVolume());
    TEST_ASSERT_EQUAL(80, box.hw.audio.volume);
    TEST_ASSERT_EQUAL(1, box.hw.audio.beepCount);
    box.tap(53, 206);  // the minus
    box.tap(53, 206);
    TEST_ASSERT_EQUAL(60, box.storage.settings.voiceVolume());
    TEST_ASSERT_EQUAL(3, box.hw.audio.beepCount);
    TEST_ASSERT_TRUE(box.hw.display.shows("60%"));
}

void test_volume_on_the_box_never_changes_the_alert_volume() {
    Box box;
    box.addContact("Granny");
    box.storage.settings.setAlertVolume(40);  // an admin's choice
    box.start();
    box.press(Button::Left);
    box.press(Button::Middle);
    for (int i = 0; i < 12; ++i) box.press(Button::Right);
    for (int i = 0; i < 12; ++i) box.press(Button::Left);
    TEST_ASSERT_EQUAL(10, box.storage.settings.voiceVolume());
    TEST_ASSERT_EQUAL(40, box.storage.settings.alertVolume());  // untouched
}

void test_volume_stops_at_10_and_100() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.press(Button::Left);
    box.press(Button::Middle);
    for (int i = 0; i < 12; ++i) box.press(Button::Left);
    TEST_ASSERT_EQUAL(10, box.storage.settings.voiceVolume());
    for (int i = 0; i < 12; ++i) box.press(Button::Right);
    TEST_ASSERT_EQUAL(100, box.storage.settings.voiceVolume());
}

void test_volume_rounds_an_admin_setting_to_a_step() {
    Box box;
    box.addContact("Granny");
    box.storage.settings.setVoiceVolume(75);  // set by an admin in Telegram
    box.start();
    box.press(Button::Left);
    box.press(Button::Middle);
    box.press(Button::Left);
    TEST_ASSERT_EQUAL(70, box.storage.settings.voiceVolume());
}

void test_volume_screen_closes_with_the_tick_the_arrow_or_a_swipe() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.press(Button::Left);
    box.press(Button::Middle);
    box.press(Button::Middle);  // the tick
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());  // still on Volume in the list
    box.press(Button::Middle);
    box.tap(20, 20);  // back arrow
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    box.press(Button::Middle);
    box.swipe(SwipeDirection::Right);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    box.press(Button::Middle);
    box.wait(Screens::kContactTimeoutMs);  // left alone
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
}

void test_admin_volume_change_waits_for_the_next_message() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);
    TEST_ASSERT_EQUAL(70, box.hw.audio.volume);
    box.storage.settings.setVoiceVolume(30);  // an admin, while it plays
    box.wait(Screens::kFrameMs);
    TEST_ASSERT_EQUAL(70, box.hw.audio.volume);  // no jump mid-message
    box.finishPlaying();
    box.tapBubble(1);
    TEST_ASSERT_EQUAL(30, box.hw.audio.volume);  // the next one is quieter
}

// ---- Alert sounds (ticket 2.6) ----

namespace {

size_t chimes(const Box& box) {
    return static_cast<size_t>(std::count_if(box.hw.audio.sounds.begin(), box.hw.audio.sounds.end(),
                                             [](const auto& s) { return s.first == Sound::NewMessage; }));
}

// Puts the box in quiet hours: 14:00 to 15:00, and it's 14:32.
void makeItQuietHours(Box& box) {
    box.storage.settings.setTimezone("Europe/London");
    box.storage.settings.setQuietHours(14 * 60, 15 * 60);
}

}  // namespace

void test_no_chime_for_messages_already_on_the_box_at_start_up() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, chimes(box));
}

void test_new_message_chimes_at_the_alert_volume_not_the_voice_volume() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.storage.settings.setAlertVolume(40);
    box.storage.settings.setVoiceVolume(90);
    box.start();
    const uint8_t voiceBefore = box.hw.audio.volume;
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(1, box.hw.audio.sounds.size());
    TEST_ASSERT_TRUE(box.hw.audio.sounds[0].first == Sound::NewMessage);
    TEST_ASSERT_EQUAL(40, box.hw.audio.sounds[0].second);
    TEST_ASSERT_EQUAL(voiceBefore, box.hw.audio.volume);  // the voice volume wasn't touched
}

void test_every_new_message_chimes_even_with_unread_ones_already() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    box.addUnread(granny);
    box.start();
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    box.wait(Screens::kRefreshMs);
    box.addUnread(grandad);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(2, chimes(box));
}

void test_messages_arriving_together_get_one_chime() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    box.start();
    box.addUnread(granny);
    box.addUnread(granny);
    box.addUnread(grandad);
    box.wait(Screens::kRefreshMs);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(1, chimes(box));
}

void test_sent_messages_do_not_chime() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.addMessage(granny, StoredMessage::Direction::Sent, StoredMessage::Status::Waiting);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, chimes(box));
}

void test_chime_waits_for_the_voice_note_playing_to_end() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, chimes(box));  // not over the top of Granny
    box.finishPlaying();
    TEST_ASSERT_EQUAL(1, chimes(box));
}

void test_chime_waits_for_recording_and_review_playback_to_end() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.open();
    box.press(Button::Middle);  // record
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, chimes(box));
    box.hw.files.writeFile(paths::kRecording, "mp3");
    box.hw.audio.nextRecordingMs = 5000;
    box.press(Button::Middle);  // stop: review
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    box.press(Button::Left);  // listen back
    box.press(Button::Middle);  // send, back to Granny's screen, where it's found
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(1, chimes(box));
}

void test_chime_on_the_volume_screen_too() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.press(Button::Left);
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Volume);
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(1, chimes(box));
}

void test_no_chime_in_quiet_hours_and_none_saved_for_later() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    makeItQuietHours(box);
    box.start();
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, chimes(box));
    box.hw.clock.unixSeconds += 30 * 60;  // 15:02, quiet hours over
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, chimes(box));
    TEST_ASSERT_EQUAL(1, box.unread(granny));  // it's still there, unread
}

void test_no_chime_when_the_alert_volume_is_0() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.storage.settings.setAlertVolume(0);
    box.start();
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, box.hw.audio.sounds.size());
}

void test_low_battery_sound_plays_at_the_alert_volume() {
    Box box;
    box.addContact("Granny");
    box.storage.settings.setAlertVolume(60);
    box.start();
    box.screens.queueSound(Sound::LowBattery);
    box.wait(Screens::kFrameMs);
    TEST_ASSERT_EQUAL(1, box.hw.audio.sounds.size());
    TEST_ASSERT_TRUE(box.hw.audio.sounds[0].first == Sound::LowBattery);
    TEST_ASSERT_EQUAL(60, box.hw.audio.sounds[0].second);
}

void test_low_battery_sound_waits_out_quiet_hours() {
    Box box;
    box.addContact("Granny");
    makeItQuietHours(box);
    box.start();
    box.screens.queueSound(Sound::LowBattery);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, box.hw.audio.sounds.size());
    box.hw.clock.unixSeconds += 30 * 60;
    box.wait(Screens::kFrameMs);
    TEST_ASSERT_EQUAL(1, box.hw.audio.sounds.size());
}

void test_two_sounds_waiting_play_one_after_the_other() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.screens.queueSound(Sound::LowBattery);
    box.addUnread(granny);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(1, box.hw.audio.sounds.size());  // not both at once
    box.wait(Screens::kSoundGapMs);
    TEST_ASSERT_EQUAL(2, box.hw.audio.sounds.size());
}

// ---- LEDs ----

void test_leds_follow_the_voice_while_recording() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.press(Button::Middle);
    box.hw.audio.level = 50;
    box.wait(Screens::kFrameMs);

    int lit = 0;
    for (const Colour& c : box.hw.leds.shown) lit += c != Colour{} ? 1 : 0;
    TEST_ASSERT_EQUAL(5, lit);
}

void test_leds_pulse_when_something_is_unread_and_go_off_once_heard() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.wait(Screens::kFrameMs);
    box.wait(500);
    TEST_ASSERT_FALSE(box.hw.leds.allShown(Colour{}));

    box.tapBubble(0);  // play
    box.finishPlaying();
    box.wait(Screens::kFrameMs);
    TEST_ASSERT_TRUE(box.hw.leds.allShown(Colour{}));
}

// ---------------------------------------------------------------------------
// Idle dim (ticket 2.10)

namespace {
constexpr uint32_t kDimMs = DeviceSettings::kDefaultIdleDimSeconds * 1000;
}

void test_screen_dims_after_a_minute_with_nothing_pressed() {
    Box box;
    box.addContact("Granny");
    box.start();
    TEST_ASSERT_EQUAL(Screens::kScreenBrightness, box.hw.display.brightness);
    box.wait(kDimMs - Screens::kStartingScreenMs - 1);  // counted from start-up
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
    TEST_ASSERT_EQUAL(Screens::kDimBrightness, box.hw.display.brightness);
}

void test_dimmed_screen_is_the_holding_screen() {
    Box box;
    box.storage.settings.setChildName("Child");
    box.addContact("Granny");
    box.start();
    TEST_ASSERT_TRUE(box.hw.display.shows("Granny"));
    box.wait(kDimMs);
    // Only "Child's voice box": no contacts, controls or version.
    TEST_ASSERT_EQUAL(1, box.hw.display.shown.size());
    TEST_ASSERT_EQUAL_STRING("Child's voice box", box.hw.display.shown[0].c_str());
    box.press(Button::Middle);  // back as it was
    TEST_ASSERT_TRUE(box.hw.display.shows("Granny"));
    TEST_ASSERT_FALSE(box.hw.display.shows("voice box"));

    // On review too: the holding screen, then review again.
    box.open();
    box.record(4000);
    box.wait(kDimMs);
    TEST_ASSERT_TRUE(box.hw.display.shows("Child's voice box"));
    box.tap(160, 120);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_FALSE(box.hw.display.shows("voice box"));
}

void test_holding_screen_with_a_long_name() {
    Box box;
    box.storage.settings.setChildName("Maximiliana-Josephina");
    box.addContact("Granny");
    box.start();
    box.wait(kDimMs);
    TEST_ASSERT_TRUE(box.hw.display.shows("Maximiliana-Josephina's"));
    TEST_ASSERT_TRUE(box.hw.display.shows("voice box"));
}

void test_any_press_restarts_the_idle_time() {
    Box box;
    box.addContact("Granny");
    box.addContact("Grandad");
    box.start();
    box.wait(kDimMs - 5000);
    box.press(Button::Right);
    box.wait(kDimMs - 1);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
}

void test_idle_dim_time_is_the_admins_setting() {
    Box box;
    box.addContact("Granny");
    TEST_ASSERT_TRUE(box.storage.settings.setIdleDimSeconds(30));
    box.start();
    box.wait(30 * 1000);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
}

void test_waking_tap_does_nothing_else() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.start();
    box.wait(kDimMs);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
    box.tap(kPhotoX, kPhotoY);  // would open Granny if the screen were bright
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    TEST_ASSERT_EQUAL(Screens::kScreenBrightness, box.hw.display.brightness);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(granny, box.screens.currentContact());
    box.tap(kPhotoX, kPhotoY);  // now it does
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Contact);
}

void test_waking_on_a_contacts_screen_never_starts_a_recording() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addContact("Grandad");
    box.start();
    box.open();
    box.wait(kDimMs);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
    box.press(Button::Middle);  // record, if it were bright
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());
    // Back to the list, on the contact it was on.
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(granny, box.screens.currentContact());
}

void test_waking_goes_to_the_first_contact_with_unread_messages() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    const uint32_t auntie = box.addContact("Auntie");
    box.addUnread(auntie);
    box.addUnread(grandad);
    box.start();
    box.wait(kDimMs);
    box.press(Button::Left);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(grandad, box.screens.currentContact());  // first in the list, not the newest
}

void test_waking_with_nothing_unread_stays_on_the_last_contact() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    box.start();
    box.press(Button::Right);
    box.wait(kDimMs);
    box.press(Button::Right);  // wakes only, doesn't move
    TEST_ASSERT_EQUAL(grandad, box.screens.currentContact());

    // On the Volume screen: back to the list, on Volume.
    box.press(Button::Right);
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Volume);
    const uint8_t volume = box.storage.settings.voiceVolume();
    box.wait(kDimMs);
    box.press(Button::Right);  // would be louder
    TEST_ASSERT_EQUAL(volume, box.storage.settings.voiceVolume());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_TRUE(box.screens.isVolumeSelected());
}

void test_idle_time_doesnt_count_while_playing() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);
    box.wait(5 * 60 * 1000);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.finishPlaying();
    box.wait(kDimMs - 1);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
}

void test_idle_time_doesnt_count_while_recording() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.press(Button::Middle);  // record
    box.hw.files.writeFile(paths::kRecording, "mp3");
    box.wait(5 * 60 * 1000);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Recording);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.hw.audio.nextRecordingMs = 5 * 60 * 1000;
    box.press(Button::Middle);  // stop: a real press, not a wake-up
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    box.wait(kDimMs - 1);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
}

void test_new_message_brightens_the_screen_and_restarts_the_time() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    box.start();
    box.wait(kDimMs);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
    box.addUnread(grandad);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(grandad, box.screens.currentContact());
    // The idle time starts again from the message.
    box.wait(kDimMs - 1);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
    box.wait(1);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
}

void test_new_message_in_quiet_hours_doesnt_light_the_screen() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    makeItQuietHours(box);
    box.start();
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_TRUE(box.screens.isQuiet());
    box.addUnread(grandad);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_FALSE(box.hw.display.on);
    TEST_ASSERT_FALSE(box.screens.isQuietScreenShowing());
}

// ---------------------------------------------------------------------------
// Unread glow, badge and Zzz (ticket 2.10)

namespace {

// Circles centred on (x, kPhotoY), bigger than `radius` and lighter than the
// background: the glow.
size_t glowRings(const Box& box, int16_t x, int16_t radius) {
    size_t n = 0;
    for (const auto& c : box.hw.display.shownCircles) {
        if (c.x == x && c.y == layout::kPhotoY && c.radius > radius && c.colour.b > 40) ++n;
    }
    return n;
}

}  // namespace

void test_unread_glow_behind_middle_and_side_contacts() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addContact("Grandad");
    box.addUnread(granny);
    box.start();
    // Granny in the middle: the glow, and the count badge.
    TEST_ASSERT_TRUE(glowRings(box, layout::kPhotoX, layout::kPhotoRadius) > 0);
    // Smooth: one ring per pixel. And clear of the top of the screen.
    TEST_ASSERT_TRUE(glowRings(box, layout::kPhotoX, layout::kPhotoRadius) >= 8);
    for (const auto& c : box.hw.display.shownCircles) {
        if (c.x == layout::kPhotoX && c.y == layout::kPhotoY) {
            TEST_ASSERT_TRUE_MESSAGE(c.y - c.radius >= 8, "the glow reaches the top of the screen");
        }
    }
    TEST_ASSERT_TRUE(box.hw.display.shows("1"));

    // Grandad in the middle, Granny on the left: her glow, but no badge or dot.
    box.press(Button::Right);
    box.wait(Screens::kSlideMs);
    TEST_ASSERT_EQUAL(0, glowRings(box, layout::kPhotoX, layout::kPhotoRadius));
    TEST_ASSERT_TRUE(glowRings(box, layout::kSidePhotoLeftX, layout::kSidePhotoRadius) > 0);
    TEST_ASSERT_FALSE(box.hw.display.shows("1"));
    for (const auto& c : box.hw.display.shownCircles) {
        TEST_ASSERT_FALSE_MESSAGE(c.radius <= 10 && c.colour.r > 200 && c.colour.g < 80, "a red dot");
    }

    // Heard: no glow anywhere.
    box.storage.markHeard(granny, box.storage.messages.messages(granny)[0].id);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_EQUAL(0, glowRings(box, layout::kSidePhotoLeftX, layout::kSidePhotoRadius));
}

void test_zzz_is_on_top_of_the_photo() {
    Box box;
    Contact c;
    c.telegramId = 2000;
    c.name = "Granny";
    c.timezone = "Europe/London";
    c.sleepStart = 14 * 60;  // it's 14:32 in London
    c.sleepEnd = 15 * 60;
    const uint32_t granny = box.storage.people.addContact(c);
    box.addUnread(granny);  // the badge as well
    box.storage.settings.setTimezone("Europe/London");
    box.start();
    TEST_ASSERT_TRUE(box.hw.display.shows("1"));
    size_t letters = 0;
    for (const auto& t : box.hw.display.shownTexts) {
        if (t.text != "z" && t.text != "Z") continue;
        ++letters;
        // Every corner of the letter is inside the photo's circle.
        const int w = box.hw.display.textWidth(t.text, t.size), h = box.hw.display.textHeight(t.size);
        // In the bottom left, clear of the unread badge (top right).
        TEST_ASSERT_TRUE_MESSAGE(t.x + w < layout::kPhotoX, "a Z right of the middle");
        TEST_ASSERT_TRUE_MESSAGE(t.y + h > layout::kPhotoY, "a Z wholly above the middle");
        for (int cx : {static_cast<int>(t.x), t.x + w}) {
            for (int cy : {static_cast<int>(t.y), t.y + h}) {
                const int dx = cx - layout::kPhotoX, dy = cy - layout::kPhotoY;
                TEST_ASSERT_TRUE_MESSAGE(dx * dx + dy * dy <= layout::kPhotoRadius * layout::kPhotoRadius,
                                         "a Z sticks out of the photo");
            }
        }
    }
    TEST_ASSERT_EQUAL(3, letters);
}

// ---------------------------------------------------------------------------
// Possessive names (ticket 2.11)

void test_child_name_ending_in_s_on_the_box() {
    Box box;
    box.storage.settings.setChildName("Dennis");
    box.addContact("Granny");
    box.screens.begin();
    TEST_ASSERT_TRUE(box.hw.display.shows("Dennis' voice box"));  // starting up
    TEST_ASSERT_FALSE(box.hw.display.shows("Dennis's"));
    box.wait(Screens::kStartingScreenMs + DeviceSettings::kDefaultIdleDimSeconds * 1000);
    TEST_ASSERT_TRUE(box.screens.isDimmed());
    TEST_ASSERT_TRUE(box.hw.display.shows("Dennis' voice box"));  // the holding screen
    TEST_ASSERT_FALSE(box.hw.display.shows("Dennis's"));
}

// ---------------------------------------------------------------------------
// Quiet hours (ticket 2.12). makeItQuietHours: 14:00 to 15:00, and it's 14:32:05.

namespace {
// The countdown dots on the quiet hours screen: (lit, out).
std::pair<int, int> countdownDots(const Box& box) {
    int lit = 0, out = 0;
    for (const auto& c : box.hw.display.shownCircles) {
        if (c.y != 202 || c.radius != 7) continue;
        if (c.colour.r > 200) ++lit; else ++out;
    }
    return {lit, out};
}
}  // namespace

void test_quiet_hours_turn_the_screen_and_lights_off() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    makeItQuietHours(box);
    box.start();
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_TRUE(box.screens.isQuiet());
    TEST_ASSERT_FALSE(box.hw.display.on);
    TEST_ASSERT_TRUE(box.hw.leds.allShown(Colour{0, 0, 0}));  // no unread pulse
    // And it stays that way: no dimming or holding screen.
    box.wait(10 * 60 * 1000);
    TEST_ASSERT_FALSE(box.hw.display.on);
    TEST_ASSERT_FALSE(box.screens.isDimmed());
}

void test_tap_in_quiet_hours_shows_the_quiet_screen_for_10_seconds() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    makeItQuietHours(box);
    box.start();
    box.wait(Screens::kQuietCheckMs);
    box.tap(kPhotoX, kPhotoY);  // would open Granny
    TEST_ASSERT_TRUE(box.screens.isQuietScreenShowing());
    TEST_ASSERT_TRUE(box.hw.display.on);
    TEST_ASSERT_EQUAL(Screens::kDimBrightness, box.hw.display.brightness);
    TEST_ASSERT_TRUE(box.hw.display.shows("15:00"));  // when the box works again
    TEST_ASSERT_TRUE(box.hw.display.shows("Z"));
    TEST_ASSERT_FALSE(box.hw.display.shows("Granny"));
    // Taps and presses do nothing else.
    box.press(Button::Middle);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(granny, box.screens.currentContact());
    TEST_ASSERT_TRUE(box.hw.audio.recording.empty());
    // Dark again 10 seconds after the last one.
    box.wait(Screens::kQuietScreenMs - 1);
    TEST_ASSERT_TRUE(box.hw.display.on);
    box.wait(1);
    TEST_ASSERT_FALSE(box.hw.display.on);
    TEST_ASSERT_FALSE(box.screens.isQuietScreenShowing());
}

void test_quiet_screen_countdown_for_short_quiet_hours() {
    Box box;
    box.addContact("Granny");
    makeItQuietHours(box);  // an hour, so the countdown runs the whole time
    box.start();
    box.wait(Screens::kQuietCheckMs);
    box.press(Button::Left);
    // 27 minutes 55 seconds left of 60: 5 of 10 dots.
    TEST_ASSERT_EQUAL(5, countdownDots(box).first);
    TEST_ASSERT_EQUAL(5, countdownDots(box).second);
}

void test_no_countdown_until_the_last_3_hours() {
    Box box;
    box.addContact("Granny");
    box.storage.settings.setTimezone("Europe/London");
    box.storage.settings.setQuietHours(12 * 60, 19 * 60);  // 4 hours 28 minutes left
    box.start();
    box.wait(Screens::kQuietCheckMs);
    box.press(Button::Left);
    TEST_ASSERT_TRUE(box.hw.display.shows("19:00"));
    TEST_ASSERT_EQUAL(0, countdownDots(box).first + countdownDots(box).second);
}

void test_end_of_quiet_hours_brings_back_the_lights_and_missed_sounds() {
    Box box;
    box.addContact("Granny");
    const uint32_t grandad = box.addContact("Grandad");
    makeItQuietHours(box);
    box.start();
    box.wait(Screens::kQuietCheckMs);
    box.addUnread(grandad);  // arrives overnight: no chime, no light
    box.screens.queueSound(Sound::LowBattery);
    box.wait(Screens::kRefreshMs);
    TEST_ASSERT_TRUE(box.hw.audio.sounds.empty());
    TEST_ASSERT_TRUE(box.hw.leds.allShown(Colour{0, 0, 0}));

    box.hw.clock.unixSeconds += 30 * 60;  // 15:02
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_FALSE(box.screens.isQuiet());
    TEST_ASSERT_TRUE(box.hw.display.on);
    TEST_ASSERT_EQUAL(Screens::kScreenBrightness, box.hw.display.brightness);
    // On the list, at Grandad, whose message arrived overnight.
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Home);
    TEST_ASSERT_EQUAL(grandad, box.screens.currentContact());
    box.wait(Screens::kFrameMs);
    TEST_ASSERT_FALSE(box.hw.leds.allShown(Colour{0, 0, 0}));  // the unread pulse
    TEST_ASSERT_EQUAL(1, box.hw.audio.sounds.size());
    TEST_ASSERT_TRUE(box.hw.audio.sounds[0].first == Sound::LowBattery);
}

void test_quiet_hours_wait_for_a_voice_note_to_finish() {
    Box box;
    const uint32_t granny = box.addContact("Granny");
    box.addUnread(granny);
    box.start();
    box.open();
    box.tapBubble(0);
    makeItQuietHours(box);
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_FALSE(box.screens.isQuiet());  // still playing
    box.finishPlaying();
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_TRUE(box.screens.isQuiet());
}

void test_recording_on_review_waits_through_quiet_hours() {
    Box box;
    box.addContact("Granny");
    box.start();
    box.open();
    box.record(4000);
    makeItQuietHours(box);
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_TRUE(box.screens.isQuiet());
    box.press(Button::Middle);  // send, if it weren't quiet hours
    TEST_ASSERT_TRUE(box.storage.outbox.empty());
    box.hw.clock.unixSeconds += 30 * 60;
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_TRUE(box.screens.screen() == Screen::Review);
    TEST_ASSERT_TRUE(box.hw.files.exists(paths::kRecording));
}

void test_pretend_quiet_hours_on_the_box() {
    Box box;
    box.addContact("Granny");
    box.storage.settings.setTimezone("Europe/London");
    box.storage.settings.setQuietHours(19 * 60, 7 * 60);
    box.start();
    TEST_ASSERT_FALSE(box.screens.isQuiet());
    box.storage.settings.pretendQuietHours(kNow + 100 * 60, 12 * 60);  // 100 minutes left
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_TRUE(box.screens.isQuiet());
    box.press(Button::Left);
    TEST_ASSERT_TRUE(box.hw.display.shows("16:12"));
    TEST_ASSERT_EQUAL(6, countdownDots(box).first);
    box.storage.settings.pretendQuietHours(0, 0);
    box.wait(Screens::kQuietCheckMs);
    TEST_ASSERT_FALSE(box.screens.isQuiet());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_starts_with_name_and_version_then_home);
    RUN_TEST(test_start_up_screen_uses_the_childs_name);
    RUN_TEST(test_start_up_screen_splits_a_long_name);
    RUN_TEST(test_no_contacts_screen_until_one_is_added);
    RUN_TEST(test_buttons_and_swipes_move_between_contacts_and_wrap_round);
    RUN_TEST(test_tapping_the_side_contacts_moves_to_them);
    RUN_TEST(test_asleep_contact_shows_zzz);
    RUN_TEST(test_list_arrows_and_ring_can_be_tapped);
    RUN_TEST(test_with_one_contact_volume_is_either_side);
    RUN_TEST(test_swiping_up_on_the_list_does_nothing);
    RUN_TEST(test_new_contact_does_not_move_the_child_along);
    RUN_TEST(test_removed_contact_falls_back_to_the_first);
    RUN_TEST(test_input_ignored_while_starting);
    RUN_TEST(test_list_only_moves_and_opens);
    RUN_TEST(test_opening_shows_the_contact_on_screen);
    RUN_TEST(test_back_to_the_list_with_the_arrow_or_a_swipe_not_the_left_button);
    RUN_TEST(test_contact_screen_left_alone_goes_back_to_the_list);
    RUN_TEST(test_contact_screen_waits_while_playing);
    RUN_TEST(test_removed_contact_screen_goes_back_to_the_list);
    RUN_TEST(test_tapping_the_name_or_photo_opens_details_and_anything_closes_them);
    RUN_TEST(test_details_show_their_time_sleep_and_message_counts);
    RUN_TEST(test_details_say_a_different_day_there);
    RUN_TEST(test_leaving_the_screen_closes_details);
    RUN_TEST(test_middle_button_starts_recording);
    RUN_TEST(test_recording_that_will_not_start_stays_on_the_contact);
    RUN_TEST(test_short_recording_is_thrown_away);
    RUN_TEST(test_recording_long_enough_goes_to_review);
    RUN_TEST(test_tapping_anywhere_stops_recording);
    RUN_TEST(test_recording_stops_at_the_time_limit);
    RUN_TEST(test_send_puts_recording_in_outbox_and_history_then_back_to_the_contact);
    RUN_TEST(test_send_goes_to_the_contact_on_screen);
    RUN_TEST(test_send_failure_stays_on_review);
    RUN_TEST(test_listen_plays_the_recording_back);
    RUN_TEST(test_delete_asks_first_and_no_goes_back);
    RUN_TEST(test_delete_yes_moves_recording_to_bin);
    RUN_TEST(test_confirm_by_tapping_tick_and_cross);
    RUN_TEST(test_review_waits_until_sent_or_deleted);
    RUN_TEST(test_delete_question_waits_too_and_wakes_on_it);
    RUN_TEST(test_tapping_a_bubble_plays_it_and_marks_it_heard_at_the_end);
    RUN_TEST(test_stopping_early_does_not_mark_heard);
    RUN_TEST(test_going_back_to_the_list_stops_playing_without_marking_heard);
    RUN_TEST(test_tapping_the_newest_bubble_plays_it);
    RUN_TEST(test_message_that_will_not_play_is_left_unread);
    RUN_TEST(test_recording_stops_playback_first);
    RUN_TEST(test_contact_screen_shows_the_last_three_messages_as_bubbles);
    RUN_TEST(test_tapping_a_bubble_plays_that_message_and_tapping_again_stops_it);
    RUN_TEST(test_tapping_between_bubbles_does_nothing);
    RUN_TEST(test_buttons_scroll_older_and_newer_and_stop_at_the_ends);
    RUN_TEST(test_arrows_can_be_tapped_and_swipes_scroll_too);
    RUN_TEST(test_tapping_the_record_hint_records);
    RUN_TEST(test_opens_at_the_oldest_unheard_message);
    RUN_TEST(test_after_sending_the_newest_messages_show);
    RUN_TEST(test_volume_opens_from_the_list_and_changes_in_steps_with_a_beep);
    RUN_TEST(test_volume_on_the_box_never_changes_the_alert_volume);
    RUN_TEST(test_volume_stops_at_10_and_100);
    RUN_TEST(test_volume_rounds_an_admin_setting_to_a_step);
    RUN_TEST(test_volume_screen_closes_with_the_tick_the_arrow_or_a_swipe);
    RUN_TEST(test_admin_volume_change_waits_for_the_next_message);
    RUN_TEST(test_no_chime_for_messages_already_on_the_box_at_start_up);
    RUN_TEST(test_new_message_chimes_at_the_alert_volume_not_the_voice_volume);
    RUN_TEST(test_every_new_message_chimes_even_with_unread_ones_already);
    RUN_TEST(test_messages_arriving_together_get_one_chime);
    RUN_TEST(test_sent_messages_do_not_chime);
    RUN_TEST(test_chime_waits_for_the_voice_note_playing_to_end);
    RUN_TEST(test_chime_waits_for_recording_and_review_playback_to_end);
    RUN_TEST(test_chime_on_the_volume_screen_too);
    RUN_TEST(test_no_chime_in_quiet_hours_and_none_saved_for_later);
    RUN_TEST(test_no_chime_when_the_alert_volume_is_0);
    RUN_TEST(test_low_battery_sound_plays_at_the_alert_volume);
    RUN_TEST(test_low_battery_sound_waits_out_quiet_hours);
    RUN_TEST(test_two_sounds_waiting_play_one_after_the_other);
    RUN_TEST(test_leds_follow_the_voice_while_recording);
    RUN_TEST(test_leds_pulse_when_something_is_unread_and_go_off_once_heard);
    RUN_TEST(test_screen_dims_after_a_minute_with_nothing_pressed);
    RUN_TEST(test_dimmed_screen_is_the_holding_screen);
    RUN_TEST(test_holding_screen_with_a_long_name);
    RUN_TEST(test_any_press_restarts_the_idle_time);
    RUN_TEST(test_idle_dim_time_is_the_admins_setting);
    RUN_TEST(test_waking_tap_does_nothing_else);
    RUN_TEST(test_waking_on_a_contacts_screen_never_starts_a_recording);
    RUN_TEST(test_waking_goes_to_the_first_contact_with_unread_messages);
    RUN_TEST(test_waking_with_nothing_unread_stays_on_the_last_contact);
    RUN_TEST(test_idle_time_doesnt_count_while_playing);
    RUN_TEST(test_idle_time_doesnt_count_while_recording);
    RUN_TEST(test_new_message_brightens_the_screen_and_restarts_the_time);
    RUN_TEST(test_new_message_in_quiet_hours_doesnt_light_the_screen);
    RUN_TEST(test_unread_glow_behind_middle_and_side_contacts);
    RUN_TEST(test_zzz_is_on_top_of_the_photo);
    RUN_TEST(test_child_name_ending_in_s_on_the_box);
    RUN_TEST(test_quiet_hours_turn_the_screen_and_lights_off);
    RUN_TEST(test_tap_in_quiet_hours_shows_the_quiet_screen_for_10_seconds);
    RUN_TEST(test_quiet_screen_countdown_for_short_quiet_hours);
    RUN_TEST(test_no_countdown_until_the_last_3_hours);
    RUN_TEST(test_end_of_quiet_hours_brings_back_the_lights_and_missed_sounds);
    RUN_TEST(test_quiet_hours_wait_for_a_voice_note_to_finish);
    RUN_TEST(test_recording_on_review_waits_through_quiet_hours);
    RUN_TEST(test_pretend_quiet_hours_on_the_box);
    return UNITY_END();
}
