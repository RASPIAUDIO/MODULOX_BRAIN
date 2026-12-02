#pragma once

#include <cstddef>
#include <cstdint>

namespace midi_link {
void init();
bool has_output();
void begin();
bool send(const uint8_t* bytes, size_t count);
void poll();
void finish();
unsigned input_bytes();
unsigned output_bytes();
unsigned dropped_bytes();
}
