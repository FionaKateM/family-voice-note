#include "app/screens/Screens.h"

#include <algorithm>
#include <iterator>

#include "app/audio/Volume.h"
#include "app/screens/ScreenLayout.h"
#include "app/storage/Paths.h"
#include "app/time/TimeChecks.h"

namespace fvb {

using namespace layout;

namespace {

// Which third of the screen's width x is in: 0, 1 or 2, matching the buttons.
int third(int16_t x) {
    if (x < kWidth / 3) return 0;
    if (x < kWidth * 2 / 3) return 1;
    return 2;
}

}  // namespace

// ---------------------------------------------------------------------------
// Start-up and the loop
// ---------------------------------------------------------------------------

void Screens::begin() {
    hw_.audio.setVolume(storage_.settings.voiceVolume());
    hw_.display.setBrightness(kScreenBrightness);
    show(Screen::Starting);
    draw();
    dirty_ = false;
}

void Screens::tick() {
    const uint64_t now = hw_.clock.millisSinceBoot();

    if (screen_ == Screen::Starting && now - screenSince_ >= kStartingScreenMs) {
        goHome();
    }

    checkPlaybackEnded();

    // Idle dim. The time doesn't count while something is playing or recording.
    const bool busy = screen_ == Screen::Starting || screen_ == Screen::Recording || playing_ != Playing::Nothing;
    if (busy) idleSince_ = now;
    checkQuietHours(now, busy);
    const uint64_t dimAfterMs = static_cast<uint64_t>(storage_.settings.idleDimSeconds()) * 1000;
    if (!quiet_ && !dimmed_ && now - idleSince_ >= dimAfterMs) dimScreen();

    if ((screen_ == Screen::Contact || screen_ == Screen::Volume) && playing_ == Playing::Nothing &&
        now - lastActivity_ >= kContactTimeoutMs) {
        goHome();
    }

    // Not while recording or on review: the card is busy with the recording,
    // and nothing can be chimed then anyway. New arrivals are found afterwards.
    const bool listing = screen_ == Screen::Home || screen_ == Screen::NoContacts || screen_ == Screen::Contact ||
                         screen_ == Screen::Volume;
    if (listing && now - lastRefresh_ >= kRefreshMs) {
        const uint32_t before = currentNumber_;
        reloadContacts();
        // The person on screen was removed: back to the list, not someone else's screen.
        if (screen_ == Screen::Contact && currentNumber_ != before) goHome();
        if (screen_ == Screen::NoContacts && !contacts_.empty()) show(Screen::Home);
        if (screen_ == Screen::Home && contacts_.empty()) show(Screen::NoContacts);
        dirty_ = true;
    }

    // A new message brightens the screen and restarts the idle dim time.
    if (arrivalWake_) {
        arrivalWake_ = false;
        idleSince_ = now;
        if (dimmed_) wake();
    }

    playWaitingSounds(now);

    // The list slides as fast as the screen can be redrawn, then one last,
    // still frame with the badges back.
    if (slideDirection_ != 0) {
        if (!sliding()) slideDirection_ = 0;
        dirty_ = true;
    }
    const bool moving = screen_ == Screen::Recording || playing_ != Playing::Nothing;
    if (now - lastFrame_ >= kFrameMs) {
        lastFrame_ = now;
        if (screen_ == Screen::Recording) {
            const uint64_t limitMs = static_cast<uint64_t>(storage_.settings.maxRecordingSeconds()) * 1000;
            if (now - recordingStarted_ >= limitMs) {
                hw_.log.info("Recording reached the time limit");
                stopRecording();
            }
        }
        if (moving) dirty_ = true;
        updateLeds(now);
    }

    if (dirty_) {
        dirty_ = false;
        draw();
    }
}

void Screens::handle(const InputEvent& event) {
    const uint64_t now = hw_.clock.millisSinceBoot();
    // Quiet hours: a tap or press only shows the quiet hours screen (again).
    if (quiet_) {
        if (quietShownUntil_ == 0) {
            hw_.display.setBrightness(kDimBrightness);
            hw_.display.setOn(true);
        }
        quietShownUntil_ = now + kQuietScreenMs;
        dirty_ = true;
        return;
    }
    idleSince_ = now;
    // A tap or press on a dimmed screen only brightens it.
    if (dimmed_) {
        wake();
        return;
    }
    lastActivity_ = now;
    switch (screen_) {
        case Screen::Starting:
            break;  // ignore anything pressed while starting up
        case Screen::NoContacts:
            break;
        case Screen::Home:
            handleHome(event);
            break;
        case Screen::Contact:
            handleContact(event);
            break;
        case Screen::Volume:
            handleVolume(event);
            break;
        case Screen::Recording:
            handleRecording(event);
            break;
        case Screen::Review:
            handleReview(event);
            break;
        case Screen::ConfirmDelete:
            handleConfirm(event);
            break;
    }
}

// ---------------------------------------------------------------------------
// Moving between screens
// ---------------------------------------------------------------------------

void Screens::show(Screen screen) {
    screen_ = screen;
    infoOpen_ = false;
    screenSince_ = hw_.clock.millisSinceBoot();
    lastActivity_ = screenSince_;
    dirty_ = true;
}

void Screens::goHome() {
    stopPlaying();
    reloadContacts();
    show(contacts_.empty() ? Screen::NoContacts : Screen::Home);
}

// Back to the current contact's screen, after recording or review.
// If they've been removed in the meantime, back to the list instead.
void Screens::goToContact() {
    const uint32_t before = currentNumber_;
    reloadContacts();
    if (current() == nullptr || currentNumber_ != before) {
        goHome();
        return;
    }
    scroll_ = 0;  // the newest, so a message just sent is in view
    show(Screen::Contact);
}

void Screens::checkQuietHours(uint64_t now, bool busy) {
    // The quiet hours screen goes dark again after a while.
    if (quiet_ && quietShownUntil_ != 0 && now >= quietShownUntil_) {
        quietShownUntil_ = 0;
        hw_.display.setOn(false);
    }
    if (quietChecked_ && now - lastQuietCheck_ < kQuietCheckMs) return;
    quietChecked_ = true;
    lastQuietCheck_ = now;
    const bool quietNow = isQuietHours(storage_.settings, hw_.clock);
    // Quiet hours never cut off a voice note or a recording: they start once
    // it's finished.
    if (quietNow && !quiet_ && busy) return;
    switch (quietWatch_.update(quietNow)) {
        case QuietHoursWatcher::Change::Started: startQuietHours(); break;
        case QuietHoursWatcher::Change::Ended: endQuietHours(); break;
        case QuietHoursWatcher::Change::None: break;
    }
}

void Screens::startQuietHours() {
    quiet_ = true;
    quietShownUntil_ = 0;
    dimmed_ = false;
    hw_.display.setOn(false);
    ledMode_ = 0xff;  // so the LEDs are sent again (off)
    hw_.log.info("Quiet hours: screen and lights off");
}

void Screens::endQuietHours() {
    quiet_ = false;
    quietShownUntil_ = 0;
    hw_.display.setOn(true);
    ledMode_ = 0xff;  // the unread LEDs come back on, if there's anything unread
    hw_.log.info("Quiet hours over");
    // Back as from idle dim: review stays, otherwise the list on the first
    // contact with unread messages, or the one it was on.
    wake();
}

void Screens::dimScreen() {
    dimmed_ = true;
    dirty_ = true;  // the holding screen
    hw_.display.setBrightness(kDimBrightness);
    hw_.log.debug("Screen dimmed");
}

void Screens::wake() {
    dimmed_ = false;
    hw_.display.setBrightness(kScreenBrightness);
    idleSince_ = hw_.clock.millisSinceBoot();
    // A recording waiting on review stays there, so it isn't lost from view.
    if (screen_ == Screen::Review || screen_ == Screen::ConfirmDelete) {
        lastActivity_ = idleSince_;
        dirty_ = true;
        return;
    }
    // Otherwise the contacts list: on the first contact with unread messages,
    // or the one it was last on.
    reloadContacts();
    for (const auto& view : contacts_) {
        if (view.unread > 0) {
            currentNumber_ = view.contact.number;
            break;
        }
    }
    slideDirection_ = 0;
    goHome();
}

// Reads every contact's index file. Fine on the laptop; on the device, with up
// to 30 contacts on the SD card every two seconds, ticket 2.5 may want the bot
// to say when something changed instead.
void Screens::reloadContacts() {
    lastRefresh_ = hw_.clock.millisSinceBoot();
    contacts_.clear();
    anyUnread_ = false;

    const bool timeKnown = hw_.clock.isTimeSet();
    const int64_t nowUnix = timeKnown ? hw_.clock.unixTime() : 0;
    const auto everyone = storage_.people.contacts();
    // Forget removed contacts, so a contact number used again starts afresh.
    for (auto it = newestReceived_.begin(); it != newestReceived_.end();) {
        const bool stillHere = std::any_of(everyone.begin(), everyone.end(),
                                           [&](const Contact& c) { return c.number == it->first; });
        it = stillHere ? std::next(it) : newestReceived_.erase(it);
    }
    for (const Contact& contact : everyone) {
        ContactView view;
        view.contact = contact;
        const auto messages = storage_.messages.messages(contact.number);
        noteArrivals(contact.number, messages);
        view.hasMessages = !messages.empty();
        view.unread = static_cast<size_t>(std::count_if(messages.begin(), messages.end(), [](const StoredMessage& m) {
            return m.status == StoredMessage::Status::Unread;
        }));
        view.asleep = timeKnown && isContactAsleep(contact, nowUnix);
        anyUnread_ = anyUnread_ || view.unread > 0;
        contacts_.push_back(view);
    }

    arrivalsKnown_ = true;

    if (contacts_.empty()) {
        currentNumber_ = 0;
    } else if (currentNumber_ != kVolumeSlot && current() == nullptr) {
        currentNumber_ = contacts_.front().contact.number;  // first time, or the contact was removed
    }
}

const Screens::ContactView* Screens::current() const {
    for (const auto& view : contacts_) {
        if (view.contact.number == currentNumber_) return &view;
    }
    return nullptr;
}

uint32_t Screens::currentContact() const { return currentNumber_; }

// The list is every contact, then the Volume item, wrapping round both ways.
void Screens::moveContact(int step) {
    if (contacts_.empty()) return;
    stopPlaying();
    const int count = static_cast<int>(contacts_.size()) + 1;  // + Volume, at the end
    int index = count - 1;
    for (int i = 0; i + 1 < count; ++i) {
        if (contacts_[i].contact.number == currentNumber_) index = i;
    }
    index = ((index + step) % count + count) % count;
    currentNumber_ = index == count - 1 ? kVolumeSlot : contacts_[index].contact.number;
    if (screen_ == Screen::Home) {
        slideDirection_ = step > 0 ? 1 : -1;
        slideStart_ = hw_.clock.millisSinceBoot();
    }
    dirty_ = true;
}

bool Screens::sliding() const {
    return screen_ == Screen::Home && slideDirection_ != 0 && hw_.clock.millisSinceBoot() - slideStart_ < kSlideMs;
}

int64_t Screens::unixNow() const { return hw_.clock.unixTime(); }

// ---------------------------------------------------------------------------
// Home
// ---------------------------------------------------------------------------

void Screens::handleHome(const InputEvent& event) {
    switch (event.type) {
        case InputEvent::Type::ButtonPress:
            if (event.button == Button::Left) moveContact(-1);
            if (event.button == Button::Right) moveContact(1);
            if (event.button == Button::Middle) {
                if (isVolumeSelected()) show(Screen::Volume);
                else openContact();
            }
            break;
        case InputEvent::Type::Swipe:
            if (event.swipe == SwipeDirection::Left) moveContact(1);
            if (event.swipe == SwipeDirection::Right) moveContact(-1);
            break;
        case InputEvent::Type::Tap:
            if (insideCircle(event.x, event.y, kPhotoX, kPhotoY, kPhotoRadius) ||
                insideCircle(event.x, event.y, kButtonX[1], kButtonHintY, kHintTapRadius)) {
                if (isVolumeSelected()) show(Screen::Volume);
                else openContact();
            } else if (insideCircle(event.x, event.y, kButtonX[0], kButtonHintY, kHintTapRadius)) {
                moveContact(-1);
            } else if (insideCircle(event.x, event.y, kButtonX[2], kButtonHintY, kHintTapRadius)) {
                moveContact(1);
            } else if (insideCircle(event.x, event.y, kSidePhotoLeftX, kPhotoY, kSidePhotoRadius)) {
                moveContact(-1);
            } else if (
                       insideCircle(event.x, event.y, kSidePhotoRightX, kPhotoY, kSidePhotoRadius)) {
                moveContact(1);
            }
            break;
    }
}

// ---------------------------------------------------------------------------
// A contact's screen
// ---------------------------------------------------------------------------

void Screens::handleContact(const InputEvent& event) {
    // The details pop-up: anything closes it, and does nothing else.
    if (infoOpen_) {
        infoOpen_ = false;
        dirty_ = true;
        return;
    }
    switch (event.type) {
        case InputEvent::Type::ButtonPress:
            if (event.button == Button::Left) scrollConversation(1);    // older
            if (event.button == Button::Middle) startRecording();
            if (event.button == Button::Right) scrollConversation(-1);  // newer
            break;
        case InputEvent::Type::Swipe:
            if (event.swipe == SwipeDirection::Right) goHome();
            // Like a phone: pulling the conversation down shows what's above it.
            if (event.swipe == SwipeDirection::Down) scrollConversation(1);
            if (event.swipe == SwipeDirection::Up) scrollConversation(-1);
            break;
        case InputEvent::Type::Tap:
            if (event.x < kBackIconRight && event.y < kTopIconsBottom) {
                goHome();
            } else if (event.y < kTopIconsBottom) {  // the name or photo
                stopPlaying();
                infoOpen_ = true;
                dirty_ = true;
            } else if (insideCircle(event.x, event.y, kButtonX[0], kButtonHintY, kHintTapRadius)) {
                scrollConversation(1);
            } else if (insideCircle(event.x, event.y, kButtonX[2], kButtonHintY, kHintTapRadius)) {
                scrollConversation(-1);
            } else if (insideCircle(event.x, event.y, kButtonX[1], kButtonHintY, kHintTapRadius)) {
                startRecording();
            } else {
                // A bubble: play that voice note, or stop it if it's the one playing.
                for (const BubbleArea& b : bubbles_) {
                    if (event.x < b.x || event.x >= b.x + b.w || event.y < b.y || event.y >= b.y + b.h) continue;
                    if (playing_ == Playing::Message && playingMessage_ == b.message) {
                        stopPlaying();
                    } else {
                        StoredMessage message;
                        if (storage_.messages.find(currentNumber_, b.message, message)) {
                            stopPlaying();
                            playMessage(currentNumber_, message);
                        }
                    }
                    break;
                }
            }
            break;
    }
}

// ---------------------------------------------------------------------------
// Volume
// ---------------------------------------------------------------------------

void Screens::handleVolume(const InputEvent& event) {
    switch (event.type) {
        case InputEvent::Type::ButtonPress:
            if (event.button == Button::Left) changeVolume(-1);
            if (event.button == Button::Middle) goHome();
            if (event.button == Button::Right) changeVolume(1);
            break;
        case InputEvent::Type::Swipe:
            if (event.swipe == SwipeDirection::Right) goHome();
            break;
        case InputEvent::Type::Tap:
            if (event.x < kBackIconRight && event.y < kTopIconsBottom) goHome();
            else if (insideCircle(event.x, event.y, kButtonX[0], kButtonHintY, kHintTapRadius)) changeVolume(-1);
            else if (insideCircle(event.x, event.y, kButtonX[1], kButtonHintY, kHintTapRadius)) goHome();
            else if (insideCircle(event.x, event.y, kButtonX[2], kButtonHintY, kHintTapRadius)) changeVolume(1);
            break;
    }
}

// One step quieter (-1) or louder (1), saved straight away, with a beep at the
// new volume so the child hears the difference.
void Screens::changeVolume(int step) {
    const uint8_t next = volume::stepVoice(storage_.settings.voiceVolume(), step);
    storage_.settings.setVoiceVolume(next);
    hw_.audio.setVolume(next);  // nothing is playing on this screen; heard from the beep
    hw_.audio.beep(880, 120);
    dirty_ = true;
}

// How far back the conversation is scrolled: 0 shows the newest messages, and
// each step shows one older. It stops at the oldest.
size_t Screens::maxScroll() const {
    const size_t count = storage_.messages.messages(currentNumber_).size();
    return count > kBubblesShown ? count - kBubblesShown : 0;
}

void Screens::scrollConversation(int step) {
    const size_t most = maxScroll();
    if (step > 0) scroll_ = scroll_ + 1 > most ? most : scroll_ + 1;
    if (step < 0) scroll_ = scroll_ > 0 ? scroll_ - 1 : 0;
    dirty_ = true;
}

// Opening a contact starts with their oldest unheard message at the top, so
// nothing unheard is off the screen. With nothing unheard, the newest messages.
void Screens::openContact() {
    if (current() == nullptr) return;
    stopPlaying();
    scroll_ = 0;
    const auto messages = storage_.messages.messages(currentNumber_);  // oldest first
    for (size_t i = 0; i < messages.size(); ++i) {
        if (messages[i].status != StoredMessage::Status::Unread) continue;
        const size_t fromEnd = messages.size() - i;  // 1 for the newest
        scroll_ = fromEnd > kBubblesShown ? fromEnd - kBubblesShown : 0;
        break;
    }
    show(Screen::Contact);
}



// ---------------------------------------------------------------------------
// Recording and review
// ---------------------------------------------------------------------------

void Screens::startRecording() {
    if (current() == nullptr) return;
    stopPlaying();
    hw_.files.makeDir(paths::kWorkDir);
    if (!hw_.audio.startRecording(paths::kRecording)) {
        hw_.log.warning("Couldn't start recording");
        return;
    }
    recordingStarted_ = hw_.clock.millisSinceBoot();
    recordedMs_ = 0;
    show(Screen::Recording);
}

void Screens::stopRecording() {
    recordedMs_ = hw_.audio.stopRecording();
    if (recordedMs_ < kShortestRecordingMs) {
        // An accidental tap, or the recording failed. Not worth keeping or binning.
        hw_.log.info("Recording too short (" + std::to_string(recordedMs_) + " ms), thrown away");
        hw_.files.removeFile(paths::kRecording);
        goToContact();
        return;
    }
    show(Screen::Review);
}

void Screens::handleRecording(const InputEvent& event) {
    if (event.type == InputEvent::Type::ButtonPress || event.type == InputEvent::Type::Tap) stopRecording();
}

void Screens::handleReview(const InputEvent& event) {
    enum class Action { None, Listen, Send, Delete } action = Action::None;
    if (event.type == InputEvent::Type::ButtonPress) {
        if (event.button == Button::Left) action = Action::Listen;
        if (event.button == Button::Middle) action = Action::Send;
        if (event.button == Button::Right) action = Action::Delete;
    } else if (event.type == InputEvent::Type::Tap) {
        if (event.y >= kReviewActionsTop) {
            const Action byThird[3] = {Action::Listen, Action::Send, Action::Delete};
            action = byThird[third(event.x)];
        }
    }

    switch (action) {
        case Action::None:
            break;
        case Action::Listen:
            if (playing_ == Playing::Recording) {
                stopPlaying();
            } else {
                playRecording();
            }
            break;
        case Action::Send:
            sendRecording();
            break;
        case Action::Delete:
            stopPlaying();
            show(Screen::ConfirmDelete);
            break;
    }
}

void Screens::sendRecording() {
    stopPlaying();
    if (storage_.queueRecording(currentNumber_, paths::kRecording, recordedMs_, unixNow()) == 0) {
        // Stay on review so the recording isn't lost. Shouldn't happen unless the card is full or broken.
        hw_.log.error("Couldn't save the recording to the outbox");
        return;
    }
    hw_.log.info("Recording saved to the outbox");
    goToContact();
}

void Screens::binRecording() {
    if (storage_.binRecording(currentNumber_, paths::kRecording, unixNow()).empty()) {
        hw_.log.error("Couldn't move the recording to the bin");
        hw_.files.removeFile(paths::kRecording);
    }
}

void Screens::handleConfirm(const InputEvent& event) {
    bool yes = false;
    bool no = false;
    if (event.type == InputEvent::Type::ButtonPress) {
        yes = event.button == Button::Right;
        no = !yes;
    } else if (event.type == InputEvent::Type::Tap && event.y >= kConfirmAnswersTop) {
        yes = event.x >= kWidth / 2;
        no = !yes;
    }

    if (no) {
        show(Screen::Review);
    } else if (yes) {
        binRecording();
        goToContact();
    }
}




// ---------------------------------------------------------------------------
// Playing
// ---------------------------------------------------------------------------

void Screens::playMessage(uint32_t contact, const StoredMessage& message) {
    hw_.audio.setVolume(storage_.settings.voiceVolume());
    if (!hw_.audio.play(storage_.messages.audioPath(contact, message))) {
        hw_.log.warning("Couldn't play message " + std::to_string(message.id));
        return;
    }
    playing_ = Playing::Message;
    playingContact_ = contact;
    playingMessage_ = message.id;
    dirty_ = true;
}

void Screens::playRecording() {
    hw_.audio.setVolume(storage_.settings.voiceVolume());
    if (!hw_.audio.play(paths::kRecording)) {
        hw_.log.warning("Couldn't play the recording back");
        return;
    }
    playing_ = Playing::Recording;
    dirty_ = true;
}

void Screens::stopPlaying() {
    if (playing_ == Playing::Nothing) return;
    // Cleared first, so checkPlaybackEnded doesn't take this for playing to the end.
    playing_ = Playing::Nothing;
    hw_.audio.stopPlayback();
    dirty_ = true;
}

void Screens::checkPlaybackEnded() {
    if (playing_ == Playing::Nothing || hw_.audio.isPlaying()) return;

    // It finished by itself, so it was heard to the end.
    const Playing was = playing_;
    playing_ = Playing::Nothing;
    lastActivity_ = hw_.clock.millisSinceBoot();
    dirty_ = true;
    if (was != Playing::Message) return;

    StoredMessage message;
    if (storage_.messages.find(playingContact_, playingMessage_, message) &&
        message.direction == StoredMessage::Direction::Received &&
        message.status == StoredMessage::Status::Unread) {
        storage_.markHeard(playingContact_, playingMessage_);  // also queues the 👀 in Telegram
        hw_.log.info("Message " + std::to_string(playingMessage_) + " heard");
        reloadContacts();
    }
}

// ---------------------------------------------------------------------------
// Alert sounds
// ---------------------------------------------------------------------------

void Screens::queueSound(Sound sound) {
    if (sound == Sound::NewMessage) newMessageSound_ = true;
    if (sound == Sound::LowBattery) lowBatterySound_ = true;
}

// Message ids per contact only go up and are never reused, so anything received
// with a higher id than last time is new.
void Screens::noteArrivals(uint32_t contact, const std::vector<StoredMessage>& messages) {
    uint32_t newest = 0;
    for (const auto& m : messages) {
        if (m.direction == StoredMessage::Direction::Received && m.id > newest) newest = m.id;
    }
    const auto known = newestReceived_.find(contact);
    const uint32_t before = known == newestReceived_.end() ? 0 : known->second;
    if (arrivalsKnown_ && newest > before && !isQuietHours(storage_.settings, hw_.clock)) {
        hw_.log.info("New message from contact " + std::to_string(contact) + ": chime");
        newMessageSound_ = true;
        arrivalWake_ = true;
    }
    newestReceived_[contact] = std::max(before, newest);
}

void Screens::playWaitingSounds(uint64_t now) {
    if (!newMessageSound_ && !lowBatterySound_) return;
    if (isQuietHours(storage_.settings, hw_.clock)) {
        // Quiet hours started while it waited. A chime is dropped; the low
        // battery sound waits for them to end (requirements section 5).
        newMessageSound_ = false;
        return;
    }
    const bool busy = playing_ != Playing::Nothing || hw_.audio.isPlaying() || hw_.audio.isRecording() ||
                      screen_ == Screen::Recording;
    if (busy) return;
    if (soundPlayed_ && now - lastSoundAt_ < kSoundGapMs) return;

    const Sound sound = lowBatterySound_ ? Sound::LowBattery : Sound::NewMessage;
    (sound == Sound::LowBattery ? lowBatterySound_ : newMessageSound_) = false;
    const uint8_t volume = storage_.settings.alertVolume();
    if (volume == 0) return;  // an admin has turned alerts off
    hw_.audio.playSound(sound, volume);
    soundPlayed_ = true;
    lastSoundAt_ = now;
}

// ---------------------------------------------------------------------------
// LEDs
// ---------------------------------------------------------------------------

void Screens::updateLeds(uint64_t now) {
    // Rough: recording shows the voice level as a green bar, unread messages make
    // the LEDs pulse blue, and otherwise they're off. Patterns are decided on the
    // device (ticket 2.5); this just makes the desktop window show something.
    uint8_t mode = 0;
    uint8_t value = 0;
    if (quiet_) {
        // Off in quiet hours (requirements section 5).
    } else if (screen_ == Screen::Recording) {
        mode = 1;
        value = static_cast<uint8_t>((hw_.audio.inputLevel() * hw_.leds.count() + 50) / 100);
    } else if (anyUnread_) {
        mode = 2;
        const uint32_t phase = static_cast<uint32_t>(now % 2000);  // two seconds up and down
        const uint32_t up = phase < 1000 ? phase : 2000 - phase;
        value = static_cast<uint8_t>(20 + up * 180 / 1000);
    }
    if (mode == ledMode_ && value == ledValue_) return;
    ledMode_ = mode;
    ledValue_ = value;

    if (mode == 1) {
        for (uint8_t i = 0; i < hw_.leds.count(); ++i) {
            hw_.leds.setPixel(i, i < value ? Colour{0, 200, 60} : Colour{0, 0, 0});
        }
    } else if (mode == 2) {
        hw_.leds.setAll(Colour{0, static_cast<uint8_t>(value / 3), value});
    } else {
        hw_.leds.setAll(Colour{0, 0, 0});
    }
    hw_.leds.show();
}

}  // namespace fvb
