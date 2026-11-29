#pragma once

#include <cstddef>
#include <cstdint>

namespace fvb {

// Reads a JPEG's width and height from its header, without decoding it. Used
// to work out how much to scale a contact's photo so it fills its circle.
// False if this doesn't look like a JPEG.
bool jpegSize(const uint8_t* data, size_t size, uint16_t& width, uint16_t& height);

}  // namespace fvb
