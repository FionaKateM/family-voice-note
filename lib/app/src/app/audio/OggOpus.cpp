#include "app/audio/OggOpus.h"

#include <cstring>

namespace fvb {
namespace audio {

namespace {
constexpr size_t kPageHeaderSize = 27;  // up to and including the segment count
// A packet bigger than this isn't a voice note. Stops a damaged file using up memory.
constexpr size_t kMaxPacket = 64 * 1024;
}  // namespace

bool OggOpusReader::readPageHeader() {
    if (pos_ + kPageHeaderSize > size_) return false;
    if (std::memcmp(data_ + pos_, "OggS", 4) != 0) return false;
    segCount_ = data_[pos_ + 26];
    segTable_ = pos_ + kPageHeaderSize;
    if (segTable_ + segCount_ > size_) return false;
    size_t dataSize = 0;
    for (uint8_t i = 0; i < segCount_; ++i) dataSize += data_[segTable_ + i];
    segData_ = segTable_ + segCount_;
    if (segData_ + dataSize > size_) return false;
    pos_ = segData_ + dataSize;
    segIndex_ = 0;
    havePage_ = true;
    return true;
}

bool OggOpusReader::nextPacket(std::vector<uint8_t>& out) {
    out.clear();
    while (true) {
        if (!havePage_ || segIndex_ == segCount_) {
            havePage_ = false;
            if (!readPageHeader()) return false;
            continue;
        }
        const uint8_t len = data_[segTable_ + segIndex_];
        ++segIndex_;
        if (out.size() + len > kMaxPacket) return false;
        out.insert(out.end(), data_ + segData_, data_ + segData_ + len);
        segData_ += len;
        if (len < 255) return true;  // end of this packet
    }
}

bool OggOpusReader::begin() {
    if (!nextPacket(packet_)) return false;
    // OpusHead: "OpusHead", version, channel count, pre-skip (little-endian), ...
    if (packet_.size() < 19 || std::memcmp(packet_.data(), "OpusHead", 8) != 0) return false;
    channels_ = packet_[9];
    preSkip_ = static_cast<uint16_t>(packet_[10] | (packet_[11] << 8));
    if (channels_ == 0) return false;
    // OpusTags: who made the file. Not needed.
    if (!nextPacket(packet_)) return false;
    return packet_.size() >= 8 && std::memcmp(packet_.data(), "OpusTags", 8) == 0;
}

bool OggOpusReader::next(const uint8_t*& packet, size_t& length) {
    while (nextPacket(packet_)) {
        if (packet_.empty()) continue;  // an empty packet carries no sound
        packet = packet_.data();
        length = packet_.size();
        return true;
    }
    return false;
}

}  // namespace audio
}  // namespace fvb
