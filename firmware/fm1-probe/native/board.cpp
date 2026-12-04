#include "modulox.h"
#ifdef FELUCCA_WEB_PANEL
#include "panel_usb.h"
#endif

#include "audio_output.h"
#include "board_profile_config.h"
#include "display.h"
#include "firmware_update.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

namespace {
constexpr uint32_t side = 240;
#if defined(FELUCCA_AUDIO_PROFILE)
constexpr unsigned run_seconds = 45;
#elif defined(FELUCCA_POLYPHONY_BENCH)
constexpr unsigned run_seconds = 243;
#else
constexpr unsigned run_seconds = 34;
#endif
constexpr auto midi_uart = UART_NUM_2;
constexpr auto play_button = GPIO_NUM_1;

SemaphoreHandle_t lock;
esp_timer_handle_t deadline;
i2s_chan_handle_t audio;
std::atomic<uint32_t> underruns{0};
std::atomic<uint32_t> write_errors;
#ifdef FELUCCA_WEB_PANEL
std::atomic<int> jack_level{-1};
#endif
uint16_t* screen;
void (*audio_entry)();
uint32_t x0, y0, x1, y1;
bool draw_pending;
bool screen_on = true;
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
unsigned presented;
uint32_t first_lcd_us;

void rollback(void*)
{
    if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) esp_restart();
}

bool IRAM_ATTR on_tx_overflow(i2s_chan_handle_t, i2s_event_data_t*, void*)
{
    underruns.fetch_add(1, std::memory_order_relaxed);
    return false;
}

void sound_init()
{
    start_headphone_codec();
#ifdef FELUCCA_WEB_PANEL
    hw_set_jack(FELUCCA_JACK_DEFAULT);
#elif defined(FELUCCA_POLYPHONY_BENCH)
    set_headphone_volume(45);
    stop_speaker();
#else
    set_headphone_volume(50);
    const auto speaker = speaker_controls();
    speaker.set(1, -32);
    speaker.set(0, unsigned(SpeakerOutput::stereo));
#endif
}

void input_init()
{
    gpio_config_t button{};
    button.pin_bit_mask = 1ULL << play_button;
#ifdef FELUCCA_WEB_PANEL
    button.pin_bit_mask |= (1ULL << GPIO_NUM_12) | (1ULL << GPIO_NUM_38);
#endif
    button.mode = GPIO_MODE_INPUT;
    button.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&button));

    uart_config_t midi{};
    midi.baud_rate = 31250;
    midi.data_bits = UART_DATA_8_BITS;
    midi.parity = UART_PARITY_DISABLE;
    midi.stop_bits = UART_STOP_BITS_1;
    midi.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    midi.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(midi_uart, &midi));
    ESP_ERROR_CHECK(uart_set_pin(midi_uart, UART_PIN_NO_CHANGE, GPIO_NUM_21,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(midi_uart, 512, 0, 0, nullptr, 0));
}
}

bool firmware_update_active() { return false; }

#ifdef FELUCCA_WEB_PANEL
extern "C" void hw_set_jack(unsigned percent)
{
    const unsigned bounded = std::min(percent, unsigned(FELUCCA_JACK_MAX));
    jack_level.store(set_headphone_volume(bounded) ? int(bounded) : -1);
}

extern "C" int hw_jack_level() { return jack_level.load(); }

extern "C" void hw_set_speaker(unsigned output, int db)
{
    if (!output) {
        stop_speaker();
        return;
    }
    const auto speaker = speaker_controls();
    speaker.set(1, db);
    speaker.set(0, output);
}
#endif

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

extern "C" void hw_present()
{
    if (!draw_pending || !screen_on) return;
    display::bitmap((display::width - side) / 2, 0, side, side, screen, false);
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
    audio = start_i2s(rate, frames, nullptr, nullptr, on_tx_overflow);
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

extern "C" int hw_midi_read(uint8_t* bytes, uint32_t capacity)
{
    return uart_read_bytes(midi_uart, bytes, capacity, 0);
}

extern "C" int hw_demo_toggle()
{
    static bool previous, stable;
    static uint32_t changed;
    const bool down = gpio_get_level(play_button) == 0;
    const auto now = hw_us();
    if (down != previous) {
        previous = down;
        changed = now;
    }
    if (stable == down || now - changed < 12000) return 0;
    stable = down;
    return down;
}

extern "C" void hw_finish(int result)
{
    const auto speaker = speaker_status();
    printf("Felucca native lcd_frames=%u first_lcd_us=%lu\n", presented,
           static_cast<unsigned long>(first_lcd_us));
    printf("FM1 probe result=%d min_internal=%u min_psram=%u speaker=%u speaker_fault=%u\n",
           result, unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)),
           unsigned(speaker.output), unsigned(speaker.fault));
    fflush(stdout);
    hw_delay_ms(500);
    rollback(nullptr);
}

extern "C" void app_main()
{
    const auto* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
#ifdef FELUCCA_WEB_PANEL
        (state != ESP_OTA_IMG_PENDING_VERIFY && state != ESP_OTA_IMG_VALID) ||
#else
        state != ESP_OTA_IMG_PENDING_VERIFY ||
#endif
        !esp_ota_check_rollback_is_possible()) {
        puts("Felucca requires an OTA image with a valid Brain rollback");
        return;
    }
    if (state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_timer_create_args_t alarm{};
        alarm.callback = rollback;
        alarm.name = "felucca_rollback";
        ESP_ERROR_CHECK(esp_timer_create(&alarm, &deadline));
#ifdef FELUCCA_WEB_PANEL
        ESP_ERROR_CHECK(esp_timer_start_once(deadline, 120ULL * 1000000));
#else
        ESP_ERROR_CHECK(esp_timer_start_once(deadline, (run_seconds + 15ULL) * 1000000));
#endif
    }
    uint32_t flash = 0;
    if (esp_flash_get_size(nullptr, &flash) != ESP_OK || flash != 32 * 1024 * 1024 ||
        !esp_psram_is_initialized() || esp_psram_get_size() != 16 * 1024 * 1024) {
        hw_finish(1);
        return;
    }

    usb_serial_jtag_driver_config_t serial = {.tx_buffer_size = 4096, .rx_buffer_size = 1024};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&serial));
    usb_serial_jtag_vfs_use_driver();
    // Let Windows enumerate the diagnostic CDC before the first result.
    hw_delay_ms(1600);
    lock = xSemaphoreCreateRecursiveMutex();
    screen = static_cast<uint16_t*>(heap_caps_calloc(side * side, 2, MALLOC_CAP_SPIRAM));
    auto* storage = static_cast<uint8_t*>(heap_caps_malloc(1024 * 1024, MALLOC_CAP_SPIRAM));
    if (!lock || !screen || !storage) {
        hw_finish(1);
        return;
    }
    display::init();
    input_init();
    sound_init();
#ifdef FELUCCA_WEB_PANEL
    display::init_mirror();
    if (!display::mirror_available() || !start_panel_usb(deadline)) {
        hw_finish(1);
        return;
    }
#else
    printf("Felucca native slot=%s clock_mhz=240 boot_us=%lu\n", running->label,
           static_cast<unsigned long>(hw_us()));
    printf("FM1 probe budget_s=%u\n", run_seconds);
    fflush(stdout);
#endif
    felucca_start(storage);
}
