#pragma once

// Sound on the Core2 (ticket 2.2).
//
// Playing: Telegram voice notes (Ogg Opus) and the box's own recordings (MP3).
// The whole file is read from the SD card into PSRAM first, then decoded on a
// task of its own on core 0, so playing never touches the SD card while the
// screen is drawing.
//
// Recording: 16 kHz mono from the built-in mic, encoded to MP3 (32 kbit/s) as
// it goes with the Shine encoder, and written to the SD card in chunks.
//
// The speaker and mic share the same connection (I2S) on the Core2, so only
// one can be on at a time. Recording turns the speaker off, and stopping turns
// it back on.
//
// Volume and levelling (ticket 2.6): the speaker's main volume is the hearing
// safety cap (app/audio/Volume.h), set every time the speaker starts. Voice
// notes are levelled as they're decoded, and recordings as they're encoded
// (app/audio/Leveller.h). The voice volume is applied when a voice note
// starts, so a change is heard from the next one, never part way through.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "hal/Audio.h"
#include "hal/Logger.h"

namespace fvb {

class Core2Audio : public Audio {
public:
    explicit Core2Audio(Logger& log) : log_(log) {}

    // Call once after M5.begin().
    bool begin();

    bool play(const std::string& path) override;
    void stopPlayback() override;
    bool isPlaying() const override { return playing_.load(); }
    void setVolume(uint8_t percent) override;
    void beep(uint16_t hz, uint32_t ms) override;
    void playSound(Sound sound, uint8_t volumePercent) override;

    // The loud test sound for measuring the hearing safety cap
    // (app/audio/TestSound.h): about 10 seconds, on the voice channel, through
    // levelling, at 100% voice volume whatever the setting. The next voice
    // note goes back to the voice volume.
    bool playTestSound();

    bool startRecording(const std::string& path) override;
    uint32_t stopRecording() override;
    bool isRecording() const override { return recording_.load(); }
    uint8_t inputLevel() const override { return level_.load(); }

    // For the hardware check and /status: what the last play or recording took.
    struct Stats {
        uint32_t decodeMsPerSecond = 0;  // processor time per second of sound
        uint32_t levelMsPerSecond = 0;   // of that, levelling (playing)
        uint32_t encodeMsPerSecond = 0;
        uint32_t recordLevelMsPerSecond = 0;  // levelling the mic
        uint32_t underruns = 0;          // times the speaker ran dry while playing
        uint32_t droppedChunks = 0;      // recording chunks lost (too slow)
        size_t freeInternal = 0;         // free internal memory, bytes
        size_t freePsram = 0;            // free PSRAM, bytes
        std::string lastError;
    };
    Stats stats() const;

    // The task bodies. Public only so the FreeRTOS entry points can reach them.
    void runPlayback();
    void runRecording();

private:
    enum class Format { Opus, Mp3, TestSound };
    bool startPlaybackTask(Format format, uint8_t channelPercent);
    void startSpeaker();
    void waitForTask();
    void setError(const std::string& error);

    Logger& log_;
    std::atomic<uint8_t> volume_{70};

    // Alert sounds, made at start-up, in PSRAM. Indexed by Sound.
    static constexpr size_t kAlertSoundCount = 2;
    int16_t* alertSounds_[kAlertSoundCount] = {};
    size_t alertLengths_[kAlertSoundCount] = {};

    std::atomic<bool> playing_{false};
    std::atomic<bool> recording_{false};
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> taskRunning_{false};
    std::atomic<uint8_t> level_{0};

    // Playback
    uint8_t* file_ = nullptr;
    size_t fileSize_ = 0;
    Format format_ = Format::Opus;

    // Recording
    std::string recordPath_;
    std::atomic<uint32_t> recordedSamples_{0};
    std::atomic<bool> recordOk_{false};

    mutable Stats stats_;
};

}  // namespace fvb
