#pragma once

#include <cstdint>

// Where things are on the rough screens, shared by the drawing code and the code
// that works out what a tap hit. Only used inside app/screens.

namespace fvb {
namespace layout {

constexpr int16_t kWidth = 320;
constexpr int16_t kHeight = 240;

// The three buttons sit under the screen. Icons showing what each one does are
// drawn just above it, centred on these. On the contact, recording, review and
// confirm screens they're big filled circles, the same size and place on each.
constexpr int16_t kButtonX[3] = {53, 160, 267};
constexpr int16_t kButtonHintY = 206;
constexpr int16_t kControlRadius = 24;      // the left and right ones
constexpr int16_t kMainControlRadius = 28;  // the middle one: record, stop, send
// On the contacts list the arrows and the open ring can be tapped too, as well
// as pressing the button under them.
constexpr int16_t kHintTapRadius = 26;

// Home
constexpr int16_t kPhotoX = 160;
constexpr int16_t kPhotoY = 100;
// 78 rather than 82 since ticket 2.10, so the unread glow round it doesn't
// reach the top edge of the screen. Keep kPhotoDecodeRadius in the Core2
// display code the same, so the photo is drawn at its own size.
constexpr int16_t kPhotoRadius = 78;
// The name sits in the bottom row, between the two arrows.
constexpr int16_t kListNameWidth = 160;
// The previous and next contacts, smaller, either side of the current one and
// half off the screen, so the child can see the list carries on and where
// swiping goes. Tapping one moves to it.
constexpr int16_t kSidePhotoRadius = 40;
constexpr int16_t kSidePhotoLeftX = 8;
constexpr int16_t kSidePhotoRightX = 312;
constexpr int16_t kSideStep = kSidePhotoRightX - kPhotoX;  // how far one place along the list is

// A contact's screen, laid out like a chat. A bar along the top: back arrow
// on the left, their name and a small photo on the right. Under it, voice
// notes as bubbles: theirs on the left, the child's on the right, oldest at
// the top. Up and down arrows at the bottom scroll, either side of record.
constexpr int16_t kTopIconsBottom = 48;   // the bar, and the tap areas in it
constexpr int16_t kBackIconRight = 44;
constexpr int16_t kBarPhotoX = 292;
constexpr int16_t kBarPhotoY = 24;
constexpr int16_t kBarPhotoRadius = 18;
constexpr int16_t kBubblesTop = 54;
constexpr int16_t kBubbleHeight = 36;
constexpr int16_t kBubbleGap = 6;
constexpr int16_t kBubbleMargin = 8;
constexpr int16_t kBubbleMinWidth = 120;
constexpr int16_t kBubbleMaxWidth = 230;
constexpr uint32_t kBubbleFullWidthMs = 60000;  // a minute or longer gets the widest bubble

// Review: the bottom strip is split into three, one per button.
constexpr int16_t kReviewActionsTop = 170;

// Confirm: bottom half, left is no, right is yes.
constexpr int16_t kConfirmAnswersTop = 140;


inline bool insideCircle(int16_t x, int16_t y, int16_t cx, int16_t cy, int16_t r) {
    const int32_t dx = x - cx;
    const int32_t dy = y - cy;
    return dx * dx + dy * dy <= static_cast<int32_t>(r) * r;
}

}  // namespace layout
}  // namespace fvb
