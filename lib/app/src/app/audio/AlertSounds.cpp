#include "app/audio/AlertSounds.h"

#include <cmath>

namespace fvb {
namespace audio {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPeak = 0.7 * 32767;

struct Note {
    double hz;
    uint32_t startMs;
    uint32_t lengthMs;
    double fadeMs;  // how quickly it dies away: smaller is shorter
};

// A bell-ish note: the main pitch plus a little of the two above it, a 5 ms
// rise (no click at the start), then dying away, with a short fade at the end
// so it doesn't stop with a click either.
void addNote(std::vector<double>& out, const Note& note, uint32_t rate) {
    const size_t start = static_cast<size_t>(note.startMs) * rate / 1000;
    const size_t length = static_cast<size_t>(note.lengthMs) * rate / 1000;
    const size_t rise = rate * 5 / 1000;
    const size_t tail = rate * 20 / 1000;
    if (out.size() < start + length) out.resize(start + length, 0.0);
    for (size_t i = 0; i < length; ++i) {
        const double t = static_cast<double>(i) / rate;
        double envelope = std::exp(-t * 1000.0 / note.fadeMs);
        if (i < rise) envelope *= static_cast<double>(i) / rise;
        if (i + tail > length) envelope *= static_cast<double>(length - i) / tail;
        const double w = 2 * kPi * note.hz * t;
        const double tone = std::sin(w) + 0.3 * std::sin(2 * w) + 0.1 * std::sin(3 * w);
        out[start + i] += envelope * tone;
    }
}

std::vector<Note> notesFor(Sound sound) {
    switch (sound) {
        case Sound::NewMessage:
            // A5 then E6, the second starting while the first is still ringing.
            return {{880.0, 0, 380, 140.0}, {1318.5, 160, 480, 170.0}};
        case Sound::LowBattery:
            // C6, A5, F5: going down, a little slower.
            return {{1046.5, 0, 260, 110.0}, {880.0, 220, 260, 110.0}, {698.5, 440, 420, 150.0}};
    }
    return {};
}

}  // namespace

std::vector<int16_t> makeAlertSound(Sound sound, uint32_t sampleRate) {
    std::vector<double> mixed;
    for (const Note& note : notesFor(sound)) addNote(mixed, note, sampleRate);

    double loudest = 0.0;
    for (double v : mixed) loudest = std::fmax(loudest, std::fabs(v));
    std::vector<int16_t> samples(mixed.size(), 0);
    if (loudest <= 0.0) return samples;
    const double scale = kPeak / loudest;
    for (size_t i = 0; i < mixed.size(); ++i) samples[i] = static_cast<int16_t>(std::lround(mixed[i] * scale));
    return samples;
}

}  // namespace audio
}  // namespace fvb
