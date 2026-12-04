#pragma once
#include "cJSON.h"

// Read on the control core; audio publishes only small atomic counters.
bool resource_info(cJSON* object);
bool set_midi_control_frames(unsigned frames);

// Isolated native-rate playback on the USB control core.
bool audio_memory_benchmark(cJSON* object);
