#include "audio_output.h"
#include "display.h"
#include "firmware_update.h"
#include "midi_link.h"
#include "lcd_link.h"

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_attr.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include <atomic>
#include <cstdio>

namespace {
using lcd_link::side;
using lcd_link::stripe_height;
constexpr unsigned frame_bytes = 4;
constexpr unsigned sample_rate = 44100;
constexpr unsigned block_frames = 256;
constexpr unsigned block_bytes = frame_bytes * block_frames;
constexpr unsigned prefill_bytes = 2048 * frame_bytes;
constexpr unsigned buffer_bytes = 8192 * frame_bytes;
#ifdef FM1_MIDI_LOOPBACK_TEST
constexpr bool can_confirm = false;
#else
constexpr bool can_confirm = true;
#endif
#ifdef FM1_LINK_SERVICE
constexpr bool service = true;
#else
constexpr bool service = false;
#endif

StreamBufferHandle_t audio_queue;
TaskHandle_t receiver;
TaskHandle_t audio_worker;
std::atomic<bool> end_audio{false};
esp_timer_handle_t deadline;
struct AudioStats {
    uint64_t sent_frames = 0;
    uint64_t missing_frames = 0;
    uint32_t write_errors = 0;
    unsigned peak_left = 0;
    unsigned peak_right = 0;
    uint64_t different_frames = 0;
    uint32_t hash = 0;
};
AudioStats completed;
std::atomic<bool> device_audio_ok{true};
alignas(4) uint16_t payload[lcd_link::stripe_pixels];
uint16_t display_pixels[lcd_link::stripe_pixels];

#ifdef FM1_MIDI_LOOPBACK_TEST
std::atomic<uint32_t> midi_to_i2s_us{0};

bool IRAM_ATTR on_audio_sent(i2s_chan_handle_t, i2s_event_data_t* event, void*)
{
    const uint32_t note_at = midi_link::test_note_at_us();
    if (!note_at || midi_to_i2s_us.load(std::memory_order_relaxed)) return false;
    const uint32_t sent_at = uint32_t(esp_timer_get_time());
    const auto* samples = static_cast<const int16_t*>(event->dma_buf);
    for (size_t i = 0; i < event->size / sizeof(*samples); ++i) {
        if (samples[i] >= 256 || samples[i] <= -256) {
            midi_to_i2s_us.store(sent_at - note_at, std::memory_order_relaxed);
            break;
        }
    }
    return false;
}
#else
constexpr i2s_isr_callback_t on_audio_sent = nullptr;
#endif

struct ScreenStats {
    unsigned stripes = 0;
    uint32_t hash = 2166136261u;
    uint32_t full = 0;
    uint64_t bytes = 0;
    int64_t first_full_us = 0;

    void draw(unsigned row, unsigned x, unsigned width, const uint16_t* pixels, size_t payload_size, int64_t started)
    {
        display::bitmap((display::width - side) / 2 + x, row * stripe_height,
            width, stripe_height, pixels, false);
        ++stripes;
        bytes += payload_size + 6;
        for (const auto word : {row, x, width}) hash = (hash ^ word) * 16777619u;
        for (unsigned i = 0; i < width * stripe_height; ++i) hash = (hash ^ pixels[i]) * 16777619u;
        if (x == 0 && width == side) {
            full |= 1u << row;
            if (!first_full_us && full == (1u << (side / stripe_height)) - 1) {
                first_full_us = esp_timer_get_time() - started;
            }
        }
    }
};

void return_to_brain(void*)
{
    if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) esp_restart();
}

void recovery_buttons(void*)
{
    unsigned held_ms = 0;
    for (;;) {
        const bool held = gpio_get_level(GPIO_NUM_12) == 0 && gpio_get_level(GPIO_NUM_38) == 0;
        held_ms = held ? held_ms + 25 : 0;
        if (held_ms >= 2000 && esp_ota_check_rollback_is_possible()) return_to_brain(nullptr);
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

void audio_task(void*)
{
    const auto channel = start_i2s(sample_rate, block_frames, nullptr, on_audio_sent);
    xTaskNotifyGive(receiver);
    bool playing = false;
    bool session = false;
    AudioStats stats{};
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, 0) != 0) {
            stats = {};
            device_audio_ok.store(true, std::memory_order_relaxed);
            session = true;
            playing = false;
            xTaskNotifyGive(receiver);
        }
        int16_t block[block_bytes / sizeof(int16_t)]{};
        if (session) {
            const bool ending = end_audio.load(std::memory_order_acquire);
            const size_t available = xStreamBufferBytesAvailable(audio_queue);
            if (ending && available == 0) {
                completed = stats;
                session = false;
                xTaskNotifyGive(receiver);
            } else {
                if (available >= prefill_bytes || ending) playing = true;
                if (playing) {
                    const auto bytes = xStreamBufferReceive(audio_queue, block, sizeof(block), 0);
                    stats.sent_frames += bytes / frame_bytes;
                    if (!ending && bytes != sizeof(block)) {
                        stats.missing_frames += (sizeof(block) - bytes) / frame_bytes;
                        device_audio_ok.store(false, std::memory_order_relaxed);
                    }
                    for (size_t sample = 0; sample < bytes / sizeof(int16_t); sample += 2) {
                        const int left = block[sample];
                        const int right = block[sample + 1];
                        const unsigned abs_left = left < 0 ? -left : left;
                        const unsigned abs_right = right < 0 ? -right : right;
                        if (abs_left > stats.peak_left) stats.peak_left = abs_left;
                        if (abs_right > stats.peak_right) stats.peak_right = abs_right;
                        stats.different_frames += left != right;
                        stats.hash = (stats.hash << 5 | stats.hash >> 27) ^ uint16_t(left);
                        stats.hash = (stats.hash << 5 | stats.hash >> 27) ^ uint16_t(right);
                    }
                }
            }
        }
        size_t written = 0;
        if (i2s_channel_write(channel, block, sizeof(block), &written, 100) != ESP_OK || written != sizeof(block)) {
            ++stats.write_errors;
            device_audio_ok.store(false, std::memory_order_relaxed);
        }
    }
}

bool read_exact(void* target, size_t length)
{
    auto* bytes = static_cast<uint8_t*>(target);
    while (length) {
        const int received = usb_serial_jtag_read_bytes(bytes, length, pdMS_TO_TICKS(3500));
        if (received <= 0) return false;
        bytes += received;
        length -= received;
    }
    return true;
}

bool wait_for_host()
{
    constexpr uint8_t hello[] = {'F', '1', 0, 0, 0, 0};
    const auto deadline = esp_timer_get_time() + 20000000;
    unsigned matched = 0;
    while (service || esp_timer_get_time() < deadline) {
        constexpr char ready[] = "\nFM1 link ready\n";
        usb_serial_jtag_write_bytes(ready, sizeof(ready) - 1, pdMS_TO_TICKS(20));
        const auto next_announcement = esp_timer_get_time() + 1000000;
        while (esp_timer_get_time() < next_announcement) {
            uint8_t byte;
            if (usb_serial_jtag_read_bytes(&byte, 1, pdMS_TO_TICKS(40)) != 1) continue;
            if (byte == hello[matched]) {
                if (++matched == sizeof(hello)) return true;
            } else {
                matched = byte == hello[0] ? 1 : 0;
            }
        }
    }
    return false;
}

void run_session()
{
    display::heading("FM-1 USB");
    if (!wait_for_host()) return;
    end_audio.store(false, std::memory_order_release);
    xTaskNotifyGive(audio_worker);
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) == 0) {
        return_to_brain(nullptr);
        return;
    }
    ScreenStats screen;
    uint64_t received_frames = 0;
    unsigned peak_queue = 0;
    bool complete = false;
    SpeakerOutput requested_speaker = SpeakerOutput::off;
    midi_link::begin();
#ifdef FM1_MIDI_LOOPBACK_TEST
    midi_to_i2s_us.store(0, std::memory_order_relaxed);
#endif
    display::text(0, 0, display::width, display::height, {}, 1, 0, 0);
    puts(service ? "FM1 flow service" : "FM1 flow bench");
    if (service) puts(deadline ? "FM1 bridge pending" : "FM1 bridge active");
    puts(midi_link::has_output() ? "FM1 midi duplex" : "FM1 midi input");
    puts("FM1 speaker control");
    puts("FM1 lcd rectangles");
    puts("FM1 link started");
    fflush(stdout);
    const auto started = esp_timer_get_time();
    for (;;) {
        uint8_t header[6];
        if (!read_exact(header, sizeof(header))) break;
        const size_t length = header[4] | size_t(header[5]) << 8;
        const unsigned row = header[3];
        if (header[0] != 'F' || header[1] != '1' || length > sizeof(payload)) break;
        if (length && !read_exact(payload, length)) break;
        switch (header[2]) {
        case 1:
            if (!length || length % frame_bytes != 0 ||
                xStreamBufferSend(audio_queue, payload, length, pdMS_TO_TICKS(200)) != length) goto finished;
            received_frames += length / frame_bytes;
            if (const unsigned queued = xStreamBufferBytesAvailable(audio_queue) / frame_bytes; queued > peak_queue) {
                peak_queue = queued;
            }
            break;
        case 2:
            if (row >= side / stripe_height || length != sizeof(payload)) goto finished;
            screen.draw(row, 0, side, payload, length, started);
            break;
        case 3:
            complete = length == 0;
            goto finished;
        case 4: {
            const auto* bytes = reinterpret_cast<const uint8_t*>(payload);
            int level = -24;
            if (length == 0 && row <= 1) {
                requested_speaker = row == 1 ? SpeakerOutput::stereo : SpeakerOutput::off;
            } else if (length == 1 && row <= unsigned(SpeakerOutput::stereo) && bytes[0] <= 60) {
                requested_speaker = SpeakerOutput(row);
                level = int(bytes[0]) - 60;
            } else {
                goto finished;
            }
            if (requested_speaker != SpeakerOutput::off) {
                const auto controls = speaker_controls();
                controls.set(1, level);
                controls.set(0, unsigned(requested_speaker));
            } else {
                stop_speaker();
            }
            break;
        }
        case 5: {
            if (length || row) goto finished;
            const auto speaker = speaker_status();
            char feedback[80];
            const int size = snprintf(feedback, sizeof(feedback), "FM1 queue=%u speaker=%u speaker_fault=%u\n",
                unsigned(xStreamBufferBytesAvailable(audio_queue) / frame_bytes),
                unsigned(speaker.output), unsigned(speaker.fault));
            usb_serial_jtag_write_bytes(feedback, size, pdMS_TO_TICKS(5));
            break;
        }
        case 6:
            if (!service || length || row > 2) goto finished;
            if (row == 0) {
                if (esp_ota_check_rollback_is_possible()) {
                    puts("FM1 returning to Brain");
                    fflush(stdout);
                    vTaskDelay(pdMS_TO_TICKS(350));
                    return_to_brain(nullptr);
                }
            } else if (row == 2) {
                if (!deadline) {
                    puts("FM1 rebooting bridge");
                    fflush(stdout);
                    vTaskDelay(pdMS_TO_TICKS(350));
                    esp_restart();
                }
            } else if (can_confirm && deadline && received_frames >= 220500 &&
                screen.stripes > 0 && device_audio_ok.load(std::memory_order_relaxed) &&
                esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
                esp_timer_stop(deadline);
                deadline = nullptr;
                puts("FM1 service confirmed");
                fflush(stdout);
            }
            break;
        case 7:
            if (row || !midi_link::send(reinterpret_cast<const uint8_t*>(payload), length)) goto finished;
            break;
        case 8: {
            if (row >= side / stripe_height) goto finished;
            lcd_link::Rectangle rect{};
            if (!lcd_link::decode(reinterpret_cast<const uint8_t*>(payload), length, display_pixels, rect)) {
                goto finished;
            }
            screen.draw(row, rect.x, rect.width, display_pixels, length, started);
            break;
        }
        default:
            goto finished;
        }
        midi_link::poll();
    }
finished:
    end_audio.store(true, std::memory_order_release);
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) == 0) {
        puts("FM1 link could not drain I2S");
        return_to_brain(nullptr);
        return;
    }
    const auto speaker = speaker_status();
    stop_speaker();
    midi_link::finish();
    const bool speaker_ok = requested_speaker == SpeakerOutput::off ||
        (speaker.available && !speaker.fault && speaker.output == requested_speaker);
    const bool ok = complete && received_frames == completed.sent_frames && completed.missing_frames == 0 &&
        completed.write_errors == 0 && (service || (screen.stripes > 0 && completed.different_frames > 0)) && speaker_ok;
    printf("FM1 link result=%d received_frames=%llu sent_frames=%llu missing_frames=%llu i2s_errors=%u "
           "lcd_stripes=%u peak_queue=%u peak_l=%u peak_r=%u distinct_lr=%llu pcm=%08lx speaker=%u speaker_fault=%u "
           "midi_rx=%u midi_tx=%u midi_dropped=%u lcd_hash=%08lx lcd_bytes=%llu lcd_full_us=%lld",
           ok ? 0 : 1, static_cast<unsigned long long>(received_frames),
           static_cast<unsigned long long>(completed.sent_frames),
           static_cast<unsigned long long>(completed.missing_frames), unsigned(completed.write_errors),
           screen.stripes, peak_queue, completed.peak_left, completed.peak_right,
           static_cast<unsigned long long>(completed.different_frames), static_cast<unsigned long>(completed.hash),
           unsigned(speaker.output), unsigned(speaker.fault), midi_link::input_bytes(),
           midi_link::output_bytes(), midi_link::dropped_bytes(), static_cast<unsigned long>(screen.hash),
           static_cast<unsigned long long>(screen.bytes), static_cast<long long>(screen.first_full_us));
#ifdef FM1_MIDI_LOOPBACK_TEST
    printf(" midi_to_i2s_us=%u", unsigned(midi_to_i2s_us.load(std::memory_order_relaxed)));
#endif
    putchar('\n');
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(1200));
}
}

bool firmware_update_active() { return false; }

extern "C" void app_main()
{
    const auto* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        (state != ESP_OTA_IMG_PENDING_VERIFY && !(service && state == ESP_OTA_IMG_VALID)) ||
        !esp_ota_check_rollback_is_possible()) {
        puts("FM1 receiver requires an OTA slot with a valid Brain rollback image");
        return;
    }
    if (state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_timer_create_args_t alarm{};
        alarm.callback = return_to_brain;
        alarm.name = "fm1_link_rollback";
        ESP_ERROR_CHECK(esp_timer_create(&alarm, &deadline));
        ESP_ERROR_CHECK(esp_timer_start_once(deadline, service ? 210000000 : 120000000));
    }
    if (service) {
        gpio_config_t buttons{};
        buttons.pin_bit_mask = (1ULL << GPIO_NUM_12) | (1ULL << GPIO_NUM_38);
        buttons.mode = GPIO_MODE_INPUT;
        buttons.pull_up_en = GPIO_PULLUP_ENABLE;
        ESP_ERROR_CHECK(gpio_config(&buttons));
        ESP_ERROR_CHECK(xTaskCreatePinnedToCore(recovery_buttons, "fm1_restore", 4096, nullptr, 3,
            nullptr, 0) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    }
    vTaskDelay(pdMS_TO_TICKS(2500));
    usb_serial_jtag_driver_config_t serial = {.tx_buffer_size = 4096, .rx_buffer_size = 16384};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&serial));
    usb_serial_jtag_vfs_use_driver();
    midi_link::init();
    display::init();
    receiver = xTaskGetCurrentTaskHandle();
    audio_queue = xStreamBufferCreate(buffer_bytes, 1);
    if (!audio_queue ||
        xTaskCreatePinnedToCore(audio_task, "fm1_link_audio", 4096, nullptr, 5, &audio_worker, 1) != pdPASS ||
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) == 0) {
        return_to_brain(nullptr);
        return;
    }
    start_headphone_codec();
    set_headphone_volume(63);
    do {
        run_session();
    } while (service);
    return_to_brain(nullptr);
}
