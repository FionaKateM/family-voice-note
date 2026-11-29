#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fvb {
namespace audio {

// Reads the Opus packets out of an Ogg file held in memory: the format of every
// Telegram voice note. Plain C++ so it's tested on the laptop; the Core2 hands
// each packet to the Opus decoder.
//
// An Ogg file is a run of pages. Each page starts "OggS", has a small header and
// a table of segment lengths, then the data. A packet is a run of segments
// ending with one shorter than 255 bytes, and can carry on into the next page.
// The first two packets are the Opus headers (OpusHead and OpusTags); after
// those, each packet is one piece of compressed sound.
class OggOpusReader {
public:
    OggOpusReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    // Reads the two header packets. False if this isn't an Ogg Opus file.
    bool begin();

    // The next sound packet. False at the end of the file, or if the rest is
    // damaged. The packet stays valid until the next call.
    bool next(const uint8_t*& packet, size_t& length);

    uint8_t channels() const { return channels_; }
    // Samples (at 48 kHz) the decoder should throw away at the start.
    uint16_t preSkip() const { return preSkip_; }

private:
    bool nextPacket(std::vector<uint8_t>& out);
    bool readPageHeader();

    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;          // where the next page starts
    size_t segData_ = 0;      // where the current page's next segment's data is
    uint8_t segCount_ = 0;    // segments in the current page
    uint8_t segIndex_ = 0;    // next segment to read in the current page
    size_t segTable_ = 0;     // where the current page's segment table is
    bool havePage_ = false;
    std::vector<uint8_t> packet_;
    uint8_t channels_ = 0;
    uint16_t preSkip_ = 0;
};

}  // namespace audio
}  // namespace fvb
