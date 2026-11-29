#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "app/audio/Volume.h"
#include "app/storage/Storage.h"
#include "app/time/TimeChecks.h"
#include "hal/Hardware.h"

namespace fvb {

// What the child sees and touches: the contacts list (home), a contact's own
// screen (their conversation), recording and review.
//
// ROUGH DRAFTS (ticket 1.11). These exist so the whole flow can be tried on the
// laptop. The real look and controls are decided on the device in ticket 2.5.
// The rules from section 4 of the requirements are the part to keep: recordings
// under 2 seconds are thrown away, the time limit stops recording, delete asks
// first and moves the recording to the bin, Send goes to the outbox
// and straight back home, and playing a received message to the end marks it
// heard.
//
// Controls (Left, Middle and Right are the three buttons under the screen):
//
//   Home       The contacts list, for choosing who to talk to. The current
//              contact is big in the middle, the previous and next smaller
//              either side. Left/Right, swipe, or tap a side contact or an
//              arrow: move. Middle, or tap the middle contact or the ring:
//              open their screen. Nothing plays or records from here.
//              After the last contact (and before the first) is Volume, a
//              speaker. Opening it shows the volume screen.
//   Volume     Left, or tap -, quieter. Right, or tap +, louder. Each beeps at
//              the new volume. 10% to 100% in steps of 10, saved as the voice
//              volume (the same setting as an admin's /volume). Middle, the
//              tick, the back arrow or swipe right: back to the list.
//   Contact    One person, laid out like a chat: their voice notes as bubbles,
//              theirs on the left and the child's on the right, newest at the
//              bottom. Tap a bubble to play it (tap again to stop). Left, or
//              tap the up arrow, or swipe down: older messages. Right, or tap
//              the down arrow, or swipe up: newer. Middle: record. The back
//              arrow (top left), or swipe right: back to the list. Opens at the
//              oldest unheard message, so none are off the screen.
//              Tap the name or photo in the bar: a pop-up with details for
//              grown-ups (their time, asleep or awake, messages each way).
//              Any tap or button closes it, and does nothing else.
//              Left alone for 2 minutes with nothing playing: back to the list.
//   Recording  Any button or tap: stop.
//   Review     Left: listen. Middle: send. Right: delete. (No re-record: delete,
//              then record again.)
//   Confirm    Right (tick): yes. Left or Middle (cross): no.
//              Send and delete go back to the contact's screen. A recording
//              left on review waits there until the child sends or deletes it
//              (ticket 2.10; it used to be binned after 2 minutes).
//
// Idle dim (ticket 2.10): after the admin's idle dim time (default 1 minute)
// with no taps or button presses, the screen dims and shows the holding screen:
// "<name>'s voice box", white on black, nothing else. The time doesn't count
// while something is playing or recording. The next tap or press only
// brightens it, and does nothing else, so a toddler's wake-up tap can't open a
// contact or start a recording. On waking, a recording on review stays there;
// otherwise it's the contacts list, on the first contact with unread messages,
// or the one it was last on. A new message wakes it the same way (except in
// quiet hours) and restarts the time.
//
// Quiet hours (ticket 2.12): the screen and LEDs are off, with no sounds, and
// a new message doesn't light the screen. A tap or press shows the quiet hours
// screen for kQuietScreenMs, dimmed: a Zzz, the time the box works again and,
// near the end, a countdown of dots. Taps and presses then do nothing else.
// Quiet hours wait for anything playing or recording to finish first. When
// they end, the box comes back as it does from idle dim, the unread LEDs come
// back on and any missed low battery sound plays.
//
// Unread messages (ticket 2.10): a red glow behind the photo of every contact
// with unread messages, middle or side. The count badge is only on the middle
// contact. Asleep: the photo is darkened with "Zzz" on top of it.
//
// Alert sounds (ticket 2.6): a chime when new voice notes arrive, at the
// admin's alert volume. Notes that arrive together (found in the same check,
// every kRefreshMs) get one chime. A chime waits while a voice note or the
// review recording is playing, or while recording, then plays once it ends.
// No chimes in quiet hours, and none are saved up for afterwards. The low
// battery sound (from App) waits the same way, and also waits out quiet hours.
//
// Everything here runs from App::tick, so it shares the box's lock with the bot.
class Screens {
public:
    enum class Screen : uint8_t {
        Starting,         // name and version, briefly
        NoContacts,       // nobody to talk to yet: a note for the parent
        Home,     // the contacts list
        Contact,  // one contact: their conversation, and record
        Volume,   // the child changing the voice note volume
        Recording,
        Review,
        ConfirmDelete,
    };

    static constexpr uint32_t kStartingScreenMs = 1500;
    // Recordings shorter than this are taken to be accidental taps.
    // Requirements section 4 says to tune this on the device.
    static constexpr uint32_t kShortestRecordingMs = 2000;
    // How often moving things are redrawn while recording or playing. The
    // requirements cap screen and LED updates at 15 to 20 a second while recording.
    static constexpr uint32_t kFrameMs = 66;
    // How long the contacts list takes to slide along one place.
    static constexpr uint32_t kSlideMs = 260;
    // How often the home screen looks again at the contacts list, unread counts
    // and who is asleep, in case the bot changed something.
    static constexpr uint32_t kRefreshMs = 2000;
    // Screen brightness, in percent: normally, and once dimmed after the idle
    // dim time. Tune the dim level on the device.
    static constexpr uint8_t kScreenBrightness = 70;
    static constexpr uint8_t kDimBrightness = 15;
    // How long the quiet hours screen shows after a tap or press.
    static constexpr uint32_t kQuietScreenMs = 10 * 1000;
    // How often to look at the clock for quiet hours starting and ending.
    static constexpr uint32_t kQuietCheckMs = 1000;
    // A contact's screen left this long with nothing pressed or playing goes
    // back to the contacts list, so the box shows everyone when it's left alone.
    static constexpr uint32_t kContactTimeoutMs = 2 * 60 * 1000;
    // Voice notes shown as bubbles on a contact's screen.
    static constexpr size_t kBubblesShown = 3;
    // The Volume item in the contacts list uses this in place of a contact number.
    static constexpr uint32_t kVolumeSlot = 0xFFFFFFFFu;
    static constexpr uint8_t kMinVolume = volume::kMinVoice;
    static constexpr uint8_t kVolumeStep = volume::kVoiceStep;
    // The least time between one alert sound starting and the next, so two
    // never play over each other (each is under a second long).
    static constexpr uint32_t kSoundGapMs = 1500;

    Screens(Hardware& hardware, Storage& storage) : hw_(hardware), storage_(storage) {}

    // Shows the starting screen. Call once from App::begin.
    void begin();
    // Call every loop. Moves on from the starting screen, notices when playback
    // or recording ends, and redraws when needed.
    void tick();
    void handle(const InputEvent& event);
    // Plays an alert sound at the alert volume as soon as nothing else is
    // playing. A new message chime is dropped if it's quiet hours by then; the
    // low battery sound waits for them to end. (New message chimes are queued
    // by the screens themselves.)
    void queueSound(Sound sound);

    // ---- For tests ----
    Screen screen() const { return screen_; }
    // The contact on screen. 0 if there are none.
    uint32_t currentContact() const;
    // The message being played (0 if nothing is, or if it's the review recording).
    uint32_t playingMessage() const { return playing_ == Playing::Message ? playingMessage_ : 0; }
    bool isPlayingRecording() const { return playing_ == Playing::Recording; }
    // True when the list is on the Volume item rather than a contact.
    bool isVolumeSelected() const { return currentNumber_ == kVolumeSlot; }
    // How many messages back the conversation is scrolled (0: the newest).
    size_t conversationScroll() const { return scroll_; }
    bool isInfoOpen() const { return infoOpen_; }
    bool isDimmed() const { return dimmed_; }
    bool isQuiet() const { return quiet_; }
    // During quiet hours: whether the quiet hours screen is showing (otherwise dark).
    bool isQuietScreenShowing() const { return quiet_ && quietShownUntil_ != 0; }
    // The centre of the nth bubble on screen, counting from the top. False if
    // there isn't one.
    bool bubbleCentre(size_t n, int16_t& x, int16_t& y) const {
        if (n >= bubbles_.size()) return false;
        x = static_cast<int16_t>(bubbles_[n].x + bubbles_[n].w / 2);
        y = static_cast<int16_t>(bubbles_[n].y + bubbles_[n].h / 2);
        return true;
    }
    uint32_t reviewDurationMs() const { return recordedMs_; }

private:
    enum class Playing : uint8_t { Nothing, Message, Recording };

    // Contacts and what's shown about them, reloaded every kRefreshMs.
    struct ContactView {
        Contact contact;
        size_t unread = 0;
        bool asleep = false;
        bool hasMessages = false;
    };

    // ---- Moving between screens ----
    void show(Screen screen);
    void goHome();
    void goToContact();
    void dimScreen();
    // Brightens the screen and goes where waking goes (see the top of this file).
    void wake();
    void checkQuietHours(uint64_t now, bool busy);
    void startQuietHours();
    void endQuietHours();
    void reloadContacts();
    void moveContact(int step);

    // ---- Per-screen input ----
    void handleHome(const InputEvent& event);
    void handleContact(const InputEvent& event);
    void handleVolume(const InputEvent& event);
    void changeVolume(int step);
    void handleRecording(const InputEvent& event);
    void handleReview(const InputEvent& event);
    void handleConfirm(const InputEvent& event);

    // ---- Actions ----
    void startRecording();
    void stopRecording();
    void sendRecording();
    void binRecording();
    void openContact();
    void scrollConversation(int step);
    size_t maxScroll() const;
    void playMessage(uint32_t contact, const StoredMessage& message);
    void playRecording();
    void stopPlaying();
    void checkPlaybackEnded();

    // ---- Alert sounds ----
    void noteArrivals(uint32_t contact, const std::vector<StoredMessage>& messages);
    void playWaitingSounds(uint64_t now);

    // ---- LEDs ----
    void updateLeds(uint64_t now);

    // ---- Drawing (ScreenDrawing.cpp) ----
    void draw();
    void drawStarting();
    void drawHolding();
    void drawQuiet();
    void drawNoContacts();
    void drawHome();
    void drawListItem(int slot, float place, bool decorations);
    bool sliding() const;
    void drawContact();
    void drawVolume();
    void drawVolumeItem(int16_t x, int16_t radius);
    void drawContactPhoto(const ContactView& view);
    void drawHeader(const ContactView& view, Colour band, bool backArrow);
    void drawContactInfo(const ContactView& view);
    void drawBubble(const StoredMessage& message, int16_t top);
    void drawRecording();
    void drawReview();
    void drawConfirm();
    void drawPhoto(const Contact& contact, int16_t centreX, int16_t centreY, int16_t radius, bool dimmed);
    std::string messageTimeText(int64_t time) const;

    const ContactView* current() const;
    int64_t unixNow() const;

    Hardware& hw_;
    Storage& storage_;

    Screen screen_ = Screen::Starting;
    bool dirty_ = true;
    uint64_t screenSince_ = 0;  // millisSinceBoot when this screen was shown
    uint64_t lastActivity_ = 0;  // last input, screen change or end of playback
    // For idle dim: the last tap or press, held at now while playing or
    // recording, so the time only counts when nothing is happening.
    uint64_t idleSince_ = 0;
    bool dimmed_ = false;
    bool arrivalWake_ = false;  // a new message has arrived: wake the screen
    QuietHoursWatcher quietWatch_;
    bool quiet_ = false;
    uint64_t quietShownUntil_ = 0;  // the quiet hours screen is showing until then; 0 when dark
    uint64_t lastQuietCheck_ = 0;
    bool quietChecked_ = false;
    uint64_t lastRefresh_ = 0;
    uint64_t lastFrame_ = 0;

    std::vector<ContactView> contacts_;
    bool anyUnread_ = false;
    uint32_t currentNumber_ = 0;  // contact number, so a new contact doesn't move the child along

    Playing playing_ = Playing::Nothing;
    // Where each bubble on a contact's screen was drawn, so a tap can find it.
    struct BubbleArea {
        int16_t x, y, w, h;
        uint32_t message;
    };
    std::vector<BubbleArea> bubbles_;

    uint32_t playingContact_ = 0;
    uint32_t playingMessage_ = 0;

    uint64_t recordingStarted_ = 0;
    uint32_t recordedMs_ = 0;

    size_t scroll_ = 0;  // on a contact's screen: messages back from the newest
    bool infoOpen_ = false;  // the details pop-up on a contact's screen
    // The contacts list sliding after a move: which way (1 the list moved
    // right, so the new item came in from the right; -1 left) and when it started.
    int slideDirection_ = 0;
    uint64_t slideStart_ = 0;

    // The newest received message id seen for each contact, to spot new ones.
    // Empty until the first look at the list, so messages already on the box
    // at start-up don't chime.
    std::map<uint32_t, uint32_t> newestReceived_;
    bool arrivalsKnown_ = false;
    bool newMessageSound_ = false;  // a chime is waiting
    bool lowBatterySound_ = false;
    bool soundPlayed_ = false;
    uint64_t lastSoundAt_ = 0;

    // What the LEDs were last set to, so they're only sent when something changes.
    uint8_t ledMode_ = 0xff;
    uint8_t ledValue_ = 0xff;
};

}  // namespace fvb
