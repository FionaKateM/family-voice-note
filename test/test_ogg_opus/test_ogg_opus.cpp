// Reading Opus packets out of an Ogg file (every Telegram voice note).

#include <unity.h>

#include <cstdint>
#include <string>
#include <vector>

#include "app/audio/OggOpus.h"

using fvb::audio::OggOpusReader;

void setUp() {}
void tearDown() {}

namespace {

using Bytes = std::vector<uint8_t>;

// One Ogg page holding the given segments. The checksum and other fields the
// reader doesn't use are left as zeros.
Bytes page(const std::vector<Bytes>& segments) {
    Bytes p = {'O', 'g', 'g', 'S', 0, 0};
    p.insert(p.end(), 20, 0);  // granule position, serial, sequence, checksum
    p.push_back(static_cast<uint8_t>(segments.size()));
    for (const auto& s : segments) p.push_back(static_cast<uint8_t>(s.size()));
    for (const auto& s : segments) p.insert(p.end(), s.begin(), s.end());
    return p;
}

Bytes opusHead(uint8_t channels = 1, uint16_t preSkip = 312) {
    Bytes h = {'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, channels,
               static_cast<uint8_t>(preSkip & 0xff), static_cast<uint8_t>(preSkip >> 8)};
    h.insert(h.end(), 7, 0);  // sample rate and gain and mapping
    return h;
}

Bytes opusTags() { return {'O', 'p', 'u', 's', 'T', 'a', 'g', 's', 0, 0, 0, 0, 0, 0, 0, 0}; }

Bytes filled(size_t n, uint8_t value) { return Bytes(n, value); }

Bytes join(const std::vector<Bytes>& parts) {
    Bytes out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

}  // namespace

void test_reads_headers_and_packets() {
    const Bytes file = join({page({opusHead(1, 312)}), page({opusTags()}),
                             page({filled(40, 1), filled(60, 2)}), page({filled(10, 3)})});
    OggOpusReader reader(file.data(), file.size());
    TEST_ASSERT_TRUE(reader.begin());
    TEST_ASSERT_EQUAL(1, reader.channels());
    TEST_ASSERT_EQUAL(312, reader.preSkip());

    const uint8_t* packet;
    size_t length;
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(40, length);
    TEST_ASSERT_EQUAL(1, packet[0]);
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(60, length);
    TEST_ASSERT_EQUAL(2, packet[59]);
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(10, length);
    TEST_ASSERT_FALSE(reader.next(packet, length));
}

void test_packet_longer_than_255_bytes() {
    // A 300 byte packet is a 255 byte segment then a 45 byte one.
    Bytes big = filled(300, 7);
    big[299] = 9;
    const Bytes file = join({page({opusHead()}), page({opusTags()}),
                             page({Bytes(big.begin(), big.begin() + 255), Bytes(big.begin() + 255, big.end())})});
    OggOpusReader reader(file.data(), file.size());
    TEST_ASSERT_TRUE(reader.begin());
    const uint8_t* packet;
    size_t length;
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(300, length);
    TEST_ASSERT_EQUAL(9, packet[299]);
}

void test_packet_carried_on_into_next_page() {
    // The first page ends on a full 255 byte segment, so the packet carries on.
    const Bytes file = join({page({opusHead()}), page({opusTags()}), page({filled(255, 1)}),
                             page({filled(20, 2)}), page({filled(5, 3)})});
    OggOpusReader reader(file.data(), file.size());
    TEST_ASSERT_TRUE(reader.begin());
    const uint8_t* packet;
    size_t length;
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(275, length);
    TEST_ASSERT_EQUAL(1, packet[0]);
    TEST_ASSERT_EQUAL(2, packet[274]);
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(5, length);
}

void test_not_ogg_is_rejected() {
    const std::string text = "ID3 this is an mp3, honest";
    OggOpusReader reader(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    TEST_ASSERT_FALSE(reader.begin());
}

void test_ogg_without_opus_is_rejected() {
    const Bytes file = join({page({Bytes{'\x01', 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}),
                             page({opusTags()})});
    OggOpusReader reader(file.data(), file.size());
    TEST_ASSERT_FALSE(reader.begin());
}

void test_cut_off_file_stops_cleanly() {
    Bytes file = join({page({opusHead()}), page({opusTags()}), page({filled(40, 1)}), page({filled(50, 2)})});
    file.resize(file.size() - 10);  // the last page is cut short
    OggOpusReader reader(file.data(), file.size());
    TEST_ASSERT_TRUE(reader.begin());
    const uint8_t* packet;
    size_t length;
    TEST_ASSERT_TRUE(reader.next(packet, length));
    TEST_ASSERT_EQUAL(40, length);
    TEST_ASSERT_FALSE(reader.next(packet, length));
}

void test_empty_file() {
    OggOpusReader reader(nullptr, 0);
    TEST_ASSERT_FALSE(reader.begin());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_reads_headers_and_packets);
    RUN_TEST(test_packet_longer_than_255_bytes);
    RUN_TEST(test_packet_carried_on_into_next_page);
    RUN_TEST(test_not_ogg_is_rejected);
    RUN_TEST(test_ogg_without_opus_is_rejected);
    RUN_TEST(test_cut_off_file_stops_cleanly);
    RUN_TEST(test_empty_file);
    return UNITY_END();
}
