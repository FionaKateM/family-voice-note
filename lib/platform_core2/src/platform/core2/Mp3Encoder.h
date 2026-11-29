#pragma once

// A thin wrapper round the Shine MP3 encoder (lib/shine). Kept apart from the
// Arduino headers because Shine's names (MONO, STEREO, NONE) are very common.

#include <cstdint>

namespace fvb {

class Mp3Encoder {
public:
    ~Mp3Encoder() { end(); }

    // Mono at the given sample rate and bit rate. False if Shine can't do that
    // combination, or there isn't enough memory.
    bool begin(int sampleRate, int kbps);
    void end();

    // How many samples encode() takes each time (576 at 16 kHz).
    int samplesPerPass() const { return samplesPerPass_; }

    // Encodes exactly samplesPerPass() samples. Returns the MP3 bytes made
    // (often none, sometimes several frames' worth), valid until the next call.
    const uint8_t* encode(int16_t* samples, int& bytes);
    // The last bytes, once recording has stopped.
    const uint8_t* flush(int& bytes);

private:
    void* shine_ = nullptr;
    int samplesPerPass_ = 0;
};

}  // namespace fvb
