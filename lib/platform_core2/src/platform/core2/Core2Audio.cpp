#include "platform/core2/Core2Audio.h"

#include <M5Unified.h>
#include <SD.h>
#include <esp_heap_caps.h>

#include <cctype>
#include <cstdlib>
#include <cstring>

#include "app/audio/AlertSounds.h"
#include "app/audio/Leveller.h"
#include "app/audio/OggOpus.h"
#include "app/audio/TestSound.h"
#include "app/audio/Volume.h"
#include "opus.h"
#include "platform/core2/Core2Hardware.h"
#include "platform/core2/Mp3Encoder.h"

#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

namespace fvb {

namespace {

// The speaker mixes up to 8 channels, each with its own volume, under one main
// volume. Voice notes (and the volume screen's beep) use one channel at the
// voice volume, alert sounds another at the alert volume, so an alert never
// changes a voice note's volume or the other way round. The main volume is the
// hearing safety cap (volume::mainVolume(), from kHearingSafetyCapDb in
// app/audio/Volume.h) and applies to both. Loudness goes with
// (main volume x channel volume) squared.
constexpr uint8_t kChannel = 0;
constexpr uint8_t kAlertChannel = 1;
constexpr uint32_t kAlertRate = 24000;

// Playing. Telegram voice notes are decoded at 24 kHz: plenty for a voice
// through the Core2's small speaker, and half the work of 48 kHz.
constexpr uint32_t kOpusRate = 24000;
constexpr size_t kOpusMaxFrame = 2880;      // 120 ms at 24 kHz, the longest Opus allows
constexpr size_t kPlayBufferSamples = 4096;  // about 170 ms at 24 kHz
constexpr int kPlayBuffers = 3;              // one playing, one waiting, one being filled
constexpr size_t kMaxPlayFile = 3 * 1024 * 1024;

// Recording.
constexpr uint32_t kRecordRate = 16000;
constexpr int kRecordKbps = 32;               // about 240 KB a minute
constexpr size_t kRecordPasses = 4;           // encoder passes per mic chunk
constexpr int kRecordBuffers = 3;             // one recording, one waiting, one being encoded
constexpr size_t kWriteChunk = 16 * 1024;     // MP3 bytes gathered before writing to the card

// minimp3 keeps about 16 KB on the stack while decoding.
constexpr uint32_t kTaskStack = 24 * 1024;
// Decoding and encoding run at low priority on core 0. M5Unified's own tasks,
// which keep the speaker and mic fed, run at a higher priority on core 1, so a
// long stretch of decoding can never hold them up (that caused crackling).
constexpr UBaseType_t kTaskPriority = 1;
constexpr BaseType_t kAudioCore = 0;
constexpr uint8_t kM5TaskPriority = 3;
constexpr uint8_t kM5TaskCore = 1;
constexpr size_t kDmaBuffers = 16;  // about 85 ms of sound queued for the speaker

void* bigAlloc(size_t bytes) {
    void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(bytes);
}

bool endsWith(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[s.size() - n + i])) != suffix[i]) return false;
    }
    return true;
}

void playbackEntry(void* self) {
    static_cast<Core2Audio*>(self)->runPlayback();
    vTaskDelete(nullptr);
}

void recordingEntry(void* self) {
    static_cast<Core2Audio*>(self)->runRecording();
    vTaskDelete(nullptr);
}

// Hands decoded sound to the speaker in chunks, keeping one chunk playing and
// one waiting so there's no gap between them.
class SpeakerFeed {
public:
    SpeakerFeed() {
        for (auto& b : buffers_) b = static_cast<int16_t*>(bigAlloc(kPlayBufferSamples * sizeof(int16_t)));
    }
    ~SpeakerFeed() {
        for (auto& b : buffers_) free(b);
    }
    bool ok() const { return buffers_[0] && buffers_[1] && buffers_[2]; }

    void setRate(uint32_t rate) { rate_ = rate; }
    uint32_t underruns() const { return underruns_; }
    uint64_t samples() const { return samples_; }

    void push(const int16_t* pcm, size_t count) {
        while (count > 0) {
            const size_t room = kPlayBufferSamples - fill_;
            const size_t n = count < room ? count : room;
            std::memcpy(buffers_[index_] + fill_, pcm, n * sizeof(int16_t));
            fill_ += n;
            pcm += n;
            count -= n;
            if (fill_ == kPlayBufferSamples) flush();
        }
    }

    // Sends the chunk being filled. Waits while the speaker already has one
    // playing and one waiting; when it returns, the oldest chunk has finished
    // and can be filled again.
    void flush() {
        if (fill_ == 0) return;
        if (started_ && M5.Speaker.isPlaying(kChannel) == 0) ++underruns_;
        M5.Speaker.playRaw(buffers_[index_], fill_, rate_, false, 1, kChannel);
        started_ = true;
        samples_ += fill_;
        index_ = (index_ + 1) % kPlayBuffers;
        fill_ = 0;
    }

    // Waits for everything sent to finish playing, unless told to stop.
    void drain(const std::atomic<bool>& stop) {
        flush();
        while (M5.Speaker.isPlaying(kChannel) && !stop.load()) vTaskDelay(pdMS_TO_TICKS(10));
    }

private:
    int16_t* buffers_[kPlayBuffers] = {};
    size_t fill_ = 0;
    int index_ = 0;
    uint32_t rate_ = kOpusRate;
    bool started_ = false;
    uint32_t underruns_ = 0;
    uint64_t samples_ = 0;
};

}  // namespace

bool Core2Audio::begin() {
    M5.Speaker.end();  // M5.begin() may have started it with the default settings
    auto speaker = M5.Speaker.config();
    speaker.task_priority = kM5TaskPriority;
    speaker.task_pinned_core = kM5TaskCore;
    speaker.dma_buf_count = kDmaBuffers;
    M5.Speaker.config(speaker);
    auto mic = M5.Mic.config();
    mic.task_priority = kM5TaskPriority;
    mic.task_pinned_core = kM5TaskCore;
    mic.dma_buf_count = kDmaBuffers;
    M5.Mic.config(mic);

    const bool ok = M5.Speaker.begin();
    M5.Speaker.setVolume(volume::mainVolume());
    if (!ok) log_.error("Speaker didn't start");
    log_.info("Hearing safety cap: " + std::to_string(volume::kHearingSafetyCapDb) +
              " dB (speaker main volume " + std::to_string(volume::mainVolume()) +
              " of 255). Set in lib/app/src/app/audio/Volume.h");

    // Alert sounds are made once and kept, because the speaker plays straight
    // from them.
    const Sound sounds[] = {Sound::NewMessage, Sound::LowBattery};
    for (size_t i = 0; i < kAlertSoundCount; ++i) {
        const auto samples = audio::makeAlertSound(sounds[i], kAlertRate);
        auto* copy = static_cast<int16_t*>(bigAlloc(samples.size() * sizeof(int16_t)));
        if (copy == nullptr) {
            log_.error("Not enough memory for the alert sounds");
            continue;
        }
        std::memcpy(copy, samples.data(), samples.size() * sizeof(int16_t));
        alertSounds_[i] = copy;
        alertLengths_[i] = samples.size();
    }
    return ok;
}

// Only remembered here. It's given to the speaker when the next voice note (or
// beep) starts, so a voice note already playing keeps its volume.
void Core2Audio::setVolume(uint8_t percent) { volume_ = volume::voice(percent); }

// Starts the speaker if recording turned it off, and puts the hearing safety
// cap back every time, whatever anything else has done to it.
void Core2Audio::startSpeaker() {
    if (!M5.Speaker.isEnabled() || !M5.Speaker.isRunning()) M5.Speaker.begin();
    M5.Speaker.setVolume(volume::mainVolume());
}

void Core2Audio::playSound(Sound sound, uint8_t volumePercent) {
    const size_t i = static_cast<size_t>(sound);
    if (recording_.load() || volumePercent == 0 || i >= kAlertSoundCount || alertSounds_[i] == nullptr) return;
    startSpeaker();
    M5.Speaker.setChannelVolume(kAlertChannel, volume::channelVolume(volume::alert(volumePercent)));
    M5.Speaker.playRaw(alertSounds_[i], alertLengths_[i], kAlertRate, false, 1, kAlertChannel, true);
}

void Core2Audio::beep(uint16_t hz, uint32_t ms) {
    if (recording_.load() || playing_.load()) return;
    startSpeaker();
    M5.Speaker.setChannelVolume(kChannel, volume::channelVolume(volume_.load()));
    M5.Speaker.tone(hz, ms, kChannel);
}

void Core2Audio::setError(const std::string& error) {
    stats_.lastError = error;
    log_.error("Sound: " + error);
}

Core2Audio::Stats Core2Audio::stats() const {
    stats_.freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    stats_.freePsram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    return stats_;
}

void Core2Audio::waitForTask() {
    while (taskRunning_.load()) vTaskDelay(pdMS_TO_TICKS(5));
}

// ---- Playing ----

bool Core2Audio::play(const std::string& path) {
    if (recording_.load()) return false;
    stopPlayback();

    Format format;
    if (endsWith(path, ".ogg") || endsWith(path, ".oga") || endsWith(path, ".opus")) format = Format::Opus;
    else if (endsWith(path, ".mp3")) format = Format::Mp3;
    else {
        setError("can't play " + path + " (only .ogg and .mp3)");
        return false;
    }

    // Read the whole file now, holding the bus, so the decoder never needs the card.
    {
        BusLock lock;
        File f = SD.open(path.c_str(), FILE_READ);
        if (!f || f.isDirectory()) {
            setError("can't open " + path);
            return false;
        }
        const size_t size = f.size();
        if (size == 0 || size > kMaxPlayFile) {
            f.close();
            setError(path + " is " + std::to_string(size) + " bytes, too big or empty");
            return false;
        }
        file_ = static_cast<uint8_t*>(bigAlloc(size));
        if (file_ == nullptr) {
            f.close();
            setError("not enough memory to play " + path);
            return false;
        }
        fileSize_ = f.read(file_, size);
        f.close();
        if (fileSize_ != size) {
            free(file_);
            file_ = nullptr;
            setError("couldn't read all of " + path);
            return false;
        }
    }

    return startPlaybackTask(format, volume_.load());
}

bool Core2Audio::playTestSound() {
    if (recording_.load()) return false;
    stopPlayback();
    log_.info("Test sound: " + std::to_string(audio::kTestSoundSeconds) +
              " seconds at 100% voice volume, levelled like a voice note, under the hearing safety cap of " +
              std::to_string(volume::kHearingSafetyCapDb) + " dB");
    return startPlaybackTask(Format::TestSound, volume::kMaxVoice);
}

// The voice volume is set here, as it starts, and not again until the next one.
bool Core2Audio::startPlaybackTask(Format format, uint8_t channelPercent) {
    startSpeaker();
    M5.Speaker.setChannelVolume(kChannel, volume::channelVolume(channelPercent));
    format_ = format;
    stopRequested_ = false;
    playing_ = true;
    taskRunning_ = true;
    if (xTaskCreatePinnedToCore(playbackEntry, "play", kTaskStack, this, kTaskPriority, nullptr, kAudioCore) !=
        pdPASS) {
        taskRunning_ = false;
        playing_ = false;
        free(file_);
        file_ = nullptr;
        setError("couldn't start playing (not enough memory for the task)");
        return false;
    }
    return true;
}

void Core2Audio::stopPlayback() {
    if (!taskRunning_.load() || recording_.load()) return;
    stopRequested_ = true;
    waitForTask();
}

void Core2Audio::runPlayback() {
    SpeakerFeed feed;
    uint64_t busyMicros = 0;
    uint64_t levelMicros = 0;
    uint32_t rate = format_ == Format::Mp3 ? kRecordRate : kOpusRate;
    audio::Leveller leveller(rate, audio::voiceNoteLevelling());
    // Levels decoded sound, then hands it to the speaker.
    auto send = [&](int16_t* pcm, size_t count) {
        const uint32_t start = micros();
        leveller.process(pcm, count);
        const uint32_t took = micros() - start;
        levelMicros += took;
        busyMicros += took;
        feed.push(pcm, count);
    };

    if (!feed.ok()) {
        setError("not enough memory to play");
    } else if (format_ == Format::TestSound) {
        audio::TestSound sound(kOpusRate);
        auto* pcm = static_cast<int16_t*>(malloc(kOpusMaxFrame * sizeof(int16_t)));
        if (pcm == nullptr) {
            setError("not enough memory to play");
        } else {
            feed.setRate(kOpusRate);
            size_t n;
            while (!stopRequested_.load() && (n = sound.fill(pcm, kOpusMaxFrame)) > 0) send(pcm, n);
        }
        free(pcm);
    } else if (format_ == Format::Opus) {
        audio::OggOpusReader reader(file_, fileSize_);
        int err = 0;
        OpusDecoder* decoder = reader.begin() ? opus_decoder_create(kOpusRate, 1, &err) : nullptr;
        auto* pcm = static_cast<int16_t*>(malloc(kOpusMaxFrame * sizeof(int16_t)));
        if (decoder == nullptr || pcm == nullptr) {
            setError(decoder == nullptr ? "not an Opus voice note, or no memory for the decoder"
                                        : "not enough memory to play");
        } else {
            feed.setRate(kOpusRate);
            size_t skip = static_cast<size_t>(reader.preSkip()) * kOpusRate / 48000;
            const uint8_t* packet;
            size_t length;
            while (!stopRequested_.load() && reader.next(packet, length)) {
                const uint32_t start = micros();
                const int n = opus_decode(decoder, packet, static_cast<opus_int32>(length), pcm, kOpusMaxFrame, 0);
                busyMicros += micros() - start;
                if (n <= 0) continue;  // a damaged packet: skip it
                size_t from = 0;
                if (skip > 0) {
                    from = skip < static_cast<size_t>(n) ? skip : n;
                    skip -= from;
                }
                send(pcm + from, n - from);
            }
        }
        free(pcm);
        if (decoder) opus_decoder_destroy(decoder);
    } else {
        auto* decoder = static_cast<mp3dec_t*>(malloc(sizeof(mp3dec_t)));
        auto* pcm = static_cast<int16_t*>(malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t)));
        if (decoder == nullptr || pcm == nullptr) {
            setError("not enough memory to play");
        } else {
            mp3dec_init(decoder);
            size_t offset = 0;
            bool rateSet = false;
            while (!stopRequested_.load() && offset < fileSize_) {
                mp3dec_frame_info_t info;
                const uint32_t start = micros();
                const int n = mp3dec_decode_frame(decoder, file_ + offset, static_cast<int>(fileSize_ - offset), pcm,
                                                  &info);
                busyMicros += micros() - start;
                if (info.frame_bytes == 0) break;  // nothing more that looks like MP3
                offset += info.frame_bytes;
                if (n <= 0) continue;
                if (!rateSet) {
                    feed.setRate(info.hz);
                    rate = info.hz;
                    leveller = audio::Leveller(rate, audio::voiceNoteLevelling());
                    rateSet = true;
                }
                if (info.channels == 2) {  // mix down to mono
                    for (int i = 0; i < n; ++i) pcm[i] = static_cast<int16_t>((pcm[2 * i] + pcm[2 * i + 1]) / 2);
                }
                send(pcm, n);
            }
        }
        free(pcm);
        free(decoder);
    }

    feed.drain(stopRequested_);
    if (stopRequested_.load()) M5.Speaker.stop(kChannel);

    const uint64_t seconds100 = feed.samples() * 100 / rate;
    if (seconds100 > 0) {
        stats_.decodeMsPerSecond = static_cast<uint32_t>(busyMicros / 10 / seconds100);
        stats_.levelMsPerSecond = static_cast<uint32_t>(levelMicros / 10 / seconds100);
    }
    stats_.underruns = feed.underruns();

    free(file_);
    file_ = nullptr;
    fileSize_ = 0;
    playing_ = false;
    taskRunning_ = false;
}

// ---- Recording ----

bool Core2Audio::startRecording(const std::string& path) {
    if (recording_.load()) return false;
    stopPlayback();

    // The mic and speaker share the I2S connection, so the speaker goes off.
    M5.Speaker.end();
    if (!M5.Mic.begin()) {
        setError("mic didn't start");
        startSpeaker();
        return false;
    }

    recordPath_ = path;
    recordedSamples_ = 0;
    recordOk_ = false;
    level_ = 0;
    stopRequested_ = false;
    recording_ = true;
    taskRunning_ = true;
    if (xTaskCreatePinnedToCore(recordingEntry, "record", kTaskStack, this, kTaskPriority, nullptr, kAudioCore) !=
        pdPASS) {
        taskRunning_ = false;
        recording_ = false;
        M5.Mic.end();
        startSpeaker();
        setError("couldn't start recording (not enough memory for the task)");
        return false;
    }
    return true;
}

uint32_t Core2Audio::stopRecording() {
    if (!recording_.load()) return 0;
    stopRequested_ = true;
    waitForTask();
    recording_ = false;
    level_ = 0;
    M5.Mic.end();
    startSpeaker();
    if (!recordOk_.load()) return 0;
    return static_cast<uint32_t>(static_cast<uint64_t>(recordedSamples_.load()) * 1000 / kRecordRate);
}

void Core2Audio::runRecording() {
    Mp3Encoder encoder;
    int16_t* chunks[kRecordBuffers] = {};
    auto* out = static_cast<uint8_t*>(bigAlloc(kWriteChunk + 8192));
    size_t outFill = 0;
    bool fileOk = false;
    uint64_t busyMicros = 0;
    uint64_t levelMicros = 0;
    uint32_t encodedSamples = 0;
    audio::Leveller leveller(kRecordRate, audio::recordingLevelling());

    size_t chunkSamples = 0;
    if (encoder.begin(kRecordRate, kRecordKbps)) {
        chunkSamples = static_cast<size_t>(encoder.samplesPerPass()) * kRecordPasses;
        for (auto& c : chunks) c = static_cast<int16_t*>(bigAlloc(chunkSamples * sizeof(int16_t)));
    }
    const bool ready = chunkSamples > 0 && out && chunks[0] && chunks[1] && chunks[2];

    if (!ready) {
        setError("not enough memory to record");
    } else {
        BusLock lock;
        SD.remove(recordPath_.c_str());
        File f = SD.open(recordPath_.c_str(), FILE_WRITE);
        fileOk = static_cast<bool>(f);
        if (f) f.close();
        if (!fileOk) setError("can't write " + recordPath_);
    }

    auto writeOut = [&](bool all) {
        if (!fileOk || outFill == 0 || (!all && outFill < kWriteChunk)) return;
        BusLock lock;
        File f = SD.open(recordPath_.c_str(), FILE_APPEND);
        if (!f || f.write(out, outFill) != outFill) {
            fileOk = false;
            setError("couldn't write the recording to the SD card");
        }
        if (f) f.close();
        outFill = 0;
    };

    auto encodeChunk = [&](int16_t* samples) {
        // Loudness for the LEDs: the average size of the samples, scaled so
        // ordinary talking near the box reads about half way.
        uint64_t sum = 0;
        for (size_t i = 0; i < chunkSamples; ++i) sum += static_cast<uint32_t>(std::abs(samples[i]));
        const uint32_t average = static_cast<uint32_t>(sum / chunkSamples);
        level_ = static_cast<uint8_t>(average >= 4000 ? 100 : average * 100 / 4000);

        // Levelled after the LEDs' loudness is taken, so the LEDs still follow
        // how loudly the child is really talking.
        const uint32_t levelStart = micros();
        leveller.process(samples, chunkSamples);
        levelMicros += micros() - levelStart;

        const uint32_t start = micros();
        const int pass = encoder.samplesPerPass();
        for (size_t p = 0; p < kRecordPasses; ++p) {
            int bytes = 0;
            const uint8_t* mp3 = encoder.encode(samples + p * pass, bytes);
            if (bytes > 0 && outFill + bytes <= kWriteChunk + 8192) {
                std::memcpy(out + outFill, mp3, bytes);
                outFill += bytes;
            }
        }
        busyMicros += micros() - start;
        encodedSamples += chunkSamples;
        recordedSamples_ = encodedSamples;
        writeOut(false);
    };

    if (ready && fileOk) {
        // The mic fills chunks in turn. When record() returns, the chunk two
        // before the one just handed over has been filled and can be encoded.
        uint32_t queued = 0;
        int index = 0;
        while (!stopRequested_.load()) {
            M5.Mic.record(chunks[index], chunkSamples, kRecordRate);
            ++queued;
            if (queued >= kRecordBuffers) encodeChunk(chunks[(index + 1) % kRecordBuffers]);
            index = (index + 1) % kRecordBuffers;
        }
        // Finish the chunks still being filled.
        while (M5.Mic.isRecording()) vTaskDelay(pdMS_TO_TICKS(5));
        const uint32_t left = queued < 2 ? queued : 2;
        for (uint32_t i = left; i > 0; --i) {
            encodeChunk(chunks[(index + kRecordBuffers - i) % kRecordBuffers]);
        }
        int bytes = 0;
        const uint8_t* mp3 = encoder.flush(bytes);
        if (bytes > 0 && outFill + bytes <= kWriteChunk + 8192) {
            std::memcpy(out + outFill, mp3, bytes);
            outFill += bytes;
        }
        writeOut(true);
        recordOk_ = fileOk && encodedSamples > 0;
    }

    if (encodedSamples > 0) {
        const uint64_t seconds100 = static_cast<uint64_t>(encodedSamples) * 100 / kRecordRate + 1;
        stats_.encodeMsPerSecond = static_cast<uint32_t>(busyMicros / 10 / seconds100);
        stats_.recordLevelMsPerSecond = static_cast<uint32_t>(levelMicros / 10 / seconds100);
    }
    encoder.end();
    for (auto& c : chunks) free(c);
    free(out);
    taskRunning_ = false;
}

}  // namespace fvb
