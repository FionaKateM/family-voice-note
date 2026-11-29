#include "app/audio/Leveller.h"

#include <cmath>

namespace fvb {
namespace audio {

namespace {

constexpr float kFullScale = 32767.0f;
constexpr uint32_t kBlockMs = 10;
// Pauses more than 20 dB quieter than the voice so far don't count.
constexpr float kRelativeGate = 0.01f;  // in power
// After the limiter turns the sound down, it comes back up at most this much
// per 10 ms (0.5 dB), so the change can't be heard as a jump.
constexpr float kReleaseDbPerBlock = 0.5f;
// For the first second of voice, the estimate is the plain average so far.
constexpr uint32_t kSettleMs = 1000;

float dbToMultiple(float db) { return std::pow(10.0f, db / 20.0f); }

// Rounded to the nearest whole sample, and never past full scale.
inline int16_t scaled(int16_t sample, float gain) {
    float v = sample * gain;
    v += v >= 0.0f ? 0.5f : -0.5f;
    if (v > 32767.0f) return 32767;
    if (v < -32767.0f) return -32767;
    return static_cast<int16_t>(v);
}

}  // namespace

LevellerSettings voiceNoteLevelling() {
    LevellerSettings s;
    s.target = dbToMultiple(-16.0f);   // speech peaks then land just under the ceiling
    s.maxBoost = dbToMultiple(18.0f);  // x8: a phone held well away
    s.maxCut = dbToMultiple(-12.0f);   // x0.25: someone shouting into it
    s.gate = dbToMultiple(-45.0f);
    s.ceiling = dbToMultiple(-1.0f);
    s.riseMs = 300.0f;
    s.fallMs = 2000.0f;
    return s;
}

LevellerSettings recordingLevelling() {
    LevellerSettings s;
    s.target = dbToMultiple(-18.0f);
    s.maxBoost = dbToMultiple(12.0f);  // x4: across the room
    s.maxCut = dbToMultiple(-6.0f);    // x0.5: right up to the mic
    s.gate = dbToMultiple(-45.0f);
    s.ceiling = dbToMultiple(-1.0f);
    s.riseMs = 300.0f;
    s.fallMs = 3000.0f;
    return s;
}

Leveller::Leveller(uint32_t sampleRate, const LevellerSettings& settings) : s_(settings) {
    blockSize_ = sampleRate * kBlockMs / 1000;
    if (blockSize_ == 0) blockSize_ = 1;
    riseCoef_ = 1.0f - std::exp(-static_cast<float>(kBlockMs) / s_.riseMs);
    fallCoef_ = 1.0f - std::exp(-static_cast<float>(kBlockMs) / s_.fallMs);
    releaseStep_ = dbToMultiple(kReleaseDbPerBlock);
    settleBlocks_ = kSettleMs / kBlockMs;
    loudness_ = s_.target * s_.target;  // so it starts at no change
}

void Leveller::process(int16_t* samples, size_t count) {
    while (count > 0) {
        const size_t n = count < blockSize_ ? count : blockSize_;
        processBlock(samples, n);
        samples += n;
        count -= n;
    }
}

void Leveller::processBlock(int16_t* samples, size_t count) {
    // 1. How loud this block is, and its loudest sample.
    uint64_t sumSquares = 0;
    int32_t peak = 0;
    for (size_t i = 0; i < count; ++i) {
        const int32_t v = samples[i];
        sumSquares += static_cast<uint64_t>(v * v);
        const int32_t a = v < 0 ? -v : v;
        if (a > peak) peak = a;
    }
    const float power = static_cast<float>(sumSquares) / count / (kFullScale * kFullScale);

    // 2 and 3. Follow the voice's loudness, ignoring silence and pauses. Until
    // it has settled, the estimate is only a guess, so nothing is taken for a
    // pause just for being much quieter than it (or a very quiet voice would
    // never be heard as a voice at all).
    const bool settling = voiceBlocks_ < settleBlocks_;
    const bool isPause = !settling && power < loudness_ * kRelativeGate;
    if (power > s_.gate * s_.gate && !isPause) {
        ++voiceBlocks_;
        if (settling) {
            // The average of all the voice so far: right after the first few
            // words, however loud or quiet they are.
            loudness_ += (power - loudness_) / static_cast<float>(voiceBlocks_);
        } else {
            loudness_ += (power > loudness_ ? riseCoef_ : fallCoef_) * (power - loudness_);
        }
        float g = s_.target / std::sqrt(loudness_);
        if (g > s_.maxBoost) g = s_.maxBoost;
        if (g < s_.maxCut) g = s_.maxCut;
        wanted_ = g;
    }

    // 4. The limiter. This block's loudest sample decides the most it can be
    // turned up. Down happens at once; back up, gently.
    float g = wanted_;
    if (peak > 0) {
        const float most = s_.ceiling * kFullScale / static_cast<float>(peak);
        if (g > most) g = most;
    }
    const float from = applied_;
    float to = g;
    if (to > from * releaseStep_) to = from * releaseStep_;

    if (to <= from) {
        // Going down (or staying): the whole block at the new, lower gain.
        for (size_t i = 0; i < count; ++i) samples[i] = scaled(samples[i], to);
    } else {
        // Going up: a smooth slope across the block, never above `to`, which
        // is within the limit for every sample in it.
        const float step = (to - from) / count;
        float gi = from;
        for (size_t i = 0; i < count; ++i) {
            gi += step;
            samples[i] = scaled(samples[i], gi);
        }
    }
    applied_ = to;
}

}  // namespace audio
}  // namespace fvb
