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
#ifdef FM1_MIDI_LOOPBACK_TEST
uint32_t test_note_at_us();
#endif
}
