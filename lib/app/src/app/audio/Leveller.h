#pragma once

// Levelling (ticket 2.6): evens out quiet and loud voices so they come out at
// roughly the same loudness, with a limiter so nothing clips.
//
// It works on the sound as it plays (or as it's recorded), 10 ms at a time:
//
//   1. Measure how loud each 10 ms is (its average power).
//   2. Keep a running estimate of how loud the voice is. It follows a louder
//      voice quickly (in about a third of a second) and a quieter one slowly
//      (a couple of seconds), so it doesn't pump up the gaps between words.
//      Silence, and pauses much quieter than the voice, don't count.
//   3. Turn the sound up or down towards the target loudness, within limits
//      (a whisper isn't turned into a shout, background hiss isn't made huge).
//   4. Limit: each 10 ms is checked before it's played, and turned down
//      straight away if its loudest moment would go over the ceiling. It comes
//      back up gently afterwards. So the result never clips.
//
// It doesn't know how loud the whole voice note is before it starts (that
// would mean decoding it twice), so for the first second of voice it uses the
// plain average of everything heard so far, which is about right after the
// first few words. The limiter covers the moment before that.
//
// Cost: a few multiplications per sample, well under 1% of a processor core.

#include <cstddef>
#include <cstdint>

namespace fvb {
namespace audio {

struct LevellerSettings {
    float target;     // the voice's loudness to aim for (RMS), as a fraction of full scale
    float maxBoost;   // the most it turns sound up, as a multiple (8 is +18 dB)
    float maxCut;     // the most it turns sound down, as a multiple (0.25 is -12 dB)
    float gate;       // 10 ms quieter than this (RMS) is silence: it doesn't count
    float ceiling;    // the limiter: no sample goes above this fraction of full scale
    float riseMs;     // how quickly the estimate follows a louder voice
    float fallMs;     // how quickly it follows a quieter one
};

// Voice notes from family: anything from a phone held far away to one held
// right up to someone's mouth.
LevellerSettings voiceNoteLevelling();

// The child's own recordings, from the box's mic: gentler, so a voice close to
// the mic is turned down a little and one across the room is turned up a
// little, without making room noise loud.
LevellerSettings recordingLevelling();

class Leveller {
public:
    Leveller(uint32_t sampleRate, const LevellerSettings& settings);

    // Levels the samples in place (mono, 16-bit).
    void process(int16_t* samples, size_t count);

    // The multiple applied to the last samples (1.0 is no change). For tests
    // and the log.
    float gain() const { return applied_; }

private:
    void processBlock(int16_t* samples, size_t count);

    LevellerSettings s_;
    size_t blockSize_;
    float riseCoef_;
    float fallCoef_;
    float releaseStep_;    // how much the gain may rise per block
    uint32_t settleBlocks_;  // blocks of voice averaged at the start (a second)

    float loudness_;       // running estimate of the voice's power (RMS squared)
    uint32_t voiceBlocks_ = 0;
    float wanted_ = 1.0f;  // the gain levelling wants
    float applied_ = 1.0f; // the gain used for the last block
};

}  // namespace audio
}  // namespace fvb
