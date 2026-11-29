#include "app/screens/JpegSize.h"

namespace fvb {

bool jpegSize(const uint8_t* data, size_t size, uint16_t& width, uint16_t& height) {
    if (data == nullptr || size < 4 || data[0] != 0xFF || data[1] != 0xD8) return false;  // no start marker
    size_t pos = 2;
    while (pos + 4 <= size) {
        if (data[pos] != 0xFF) return false;
        const uint8_t marker = data[pos + 1];
        if (marker == 0xFF) {  // padding
            ++pos;
            continue;
        }
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {  // no length
            pos += 2;
            continue;
        }
        const size_t length = (static_cast<size_t>(data[pos + 2]) << 8) | data[pos + 3];
        if (length < 2) return false;
        // Start of frame (any kind except the table markers C4, C8 and CC) holds the size.
        const bool startOfFrame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
        if (startOfFrame) {
            if (pos + 9 > size) return false;
            height = static_cast<uint16_t>((data[pos + 5] << 8) | data[pos + 6]);
            width = static_cast<uint16_t>((data[pos + 7] << 8) | data[pos + 8]);
            return width > 0 && height > 0;
        }
        if (marker == 0xDA || marker == 0xD9) return false;  // image data started before any size
        pos += 2 + length;
    }
    return false;
}

}  // namespace fvb
