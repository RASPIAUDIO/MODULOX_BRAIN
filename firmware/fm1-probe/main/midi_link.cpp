#include "midi_link.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_attr.h"
#include "esp_timer.h"

#include <array>
#include <atomic>
#include <cstring>

namespace midi_link {
namespace {
constexpr uart_port_t port = UART_NUM_2;
constexpr gpio_num_t input_pin = GPIO_NUM_21;
#ifdef FM1_MIDI_TX_GPIO
static_assert(GPIO_IS_VALID_OUTPUT_GPIO(FM1_MIDI_TX_GPIO) && FM1_MIDI_TX_GPIO != input_pin);
constexpr int output_pin = FM1_MIDI_TX_GPIO;
#else
constexpr int output_pin = UART_PIN_NO_CHANGE;
#endif

std::array<uint8_t, 512> pending;
size_t used;
unsigned received, transmitted, dropped;
#ifdef FM1_MIDI_LOOPBACK_TEST
int64_t next_test_message;
bool test_note_held;
std::atomic<uint32_t> test_note_started{0};

void poll_test_message()
{
    const auto now = esp_timer_get_time();
    if (!next_test_message || now < next_test_message) return;
    const char message[] = {char(test_note_held ? 0x80 : 0x90), 60, char(test_note_held ? 0 : 100)};
    if (uart_tx_chars(port, message, sizeof(message)) != sizeof(message)) return;
    if (!test_note_held) test_note_started.store(uint32_t(now), std::memory_order_relaxed);
    next_test_message = test_note_held ? 0 : now + 800000;
    test_note_held = !test_note_held;
}
#endif

void flush_transmit()
{
    if (!used) return;
    const int count = uart_tx_chars(port, reinterpret_cast<const char*>(pending.data()), used);
    if (count <= 0) return;
    used -= count;
    transmitted += count;
    std::memmove(pending.data(), pending.data() + count, used);
}
}

void init()
{
    uart_config_t config{};
    config.baud_rate = 31250;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(port, &config));
    ESP_ERROR_CHECK(uart_set_pin(port, output_pin, input_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(port, 512, 0, 0, nullptr, 0));
#ifdef FM1_MIDI_LOOPBACK_TEST
    ESP_ERROR_CHECK(uart_set_loop_back(port, true));
#endif
}

bool has_output() { return output_pin != UART_PIN_NO_CHANGE; }

void begin()
{
    uart_flush_input(port);
    used = 0;
    received = transmitted = dropped = 0;
#ifdef FM1_MIDI_LOOPBACK_TEST
    next_test_message = esp_timer_get_time() + 3500000;
    test_note_held = false;
    test_note_started.store(0, std::memory_order_relaxed);
#endif
}

bool send(const uint8_t* bytes, size_t count)
{
    if (!has_output() || count == 0 || count > 64) return false;
    if (count > pending.size() - used) {
        dropped += count;
        return true;
    }
    std::memcpy(pending.data() + used, bytes, count);
    used += count;
    return true;
}

void poll()
{
#ifdef FM1_MIDI_LOOPBACK_TEST
    poll_test_message();
#endif
    flush_transmit();
    uint8_t raw[32];
    const int count = uart_read_bytes(port, raw, sizeof(raw), 0);
    if (count <= 0) return;
    constexpr char digits[] = "0123456789abcdef";
    constexpr char tag[] = "FM1 midi=";
    char message[sizeof(tag) + 2 * sizeof(raw)];
    std::memcpy(message, tag, sizeof(tag) - 1);
    size_t written = sizeof(tag) - 1;
    for (int i = 0; i < count; ++i) {
        message[written++] = digits[raw[i] >> 4];
        message[written++] = digits[raw[i] & 15];
    }
    message[written++] = '\n';
    if (usb_serial_jtag_write_bytes(message, written, 0) == int(written)) received += count;
    else dropped += count;
}

void finish()
{
    if (!has_output()) return;
    dropped += used;
    used = 0;
    // Let any bytes already placed in the UART FIFO finish, then release
    // external notes on every channel before another guest starts.
    uart_wait_tx_done(port, pdMS_TO_TICKS(50));
    for (uint8_t channel = 0; channel < 16; ++channel) {
        const char release[] = {char(0xb0 | channel), 123, 0};
        uart_tx_chars(port, release, sizeof(release));
    }
    uart_wait_tx_done(port, pdMS_TO_TICKS(40));
}

unsigned input_bytes() { return received; }
unsigned output_bytes() { return transmitted; }
unsigned dropped_bytes() { return dropped; }
#ifdef FM1_MIDI_LOOPBACK_TEST
uint32_t IRAM_ATTR test_note_at_us() { return test_note_started.load(std::memory_order_relaxed); }
#endif
}
