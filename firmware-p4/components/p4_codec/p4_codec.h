#pragma once

#include "esp_err.h"

esp_err_t p4_codec_init(unsigned sample_rate);
void p4_codec_volume(unsigned percent);
