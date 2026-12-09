#include "audio_output.h"
#include "p4_codec.h"
#include "synth_voice.h"

#include "esp_err.h"

namespace {

constexpr const char* off[] = {"Off"};
Parameter speaker_parameters[] = {{"Output", 0, 0, 1, 0, "", off}, {"Level", 0, 0, 1, 0, "dB"}};

} // namespace

i2s_chan_handle_t start_i2s(unsigned sample_rate, unsigned block_frames, i2s_chan_handle_t* input)
{
    if (input) *input = nullptr;
    i2s_chan_handle_t tx = nullptr;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_desc_num = 4;
    channel.dma_frame_num = block_frames;
    channel.auto_clear_after_cb = true;
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &tx, nullptr));

    const i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = GPIO_NUM_13,
            .bclk = GPIO_NUM_12,
            .ws = GPIO_NUM_10,
            .dout = GPIO_NUM_9,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {},
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &config));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    return tx;
}

void start_headphone_codec() { ESP_ERROR_CHECK(p4_codec_init(SynthVoice::sample_rate)); }
void set_headphone_volume(unsigned percent) { p4_codec_volume(percent); }

void downmix_to_codec(std::span<int16_t> stereo)
{
    // ES8311 plays one slot. Keep both channels audible and retain stereo DSP.
    for (size_t i = 0; i < stereo.size(); i += 2) {
        const int16_t mono = (int(stereo[i]) + stereo[i + 1]) / 2;
        stereo[i] = stereo[i + 1] = mono;
    }
}

ModuleParameters speaker_controls() { return {"Speaker", speaker_parameters}; }
SpeakerStatus speaker_status() { return {}; }
void stop_speaker() {}
