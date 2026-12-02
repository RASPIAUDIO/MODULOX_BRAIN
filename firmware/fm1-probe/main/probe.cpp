#include "display.h"

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

using PresentFrame = void (*)(const uint16_t*, size_t, bool);
extern "C" int modulox_fm1_probe(const uint8_t*, size_t, unsigned, PresentFrame);

namespace {
constexpr size_t package_size = 610286;
constexpr size_t transfer_chunk = 4096;
constexpr uint32_t exec_caps = MALLOC_CAP_EXEC | MALLOC_CAP_32BIT;
size_t smallest_exec_block_sample = SIZE_MAX;
constexpr uint8_t felucca_sha[32] = {
    0xfd, 0xc3, 0x3a, 0xf1, 0x8a, 0x8a, 0xf6, 0x9a, 0x5c, 0x4a, 0x49, 0x0a, 0xfe, 0x94, 0xe1, 0x16,
    0xa5, 0xb4, 0x86, 0x60, 0x8e, 0xbb, 0x0a, 0x17, 0xec, 0xb6, 0xe5, 0x39, 0xee, 0x3c, 0x4e, 0xbe,
};
constexpr uint8_t felucca_183_sha[32] = {
    0x49, 0xaf, 0x22, 0x4d, 0xb0, 0x1e, 0xb1, 0x13, 0x2b, 0x1f, 0x80, 0xb6, 0x87, 0x88, 0xb6, 0x2d,
    0x94, 0x9a, 0x8d, 0x2d, 0xae, 0x3b, 0x0c, 0xe1, 0x08, 0x38, 0xc5, 0x0b, 0xd4, 0x3e, 0x34, 0xec,
};

bool receive_package(uint8_t* bytes)
{
    usb_serial_jtag_driver_config_t serial = {.tx_buffer_size = 4096, .rx_buffer_size = 8192};
    if (usb_serial_jtag_driver_install(&serial) != ESP_OK) return false;
    usb_serial_jtag_vfs_use_driver();
    size_t offset = 0;
    for (int attempt = 0; attempt < 20 && offset == 0; ++attempt) {
        printf("FM1 load %u\n", unsigned(package_size));
        fflush(stdout);
        const int count = usb_serial_jtag_read_bytes(bytes, 1, pdMS_TO_TICKS(1000));
        if (count > 0) offset += count;
    }
    if (!offset) return false;
    for (size_t limit = transfer_chunk; offset < package_size; limit = std::min(limit + transfer_chunk, package_size)) {
        while (offset < limit) {
            const int count = usb_serial_jtag_read_bytes(bytes + offset, limit - offset, pdMS_TO_TICKS(8000));
            if (count <= 0) return false;
            offset += count;
        }
        printf("FM1 received %u\n", unsigned(offset));
        fflush(stdout);
    }
    uint8_t hash[32];
    return mbedtls_sha256(bytes, package_size, hash, 0) == 0 &&
           (std::memcmp(hash, felucca_sha, sizeof(hash)) == 0 ||
            std::memcmp(hash, felucca_183_sha, sizeof(hash)) == 0);
}

void return_to_brain(void*)
{
    puts("FM1 probe returning to the confirmed Brain image");
    fflush(stdout);
    if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) esp_restart();
}

void draw_guest_frame(const uint16_t* pixels, size_t count, bool inverted)
{
    constexpr int side = 240;
    if (count != side * side) return;
    smallest_exec_block_sample = std::min(smallest_exec_block_sample, heap_caps_get_largest_free_block(exec_caps));
    display::bitmap((display::width - side) / 2, 0, side, side, pixels, inverted);
}
}

extern "C" void app_main()
{
    const auto* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY || !esp_ota_check_rollback_is_possible()) {
        puts("FM1 probe requires a pending OTA boot with a valid rollback image");
        return;
    }

    esp_timer_handle_t deadline;
    esp_timer_create_args_t alarm{};
    alarm.callback = return_to_brain;
    alarm.name = "fm1_probe_rollback";
    ESP_ERROR_CHECK(esp_timer_create(&alarm, &deadline));
    ESP_ERROR_CHECK(esp_timer_start_once(deadline, (FM1_PROBE_SECONDS + 35ULL) * 1000000));

    uint32_t flash = 0;
    if (esp_flash_get_size(nullptr, &flash) != ESP_OK || flash != 32 * 1024 * 1024 ||
        !esp_psram_is_initialized() || esp_psram_get_size() != 16 * 1024 * 1024) {
        puts("FM1 probe requires Modulox 32/16 MiB");
        return_to_brain(nullptr);
        return;
    }

    // Give the host time to enumerate the USB Serial/JTAG console.
    vTaskDelay(pdMS_TO_TICKS(3500));
    display::init();
    display::heading("FM-1 probe");
    auto* package = static_cast<uint8_t*>(heap_caps_malloc(package_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!package || !receive_package(package)) {
        puts("FM1 probe could not receive the verified Felucca package");
        return_to_brain(nullptr);
        return;
    }
    printf("FM1 probe slot=%s PSRAM=%u package_bytes=%u\n", running->label,
           unsigned(esp_psram_get_size()), unsigned(package_size));
    printf("FM1 probe budget_s=%u\n", unsigned(FM1_PROBE_SECONDS));
    fflush(stdout);
    const int result = modulox_fm1_probe(package, package_size, FM1_PROBE_SECONDS, draw_guest_frame);
    heap_caps_free(package);
    if (smallest_exec_block_sample != SIZE_MAX) {
        printf("FM1 probe exec_heap_min=%u smallest_largest_exec_block_at_draw=%u\n",
               unsigned(heap_caps_get_minimum_free_size(exec_caps)), unsigned(smallest_exec_block_sample));
    }
    printf("FM1 probe result=%d min_internal=%u min_psram=%u min_stack_bytes=%u\n", result,
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)),
           unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(900));
    return_to_brain(nullptr);
}
