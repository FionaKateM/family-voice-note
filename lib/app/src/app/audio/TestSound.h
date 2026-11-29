#pragma once

// The loud test sound for measuring the hearing safety cap (ticket 2.6).
//
// A steady hiss (pink noise) kept to the range of a speaking voice, roughly
// 200 Hz to 5 kHz. Pink noise is what sound meters are usually checked with,
// and keeping it to the voice's range means the small speaker plays all of it
// and the reading isn't flattered by bass the speaker can't make.
//
// It's played like a voice note: on the voice channel, through levelling, at
// 100% voice volume. So it measures exactly how loud the loudest voice note
// can be, steadily, under the cap. (Speech jumps around: individual words can
// be a few dB louder for a moment, which a phone meter on "slow" smooths out.)
//
// It fades in and out over a quarter of a second, so it doesn't start or stop
// with a bang.

#include <cstddef>
#include <cstdint>

namespace fvb {
namespace audio {

constexpr uint32_t kTestSoundSeconds = 10;

class TestSound {
public:
    TestSound(uint32_t sampleRate, uint32_t seconds = kTestSoundSeconds);

    // Fills up to `count` samples and returns how many it wrote: 0 once it's
    // finished.
    size_t fill(int16_t* out, size_t count);

    size_t totalSamples() const { return total_; }

private:
    float next();  // one sample of band-limited pink noise, before scaling

    size_t total_;
    size_t position_ = 0;
    size_t fade_;
    float scale_ = 1.0f;

    // White noise
    uint32_t seed_ = 22222;
    // Pink noise filter
    float b0_ = 0, b1_ = 0, b2_ = 0;
    // Two high-pass and one low-pass, to keep it to the voice's range
    float hpA_ = 0, hpIn1_ = 0, hpOut1_ = 0, hpIn2_ = 0, hpOut2_ = 0;
    float lpA_ = 0, lpOut_ = 0;
};

}  // namespace audio
}  // namespace fvb
