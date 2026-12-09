#include "p4_codec.h"

#include <algorithm>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "es8311_codec.h"
#include "esp_check.h"
#include "esp_codec_dev_defaults.h"

namespace {

constexpr char tag[] = "p4_codec";
constexpr gpio_num_t amplifier = GPIO_NUM_53;
const audio_codec_if_t* codec;

} // namespace

esp_err_t p4_codec_init(unsigned sample_rate)
{
    ESP_RETURN_ON_ERROR(gpio_set_level(amplifier, 0), tag, "speaker amplifier");
    ESP_RETURN_ON_ERROR(gpio_set_direction(amplifier, GPIO_MODE_OUTPUT), tag, "speaker amplifier");

    i2c_master_bus_config_t bus_config{};
    bus_config.i2c_port = I2C_NUM_0;
    bus_config.sda_io_num = GPIO_NUM_7;
    bus_config.scl_io_num = GPIO_NUM_8;
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.glitch_ignore_cnt = 7;
    bus_config.flags.enable_internal_pullup = true;
    i2c_master_bus_handle_t bus = nullptr;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_config, &bus), tag, "ES8311 I2C bus");
    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, 0x18, 100), tag, "ES8311 probe");

    audio_codec_i2c_cfg_t i2c{};
    i2c.port = I2C_NUM_0;
    i2c.addr = ES8311_CODEC_DEFAULT_ADDR;
    i2c.bus_handle = bus;
    const audio_codec_ctrl_if_t* control = audio_codec_new_i2c_ctrl(&i2c);
    ESP_RETURN_ON_FALSE(control, ESP_FAIL, tag, "ES8311 I2C control");

    es8311_codec_cfg_t config{};
    config.ctrl_if = control;
    config.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
    config.pa_pin = -1; // Release the amplifier only after setting the patch volume.
    config.use_mclk = true;
    config.mclk_div = 256;
    codec = es8311_codec_new(&config);
    ESP_RETURN_ON_FALSE(codec, ESP_FAIL, tag, "ES8311 codec");
    ESP_RETURN_ON_ERROR(codec->enable(codec, true), tag, "ES8311 power-up");
    esp_codec_dev_sample_info_t format{};
    format.sample_rate = sample_rate;
    format.bits_per_sample = 16;
    format.channel = 2;
    ESP_RETURN_ON_ERROR(codec->set_fs(codec, &format), tag, "ES8311 audio format");
    ESP_RETURN_ON_ERROR(codec->mute(codec, true), tag, "ES8311 startup mute");
    ESP_LOGI(tag, "ES8311 ready at %u Hz", sample_rate);
    return ESP_OK;
}

void p4_codec_volume(unsigned percent)
{
    if (!codec) return;
    if (percent == 0) {
        gpio_set_level(amplifier, 0);
        ESP_ERROR_CHECK_WITHOUT_ABORT(codec->mute(codec, true));
        return;
    }

    const float db = -60.0f + 0.6f * std::min(percent, 100u);
    if (codec->set_vol(codec, db) == ESP_OK && codec->mute(codec, false) == ESP_OK) {
        gpio_set_level(amplifier, 1);
    } else {
        gpio_set_level(amplifier, 0);
        ESP_LOGE(tag, "ES8311 volume update failed");
    }
}
