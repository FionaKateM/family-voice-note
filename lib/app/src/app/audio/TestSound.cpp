#include "app/audio/TestSound.h"

#include <cmath>

namespace fvb {
namespace audio {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kLowHz = 200.0f;
constexpr float kHighHz = 5000.0f;
// Its loudness (RMS) before levelling: about the same as a levelled voice, so
// levelling barely has to move. -16 dB of full scale.
constexpr float kRms = 0.158f * 32767.0f;
constexpr uint32_t kFadeMs = 250;

}  // namespace

TestSound::TestSound(uint32_t sampleRate, uint32_t seconds) {
    total_ = static_cast<size_t>(sampleRate) * seconds;
    fade_ = static_cast<size_t>(sampleRate) * kFadeMs / 1000;
    const float dt = 1.0f / sampleRate;
    const float hpRc = 1.0f / (2 * kPi * kLowHz);
    hpA_ = hpRc / (hpRc + dt);
    const float lpRc = 1.0f / (2 * kPi * kHighHz);
    lpA_ = dt / (lpRc + dt);

    // Measure a second of it to set its loudness, then start again so every
    // play is the same.
    const uint32_t seed = seed_;
    double sum = 0;
    const size_t n = sampleRate;
    for (size_t i = 0; i < n; ++i) {
        const float v = next();
        sum += static_cast<double>(v) * v;
    }
    const float rms = static_cast<float>(std::sqrt(sum / n));
    scale_ = rms > 0 ? kRms / rms : 0.0f;
    seed_ = seed;
    b0_ = b1_ = b2_ = 0;
    hpIn1_ = hpOut1_ = hpIn2_ = hpOut2_ = lpOut_ = 0;
}

float TestSound::next() {
    // White noise from a simple number sequence, -1 to 1.
    seed_ = seed_ * 1664525u + 1013904223u;
    const float white = static_cast<float>(static_cast<int32_t>(seed_)) / 2147483648.0f;
    // Pink: Paul Kellet's three-stage filter.
    b0_ = 0.99765f * b0_ + white * 0.0990460f;
    b1_ = 0.96300f * b1_ + white * 0.2965164f;
    b2_ = 0.57000f * b2_ + white * 1.0526913f;
    float v = b0_ + b1_ + b2_ + white * 0.1848f;
    // Cut the bass twice (steeper), and the very top once.
    float out = hpA_ * (hpOut1_ + v - hpIn1_);
    hpIn1_ = v;
    hpOut1_ = out;
    v = out;
    out = hpA_ * (hpOut2_ + v - hpIn2_);
    hpIn2_ = v;
    hpOut2_ = out;
    lpOut_ += lpA_ * (out - lpOut_);
    return lpOut_;
}

size_t TestSound::fill(int16_t* out, size_t count) {
    size_t written = 0;
    while (written < count && position_ < total_) {
        float v = next() * scale_;
        float envelope = 1.0f;
        if (position_ < fade_) envelope = static_cast<float>(position_) / fade_;
        const size_t left = total_ - position_;
        if (left < fade_) envelope = static_cast<float>(left) / fade_;
        v *= envelope;
        if (v > 32767.0f) v = 32767.0f;
        if (v < -32767.0f) v = -32767.0f;
        out[written++] = static_cast<int16_t>(v);
        ++position_;
    }
    return written;
}

}  // namespace audio
}  // namespace fvb
