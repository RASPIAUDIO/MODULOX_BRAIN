/* SPDX-License-Identifier: GPL-3.0-only */
#include "panel_usb.h"
#include "board_profile_config.h"
#include "display.h"
#include "modulox.h"

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <array>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <string_view>

namespace {
QueueHandle_t events;
esp_timer_handle_t deadline;
std::atomic<bool> ready;
std::atomic<unsigned> audio_peak;
std::atomic<unsigned> audio_blocks;
std::atomic<unsigned> parallel_blocks, late_blocks;
bool pending;

bool send_bytes(const void* data, size_t size)
{
    auto* bytes = static_cast<const uint8_t*>(data);
    while (size) {
        const int sent = usb_serial_jtag_write_bytes(bytes, std::min(size, size_t{1024}), pdMS_TO_TICKS(80));
        if (sent <= 0) return false;
        bytes += sent;
        size -= sent;
    }
    return true;
}

void reply(std::string_view text) { send_bytes(text.data(), text.size()); }

void body(const void* bytes, unsigned size)
{
    char header[28];
    const int length = std::snprintf(header, sizeof header, "FL OK %u\n", size);
    if (send_bytes(header, length) && size) send_bytes(bytes, size);
}

void info()
{
    char digest[65]{};
    char json[512];
    const auto* app = esp_app_get_description();
    for (unsigned i = 0; i < 32; ++i) std::snprintf(digest + 2 * i, 3, "%02x", app->app_elf_sha256[i]);
    const int size = std::snprintf(json, sizeof json,
        "{\"version\":\"%s\",\"buildId\":\"%s\",\"mode\":\"felucca\",\"model\":\"modulox-brain-s3-32m16m\","
        "\"ready\":%s,\"pendingVerify\":%s,\"blocks\":%u,\"peak\":%u,\"i2sErrors\":%u,\"underruns\":%u,\"jackLevel\":%d,"
        "\"parallelBlocks\":%u,\"renderLate\":%u}",
        app->version, digest, ready.load() ? "true" : "false", pending ? "true" : "false",
        audio_blocks.load(), audio_peak.load(), unsigned(hw_audio_errors()), unsigned(hw_audio_underruns()), hw_jack_level(),
        parallel_blocks.load(std::memory_order_relaxed), late_blocks.load(std::memory_order_relaxed));
    body(json, size);
}

bool take_word(std::string_view& args, std::string_view& word)
{
    if (args.empty()) return false;
    const auto end = args.find(' ');
    word = args.substr(0, end);
    args = end == args.npos ? std::string_view{} : args.substr(end + 1);
    return !word.empty();
}

template <typename Number>
bool number(std::string_view& args, Number& value)
{
    std::string_view word;
    if (!take_word(args, word)) return false;
    const auto parsed = std::from_chars(word.data(), word.data() + word.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == word.data() + word.size();
}

bool valid(FeluccaEvent e)
{
    switch (e.kind) {
    case 'K': return e.a >= 0 && e.a < 14 && (e.b == 0 || e.b == 1) && e.c == 0;
    case 'N': return e.a >= 0 && e.a < 27 && (e.b == 0 || e.b == 1) && e.c == 0;
    case 'E': return e.a >= 0 && e.a < 7 && e.b >= -32 && e.b <= 32 && e.c == 0;
    case 'V': return e.a >= 0 && e.a <= 1023 && e.b == 0 && e.c == 0;
    case 'J': return e.a >= 0 && e.a <= FELUCCA_JACK_MAX && e.b == 0 && e.c == 0;
    case 'S': return e.a >= 0 && e.a <= 3 && e.b >= -60 && e.b <= 0 && e.c == 0;
    case 'M': return (e.a >= 0x80 && e.a <= 0xef && e.b >= 0 && e.b <= 127 && e.c >= 0 && e.c <= 127) ||
        ((e.a == 0xf8 || e.a == 0xfa || e.a == 0xfb || e.a == 0xfc) && e.b == 0 && e.c == 0);
    case 'H':
    case 'R': return e.a == 0 && e.b == 0 && e.c == 0;
    default: return false;
    }
}

void back()
{
    if (!esp_ota_check_rollback_is_possible()) {
        reply("FL ERR rollback\n");
        return;
    }
    body(nullptr, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK) esp_restart();
}

void handle(std::string_view line)
{
    if (line == "FLINFO") {
        info();
    } else if (line == "FLACCEPT") {
        if (!ready.load() || !audio_blocks.load() || hw_audio_errors()) {
            reply("FL ERR startup\n");
        } else if (pending && esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) {
            reply("FL ERR confirm\n");
        } else {
            if (pending) esp_timer_stop(deadline);
            pending = false;
            body(nullptr, 0);
        }
    } else if (line == "FLRETURN") {
        back();
    } else if (line.starts_with("FLSCREEN ")) {
        auto args = line.substr(9);
        uint32_t since;
        unsigned band;
        static std::array<char, 6 + 2 * (1 + display::width * display::mirror_band_height * 2)> screen;
        if (!number(args, since) || !number(args, band) || !args.empty()) {
            reply("FL ERR screen\n");
            return;
        }
        const unsigned size = display::read_mirror(since, band, screen);
        if (size) body(screen.data(), size);
        else reply("FL ERR screen\n");
    } else if (line.starts_with("FLEVENT ")) {
        auto args = line.substr(8);
        std::string_view kind;
        FeluccaEvent event{};
        if (!take_word(args, kind) || kind.size() != 1 || !number(args, event.a) ||
            !number(args, event.b) || !number(args, event.c) || !args.empty()) {
            reply("FL ERR event\n");
            return;
        }
        event.kind = kind.front();
        if (!ready.load() || !valid(event) || xQueueSend(events, &event, pdMS_TO_TICKS(30)) != pdTRUE) {
            reply("FL ERR event\n");
        } else body(nullptr, 0);
    } else reply("FL ERR command\n");
}

void usb_task(void*)
{
    char line[96];
    uint8_t buffer[96];
    unsigned used = 0;
    bool overflow = false;
    TickType_t held_since = 0;
    bool holding = false;
    for (;;) {
        const int count = usb_serial_jtag_read_bytes(buffer, sizeof buffer, pdMS_TO_TICKS(20));
        for (int i = 0; i < count; ++i) {
            const char byte = static_cast<char>(buffer[i]);
            if (byte == '\n') {
                if (!overflow && used) handle({line, used});
                used = 0;
                overflow = false;
            } else if (byte != '\r') {
                if (used == sizeof line) overflow = true;
                else line[used++] = byte;
            }
        }
        if (!gpio_get_level(GPIO_NUM_12) && !gpio_get_level(GPIO_NUM_38)) {
            const auto now = xTaskGetTickCount();
            if (!holding) held_since = now;
            holding = true;
            if (now - held_since >= pdMS_TO_TICKS(2000)) back();
        } else holding = false;
    }
}
}

bool start_panel_usb(esp_timer_handle_t first_boot_deadline)
{
    deadline = first_boot_deadline;
    pending = deadline != nullptr;
    events = xQueueCreate(48, sizeof(FeluccaEvent));
    return events && xTaskCreatePinnedToCore(usb_task, "felucca_usb", 4608, nullptr, 4, nullptr, 0) == pdPASS;
}

extern "C" int hw_next_event(FeluccaEvent* event)
{
    return xQueueReceive(events, event, 0) == pdTRUE;
}

extern "C" void hw_panel_ready() { ready.store(true); }

extern "C" void hw_audio_meter(unsigned peak, unsigned parallel, unsigned late)
{
    audio_peak.store(peak, std::memory_order_relaxed);
    audio_blocks.fetch_add(1, std::memory_order_relaxed);
    parallel_blocks.store(parallel, std::memory_order_relaxed);
    late_blocks.store(late, std::memory_order_relaxed);
}
