#include "platform/core2/Mp3Encoder.h"

extern "C" {
#include "layer3.h"
}

namespace fvb {

bool Mp3Encoder::begin(int sampleRate, int kbps) {
    end();
    if (shine_check_config(sampleRate, kbps) < 0) return false;
    shine_config_t config;
    shine_set_config_mpeg_defaults(&config.mpeg);
    config.wave.channels = PCM_MONO;
    config.wave.samplerate = sampleRate;
    config.mpeg.mode = MONO;
    config.mpeg.bitr = kbps;
    shine_t s = shine_initialise(&config);
    if (s == nullptr) return false;
    shine_ = s;
    samplesPerPass_ = shine_samples_per_pass(s);
    return true;
}

void Mp3Encoder::end() {
    if (shine_ != nullptr) shine_close(static_cast<shine_t>(shine_));
    shine_ = nullptr;
    samplesPerPass_ = 0;
}

const uint8_t* Mp3Encoder::encode(int16_t* samples, int& bytes) {
    bytes = 0;
    if (shine_ == nullptr) return nullptr;
    return shine_encode_buffer_interleaved(static_cast<shine_t>(shine_), samples, &bytes);
}

const uint8_t* Mp3Encoder::flush(int& bytes) {
    bytes = 0;
    if (shine_ == nullptr) return nullptr;
    return shine_flush(static_cast<shine_t>(shine_), &bytes);
}

}  // namespace fvb
