#include "app/audio/Volume.h"

#include <cmath>

namespace fvb {
namespace volume {

bool isAllowedVoice(int percent) { return percent >= kMinVoice && percent <= kMaxVoice; }

bool isAllowedAlert(int percent) { return percent >= 0 && percent <= kMaxAlert; }

uint8_t voice(int percent) {
    if (percent < kMinVoice) return kMinVoice;
    if (percent > kMaxVoice) return kMaxVoice;
    const int rounded = (percent + kVoiceStep / 2) / kVoiceStep * kVoiceStep;
    return static_cast<uint8_t>(rounded > kMaxVoice ? kMaxVoice : rounded);
}

uint8_t alert(int percent) {
    if (percent < 0) return 0;
    if (percent > kMaxAlert) return kMaxAlert;
    return static_cast<uint8_t>(percent);
}

uint8_t stepVoice(int current, int steps) { return voice(voice(current) + steps * kVoiceStep); }

// The sound's size goes with the square of the main volume, so a change of
// capDb decibels is a factor of 10^(capDb / 40) on the main volume.
uint8_t mainVolumeFor(int capDb) {
    if (capDb >= 0) return 255;
    const long v = std::lround(255.0 * std::pow(10.0, capDb / 40.0));
    return static_cast<uint8_t>(v < 0 ? 0 : v);
}

uint8_t mainVolume() { return mainVolumeFor(kHearingSafetyCapDb); }

uint8_t channelVolume(int percent) {
    if (percent <= 0) return 0;
    if (percent >= 100) return 255;
    return static_cast<uint8_t>(percent * 255 / 100);
}

float outputScale(uint8_t main, uint8_t channel) {
    const float m = main / 255.0f;
    const float c = channel / 255.0f;
    return m * m * c * c;
}

float outputScaleFor(int percent) { return outputScale(mainVolume(), channelVolume(percent)); }

float capScale() { return outputScaleFor(100); }

}  // namespace volume
}  // namespace fvb
