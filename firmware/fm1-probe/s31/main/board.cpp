// Hardware layer of the Felucca bench on the ESP32-S31 Function-CoreBoard-1.
// The bench needs a clock for the audio blocks and a place to print: the I2S port of the onboard
// codec paces the blocks (the codec itself stays unconfigured and the amplifier off), the screen is
// a buffer nobody shows, and the results go to the UART console.
#include "modulox.h"

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_clk_tree.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_private/esp_clk.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

namespace {
constexpr uint32_t side = 240;
#if defined(FELUCCA_S31_FM6_BENCH)
constexpr unsigned run_seconds = 61;
#elif defined(FELUCCA_AUDIO_PROFILE)
constexpr unsigned run_seconds = 45;
#else
constexpr unsigned run_seconds = 243;
#endif
// Onboard ES8311 port and NS4150B amplifier enable.
constexpr auto i2s_bclk = GPIO_NUM_53, i2s_ws = GPIO_NUM_55, i2s_dout = GPIO_NUM_56, amplifier = GPIO_NUM_57;

SemaphoreHandle_t lock;
i2s_chan_handle_t audio;
std::atomic<uint32_t> underruns{0};
std::atomic<uint32_t> write_errors;
uint16_t* screen;
void (*audio_entry)();
uint32_t x0, y0, x1, y1;
bool draw_pending;
bool screen_on = true;
unsigned presented;
uint32_t first_lcd_us;
#ifdef FELUCCA_DUAL_VOICES
TaskHandle_t voice_task;
SemaphoreHandle_t voice_finished;
std::atomic<void (*)(void)> voice_job;

void voice_worker(void*)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        voice_job.load(std::memory_order_acquire)();
        xSemaphoreGive(voice_finished);
    }
}
#endif

bool IRAM_ATTR on_tx_overflow(i2s_chan_handle_t, i2s_event_data_t*, void*)
{
    underruns.fetch_add(1, std::memory_order_relaxed);
    return false;
}
}

extern "C" void hw_lcd_window(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom)
{
    x0 = left; y0 = top; x1 = right; y1 = bottom;
}

extern "C" void hw_lcd_pixels(const void* pixels, uint32_t bytes)
{
    if (x0 >= side || y0 >= side || x1 < x0 || y1 < y0) return;
    const auto* source = static_cast<const uint16_t*>(pixels);
    const uint32_t stride = x1 - x0 + 1;
    for (uint32_t y = y0; y <= std::min(y1, side - 1); ++y) {
        for (uint32_t x = x0; x <= std::min(x1, side - 1); ++x) {
            const size_t index = (y - y0) * stride + x - x0;
            if (index >= bytes / 2) return;
            screen[y * side + x] = __builtin_bswap16(source[index]);
        }
    }
    draw_pending = true;
}

extern "C" void hw_lcd_fill(uint32_t, uint16_t color)
{
    if (x0 >= side || y0 >= side || x1 < x0 || y1 < y0) return;
    for (uint32_t y = y0; y <= std::min(y1, side - 1); ++y) {
        auto* row = screen + y * side;
        std::fill(row + x0, row + std::min(x1 + 1, side), color);
    }
    draw_pending = true;
}

extern "C" void hw_lcd_cmd(uint8_t command)
{
    if (command == 0x29) screen_on = true;
    if (command == 0x28) screen_on = false;
    draw_pending = true;
}

// No panel: the frame is composed in the buffer, as on the Brain, but not sent anywhere.
extern "C" void hw_present()
{
    if (!draw_pending || !screen_on) return;
    draw_pending = false;
    if (++presented == 1) first_lcd_us = hw_us();
}

extern "C" uint32_t hw_us() { return static_cast<uint32_t>(esp_timer_get_time()); }
extern "C" int hw_on_audio_core() { return xPortGetCoreID() == 1; }
extern "C" void hw_delay_ms(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
extern "C" void hw_lock() { xSemaphoreTakeRecursive(lock, portMAX_DELAY); }
extern "C" void hw_unlock() { xSemaphoreGiveRecursive(lock); }

extern "C" void hw_audio_start(uint32_t rate, uint32_t frames)
{
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_desc_num = 4;
    channel.dma_frame_num = frames;
    channel.auto_clear_after_cb = true;
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &audio, nullptr));
    i2s_std_config_t config = {};
    config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);
    config.slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    config.gpio_cfg.bclk = i2s_bclk;
    config.gpio_cfg.ws = i2s_ws;
    config.gpio_cfg.dout = i2s_dout;
    config.gpio_cfg.din = I2S_GPIO_UNUSED;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(audio, &config));
    i2s_event_callbacks_t callbacks{};
    callbacks.on_send_q_ovf = on_tx_overflow;
    ESP_ERROR_CHECK(i2s_channel_register_event_callback(audio, &callbacks, nullptr));
    ESP_ERROR_CHECK(i2s_channel_enable(audio));
}

extern "C" void hw_audio_write(const int16_t* samples, uint32_t frames)
{
    const size_t bytes = frames * 2 * sizeof(*samples);
    size_t transferred = 0;
    if (i2s_channel_write(audio, samples, bytes, &transferred, 100) != ESP_OK ||
        transferred != bytes) write_errors.fetch_add(1, std::memory_order_relaxed);
}

extern "C" uint32_t hw_audio_errors() { return write_errors.load(std::memory_order_relaxed); }
extern "C" uint32_t hw_audio_underruns() { return underruns.load(std::memory_order_relaxed); }

extern "C" int hw_start_audio(void (*entry)())
{
#ifdef FELUCCA_DUAL_VOICES
    voice_finished = xSemaphoreCreateBinary();
    if (!voice_finished || xTaskCreatePinnedToCore(voice_worker, "felucca_voices", 4096, nullptr, 20, &voice_task, 0) != pdPASS)
        return false;
#endif
    audio_entry = entry;
    return xTaskCreatePinnedToCore([](void*) {
        audio_entry();
        vTaskDelete(nullptr);
    }, "felucca_audio", 8192, nullptr, 20, nullptr, 1) == pdPASS;
}

#ifdef FELUCCA_DUAL_VOICES
extern "C" void hw_dispatch_audio(void (*job)(void))
{
    voice_job.store(job, std::memory_order_release);
    xTaskNotifyGive(voice_task);
}

extern "C" void hw_join_audio()
{
    xSemaphoreTake(voice_finished, portMAX_DELAY);
}
#endif

extern "C" int hw_midi_read(uint8_t*, uint32_t) { return 0; }
extern "C" int hw_demo_toggle() { return 0; }

extern "C" void hw_finish(int result)
{
    printf("Felucca native lcd_frames=%u first_lcd_us=%lu\n", presented,
           static_cast<unsigned long>(first_lcd_us));
    printf("FM1 probe result=%d min_internal=%u min_psram=%u speaker=0 speaker_fault=0\n",
           result, unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
    fflush(stdout);
    for (;;) hw_delay_ms(1000);
}

extern "C" void app_main()
{
    uint32_t flash = 0;
    const bool memory = esp_flash_get_size(nullptr, &flash) == ESP_OK && flash == 16 * 1024 * 1024 &&
        esp_psram_is_initialized() && esp_psram_get_size() == 16 * 1024 * 1024;
    gpio_config_t off{};
    off.pin_bit_mask = 1ULL << amplifier;
    off.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&off));
    gpio_set_level(amplifier, 0);
    lock = xSemaphoreCreateRecursiveMutex();
    screen = static_cast<uint16_t*>(heap_caps_calloc(side * side, 2, MALLOC_CAP_SPIRAM));
    auto* storage = static_cast<uint8_t*>(heap_caps_malloc(1024 * 1024, MALLOC_CAP_SPIRAM));
    if (!memory || !lock || !screen || !storage) {
        hw_finish(1);
        return;
    }
    printf("Felucca native slot=s31 clock_mhz=%d boot_us=%lu\n", esp_clk_cpu_freq() / 1000000,
           static_cast<unsigned long>(hw_us()));
    printf("FM1 probe budget_s=%u\n", run_seconds);
    fflush(stdout);
    felucca_start(storage);
}
