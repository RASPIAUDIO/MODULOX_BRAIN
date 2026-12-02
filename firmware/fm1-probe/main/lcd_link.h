#pragma once

#include <cstddef>
#include <cstdint>

namespace lcd_link {
inline constexpr unsigned side = 240;
inline constexpr unsigned stripe_height = 8;
inline constexpr unsigned stripe_pixels = side * stripe_height;

struct Rectangle {
    unsigned x;
    unsigned width;
};

// Six-byte USB framing is already consumed by the caller.
bool decode(const uint8_t* input, size_t length, uint16_t* pixels, Rectangle& rectangle);
}
