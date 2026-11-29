#pragma once

// The box's alert sounds, made in code rather than kept as files, so there's
// nothing extra to put on the SD card and they sound the same on every box.
//
// New message: two notes going up, like a doorbell the right way round.
// Low battery: three notes going down, so it can't be mistaken for a message.
//
// The notes are between 700 Hz and 1.6 kHz, where the Core2's small speaker is
// loudest and clearest. Each note starts quickly and dies away, like a bell.

#include <cstdint>
#include <vector>

#include "hal/Audio.h"

namespace fvb {
namespace audio {

// Mono 16-bit samples at the given rate. The loudest sample is about 70% of
// full scale, leaving room for the speaker's volume to do the rest.
std::vector<int16_t> makeAlertSound(Sound sound, uint32_t sampleRate);

}  // namespace audio
}  // namespace fvb
