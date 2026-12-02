#include "lcd_link.h"

#include <algorithm>

namespace lcd_link {
namespace {
uint16_t pixel_at(const uint8_t* bytes)
{
    return uint16_t(bytes[0]) | uint16_t(bytes[1]) << 8;
}
}

bool decode(const uint8_t* input, size_t length, uint16_t* pixels, Rectangle& rectangle)
{
    if (length < 3) return false;
    const unsigned x = input[0];
    const unsigned width = unsigned(input[1]) + 1;
    const unsigned codec = input[2];
    if (x + width > side) return false;
    rectangle = {x, width};
    const size_t size = width * stripe_height;
    size_t read = 3;
    size_t written = 0;
    if (codec == 0) {
        if (length - read != size * 2) return false;
        for (; written < size; ++written, read += 2) pixels[written] = pixel_at(input + read);
        return true;
    }
    if (codec != 1) return false;
    while (read < length) {
        const unsigned tag = input[read++];
        const size_t count = (tag & 127) + 1;
        if (count > size - written) return false;
        const bool repeat = tag & 128;
        const size_t byte_count = repeat ? 2 : 2 * count;
        if (byte_count > length - read) return false;
        if (repeat) {
            std::fill_n(pixels + written, count, pixel_at(input + read));
        } else {
            for (size_t i = 0; i < count; ++i) pixels[written + i] = pixel_at(input + read + i * 2);
        }
        read += byte_count;
        written += count;
    }
    return written == size;
}
}
