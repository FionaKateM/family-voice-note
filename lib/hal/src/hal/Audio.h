#pragma once

#include <cstdint>
#include <string>

namespace fvb {

// Short alert sounds, made in code (see app/audio/AlertSounds.h).
enum class Sound : uint8_t {
    NewMessage,  // a voice note has arrived
    LowBattery,  // 20%, 10% and 5%
};

// Speaker and microphone.
// Paths are on the SD card (see FileStorage), e.g. "/contacts/1/in/0005.ogg".
class Audio {
public:
    virtual ~Audio() = default;

    // Playback. Returns false if the file can't be played.
    virtual bool play(const std::string& path) = 0;
    virtual void stopPlayback() = 0;
    virtual bool isPlaying() const = 0;

    // Voice note volume (and the volume screen's beep), 0 to 100. Takes effect
    // from the next play. The hearing safety cap is applied below this,
    // whatever the value.
    virtual void setVolume(uint8_t percent) = 0;

    // Plays an alert sound at its own volume (the admin's alert volume, 0 to
    // 100), kept separate from the voice volume: neither changes the other. 0
    // plays nothing. Does nothing while recording. Displays without a speaker
    // (tests) can ignore it.
    virtual void playSound(Sound sound, uint8_t volumePercent) {
        (void)sound;
        (void)volumePercent;
    }

    // A short beep at the current volume, so a volume change can be heard.
    // Displays without a speaker (tests) can ignore it.
    virtual void beep(uint16_t hz, uint32_t ms) {
        (void)hz;
        (void)ms;
    }

    // Recording to an MP3 file. Returns false if recording can't start.
    virtual bool startRecording(const std::string& path) = 0;
    // Stops recording and returns its length in milliseconds (0 if nothing was recorded).
    virtual uint32_t stopRecording() = 0;
    virtual bool isRecording() const = 0;

    // Current mic loudness, 0 to 100. Used to make the LEDs react to the child's voice.
    virtual uint8_t inputLevel() const = 0;
};

}  // namespace fvb
