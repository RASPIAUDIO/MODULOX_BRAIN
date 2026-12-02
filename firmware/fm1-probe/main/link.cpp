#include "audio_output.h"
#include "display.h"
#include "firmware_update.h"

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include <atomic>
#include <cstdio>

namespace {
constexpr unsigned side = 240;
constexpr unsigned stripe_height = 8;
constexpr unsigned frame_bytes = 4;
constexpr unsigned block_frames = 256;
constexpr unsigned block_bytes = frame_bytes * block_frames;
constexpr unsigned prefill_bytes = 2048 * frame_bytes;
constexpr unsigned buffer_bytes = 8192 * frame_bytes;

StreamBufferHandle_t audio_queue;
TaskHandle_t receiver;
std::atomic<bool> end_audio{false};
unsigned sent_frames;
unsigned missing_frames;
unsigned write_errors;
unsigned peak_left;
unsigned peak_right;
unsigned different_frames;
uint32_t audio_hash;
alignas(4) uint16_t payload[side * stripe_height];

void return_to_brain(void*)
{
    if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) esp_restart();
}

void audio_task(void*)
{
    const auto channel = start_i2s(44100, block_frames);
    xTaskNotifyGive(receiver);
    bool playing = false;
    for (;;) {
        int16_t block[block_bytes / sizeof(int16_t)]{};
        const bool ending = end_audio.load(std::memory_order_acquire);
        const size_t available = xStreamBufferBytesAvailable(audio_queue);
        if (ending && available == 0) break;
        if (available >= prefill_bytes || ending) playing = true;
        if (playing) {
            const auto bytes = xStreamBufferReceive(audio_queue, block, sizeof(block), 0);
            sent_frames += bytes / frame_bytes;
            if (!ending) missing_frames += (sizeof(block) - bytes) / frame_bytes;
            for (size_t sample = 0; sample < bytes / sizeof(int16_t); sample += 2) {
                const int left = block[sample];
                const int right = block[sample + 1];
                const unsigned abs_left = left < 0 ? -left : left;
                const unsigned abs_right = right < 0 ? -right : right;
                if (abs_left > peak_left) peak_left = abs_left;
                if (abs_right > peak_right) peak_right = abs_right;
                different_frames += left != right;
                audio_hash = (audio_hash << 5 | audio_hash >> 27) ^ uint16_t(left);
                audio_hash = (audio_hash << 5 | audio_hash >> 27) ^ uint16_t(right);
            }
        }
        size_t written = 0;
        if (i2s_channel_write(channel, block, sizeof(block), &written, 100) != ESP_OK || written != sizeof(block)) {
            ++write_errors;
        }
    }
    xTaskNotifyGive(receiver);
    vTaskDelete(nullptr);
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
    while (esp_timer_get_time() < deadline) {
        puts("\nFM1 link ready");
        fflush(stdout);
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
}

bool firmware_update_active() { return false; }

extern "C" void app_main()
{
    const auto* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY || !esp_ota_check_rollback_is_possible()) {
        puts("FM1 link requires a pending OTA boot with a valid rollback image");
        return;
    }
    esp_timer_handle_t deadline;
    esp_timer_create_args_t alarm{};
    alarm.callback = return_to_brain;
    alarm.name = "fm1_link_rollback";
    ESP_ERROR_CHECK(esp_timer_create(&alarm, &deadline));
    ESP_ERROR_CHECK(esp_timer_start_once(deadline, 120000000));

    vTaskDelay(pdMS_TO_TICKS(2500));
    usb_serial_jtag_driver_config_t serial = {.tx_buffer_size = 4096, .rx_buffer_size = 16384};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&serial));
    usb_serial_jtag_vfs_use_driver();
    display::init();
    display::heading("FM-1 USB");
    receiver = xTaskGetCurrentTaskHandle();
    audio_queue = xStreamBufferCreate(buffer_bytes, 1);
    if (!audio_queue ||
        xTaskCreatePinnedToCore(audio_task, "fm1_link_audio", 4096, nullptr, 5, nullptr, 1) != pdPASS ||
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) == 0) {
        return_to_brain(nullptr);
        return;
    }
    start_headphone_codec();
    set_headphone_volume(63);
    unsigned stripes = 0;
    unsigned received_frames = 0;
    unsigned peak_queue = 0;
    bool complete = false;
    bool speaker_requested = false;
    if (!wait_for_host()) goto finished;
    display::text(0, 0, display::width, display::height, {}, 1, 0, 0);
    puts("FM1 link started");
    fflush(stdout);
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
            display::bitmap((display::width - side) / 2, row * stripe_height, side, stripe_height, payload, false);
            ++stripes;
            break;
        case 3:
            complete = length == 0;
            goto finished;
        case 4:
            if (length || row > 1) goto finished;
            speaker_requested = row == 1;
            if (speaker_requested) {
                const auto controls = speaker_controls();
                controls.set(1, -24);
                controls.set(0, unsigned(SpeakerOutput::stereo));
            } else {
                stop_speaker();
            }
            break;
        default:
            goto finished;
        }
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
    const bool speaker_ok = !speaker_requested ||
        (speaker.available && !speaker.fault && speaker.output == SpeakerOutput::stereo);
    const bool ok = complete && received_frames == sent_frames && missing_frames == 0 &&
        write_errors == 0 && stripes > 0 && different_frames > 0 && speaker_ok;
    printf("FM1 link result=%d received_frames=%u sent_frames=%u missing_frames=%u i2s_errors=%u "
           "lcd_stripes=%u peak_queue=%u peak_l=%u peak_r=%u distinct_lr=%u pcm=%08lx speaker=%u speaker_fault=%u\n",
           ok ? 0 : 1, received_frames, sent_frames, missing_frames, write_errors, stripes, peak_queue,
           peak_left, peak_right, different_frames, static_cast<unsigned long>(audio_hash),
           unsigned(speaker.output), unsigned(speaker.fault));
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(1200));
    return_to_brain(nullptr);
}
