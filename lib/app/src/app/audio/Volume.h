#pragma once

// Volume rules and the hearing safety cap (ticket 2.6). Everything that sets a
// volume goes through here: /volume, /alertvolume, the /settings menu, the
// Volume screen on the box, and the speaker code on the Core2 and the laptop.
//
// How loud the speaker gets is two numbers multiplied together:
//
//   the main volume   the hearing safety cap. Set once at start-up from
//                     kHearingSafetyCapDb and never changed. Every sound goes
//                     through it, whatever the settings.
//   a channel volume  voice notes (and the Volume screen's beep) on one, at the
//                     voice volume; chimes and the low battery sound on
//                     another, at the alert volume.
//
// On the Core2 (M5Unified) the sound's size goes with the square of each, so
// 50% is about 12 dB quieter than 100%, which sounds roughly half as loud. The
// laptop build uses the same curve so it behaves like a box.

#include <cstdint>

namespace fvb {
namespace volume {

// ===========================================================================
// THE HEARING SAFETY CAP
//
// How far below the speaker's full output the box ever goes, in decibels (0 is
// the speaker flat out; it can't go above 0). This is the only place it's set.
//
// To change it after measuring: play the test sound (see the hardware check,
// src/core2_check.cpp), read the loudness at 0.5 m, and take the difference
// from the target off this number. For example, if it measures 88 dBA and the
// target is 83 dBA, take 5 off (0 becomes -5). Then install the firmware again.
//
// Target: no more than 80 to 85 dBA at 0.5 m (requirements section 4).
// Measured 29 Nov 2026 on the first Core2 (v1.0), with a phone app: 68 dBA at
// -6 dB and 71.8 dBA at 0 dB. So even flat out the speaker is under the target,
// and the cap is 0. (Less than the 6 dB more expected: the speaker is near its
// limit.) Measure each new box: if one is over 85 dBA, lower this.
constexpr int kHearingSafetyCapDb = 0;
// ===========================================================================

// Voice volume: what the child hears voice notes at. 10% to 100% in steps of
// 10, so it can't be turned down to silent by mistake.
constexpr uint8_t kMinVoice = 10;
constexpr uint8_t kMaxVoice = 100;
constexpr uint8_t kVoiceStep = 10;
constexpr uint8_t kDefaultVoice = 70;

// Alert volume: chimes and the low battery sound. 0% to 100%; 0 means none.
// Only admins can change it.
constexpr uint8_t kMaxAlert = 100;
constexpr uint8_t kDefaultAlert = 50;

// True if an admin may set the voice volume to this (10 to 100). Values in
// between steps are allowed here and rounded by voice() when saved.
bool isAllowedVoice(int percent);
bool isAllowedAlert(int percent);

// The voice volume to actually use for a value: rounded to the nearest step
// (75 becomes 80) and kept between 10 and 100, so whatever is stored, the
// child never gets silence or more than 100%.
uint8_t voice(int percent);

// The alert volume to use for a value: kept between 0 and 100.
uint8_t alert(int percent);

// One step up (+1) or down (-1) from the current voice volume, for the
// Volume screen. Stops at 10 and 100.
uint8_t stepVoice(int current, int steps);

// The speaker's main volume for a cap in decibels, 0 to 255 (M5Unified's
// scale). Anything above 0 dB is treated as 0 dB.
uint8_t mainVolumeFor(int capDb);

// The main volume the box uses: mainVolumeFor(kHearingSafetyCapDb).
uint8_t mainVolume();

// A channel volume (0 to 255) for a percentage (0 to 100, more is 100).
uint8_t channelVolume(int percent);

// How big the sound that comes out is, compared with the speaker flat out
// (1.0), for a main volume and a channel volume. This is the Core2's maths;
// the laptop build multiplies its samples by it.
float outputScale(uint8_t mainVolume, uint8_t channelVolume);

// outputScale for a percentage at the box's cap. Never more than the cap
// allows, whatever percent is.
float outputScaleFor(int percent);

// The cap as a size of sound (outputScaleFor(100)).
float capScale();

}  // namespace volume
}  // namespace fvb
