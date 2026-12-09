#include "patch_usb.h"
#include "audio_output.h"
#include "controls.h"
#include "display.h"
#include "runtime_diagnostics.h"
#include "sample_store.h"
#include "sequence_store.h"
#include "firmware_update.h"
#include "resource_info.h"
#include "catalog_writer.h"

#include <charconv>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>
#include <string>
#include <utility>

#include "cJSON.h"
#include "freertos/task.h"
#if CONFIG_IDF_TARGET_ESP32P4
#include "driver/uart.h"
#else
#include "tusb.h"
#endif

void post_serial_midi(uint8_t status, uint8_t data1, uint8_t data2);

namespace {

char command[160];
unsigned command_length = 0;
bool command_overflow = false;
#if !CONFIG_IDF_TARGET_ESP32P4
bool cdc_was_connected = false;
#endif
constexpr unsigned header_space = 16;
alignas(4) char response[header_space + 24576 + 1];
unsigned response_length = 0;
unsigned sent = 0;
char upload_key[user_key_length + 1];
WaveKey wave_upload_key;
TickType_t sequence_activity=0;
enum class Upload { patch, wave, sample_chunk, sample_name, sequence_chunk, firmware_chunk };
unsigned firmware_offset = 0;
Upload upload_kind = Upload::patch;
unsigned upload_size = 0;
unsigned uploaded = 0;
TickType_t last_upload_byte = 0;

unsigned read_transport(char* data, unsigned size)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return std::max(uart_read_bytes(UART_NUM_0, data, size, 0), 0);
#else
    return tud_cdc_read(data, size);
#endif
}

void flush_input()
{
#if CONFIG_IDF_TARGET_ESP32P4
    uart_flush_input(UART_NUM_0);
#else
    tud_cdc_read_flush();
#endif
}

unsigned write_transport(const char* data, unsigned size)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return std::max(uart_tx_chars(UART_NUM_0, data, size), 0);
#else
    const unsigned written = tud_cdc_write(data, size);
    tud_cdc_write_flush();
    return written;
#endif
}

void reply(const char* message)
{
    sent = 0;
    response_length = std::strlen(message);
    std::memcpy(response, message, response_length);
}

void send_body(unsigned size)
{
    const int header = std::snprintf(response, header_space, "OK %u\n", size);
    std::memmove(response + header, response + header_space, size);
    response_length = header + size;
    sent = 0;
}

bool parse_number(std::string_view value, unsigned& number)
{
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
    return error == std::errc{} && end == value.data() + value.size();
}

bool describe_parameters(cJSON* parent, ModuleParameters module)
{
    cJSON* parameters = cJSON_AddArrayToObject(parent, "parameters");
    if (!parameters) {
        return false;
    }
    for (const auto& parameter : module.parameters) {
        cJSON* item = cJSON_CreateObject();
        if (!cJSON_AddItemToArray(parameters, item)) {
            cJSON_Delete(item);
            return false;
        }
        if (!cJSON_AddStringToObject(item, "name", parameter.name) ||
            !cJSON_AddNumberToObject(item, "min", parameter.minimum) ||
            !cJSON_AddNumberToObject(item, "max", parameter.maximum) ||
            !cJSON_AddNumberToObject(item, "step", parameter.step) ||
            !cJSON_AddNumberToObject(item, "initial", parameter.initial) ||
            !cJSON_AddStringToObject(item, "unit", parameter.unit)) {
            return false;
        }
        if (!parameter.choices.empty()) {
            cJSON* choices = cJSON_AddArrayToObject(item, "choices");
            if (!choices) {
                return false;
            }
            for (const char* choice : parameter.choices) {
                cJSON* label = cJSON_CreateString(choice);
                if (!cJSON_AddItemToArray(choices, label)) {
                    cJSON_Delete(label);
                    return false;
                }
            }
        }
    }
    return true;
}

bool add_port(cJSON* module, const char* field, const char* name)
{
    // Missing port lists and empty port lists are equivalent in the editor.
    auto* ports = cJSON_GetObjectItemCaseSensitive(module, field);
    if (!ports) ports = cJSON_AddArrayToObject(module, field);
    if (!ports) return false;
    auto* label = cJSON_CreateString(name);
    if (cJSON_AddItemToArray(ports, label)) return true;
    cJSON_Delete(label);
    return false;
}

bool describe_modulation(cJSON* parent, int slot)
{
    for (const auto& port : modulation_inputs) {
        if (port.slot == slot && !add_port(parent, "modulationInputs", port.name)) return false;
    }
    return true;
}

bool describe_midi_ports(cJSON* type, int slot)
{
    const bool source = midi_source(slot);
    for (unsigned i = 0; i < std::size(midi_ports); ++i) {
        if ((source || midi_input(slot, i)) &&
            !add_port(type, source ? "midiOutputs" : "midiInputs", midi_ports[i])) return false;
    }
    return true;
}

bool describe_control_ports(cJSON* type, int slot)
{
    for (unsigned input = 0; input < std::size(control_ports); ++input) {
        if (control_input(slot, input) &&
            !add_port(type, input == cv_value ? "cvInputs" : "triggerInputs", control_ports[input])) return false;
    }
    if (clock_module(slot)) {
        for (const char* output : event_ports) {
            if (!add_port(type, "triggerOutputs", output)) return false;
        }
    }
    return true;
}

bool build_catalog(PatchStore::Modules modules, ModuleParameters settings, const SampleStore& samples)
{
    const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(cJSON_CreateObject(), cJSON_Delete);
    cJSON* types = cJSON_AddArrayToObject(root.get(), "modules");
    cJSON* options = cJSON_AddObjectToObject(root.get(), "settings");
    cJSON* output = cJSON_AddObjectToObject(root.get(), "output");
    cJSON* firmware = cJSON_AddObjectToObject(root.get(), "firmware");
    if (!firmware || !firmware_info(firmware)) return false;
    if (display::mirror_available()) {
        auto* screen = cJSON_AddObjectToObject(root.get(), "screenMirror");
        if (!screen || !cJSON_AddNumberToObject(screen, "width", display::width) ||
            !cJSON_AddNumberToObject(screen, "height", display::height) ||
            !cJSON_AddNumberToObject(screen, "bandHeight", display::mirror_band_height)) return false;
    }
    if (!types || !options || !output || !describe_parameters(options, settings) ||
        !describe_modulation(output, output_slot) ||
        !cJSON_AddBoolToObject(root.get(), "midiLearn", true) ||
        !cJSON_AddBoolToObject(root.get(), "patchManagement", true) ||
        !cJSON_AddBoolToObject(root.get(), "patchCategories", true) ||
        !cJSON_AddBoolToObject(root.get(), "clockRouting", true) ||
          !cJSON_AddBoolToObject(root.get(), "vaExpansion", true) ||
        !cJSON_AddBoolToObject(root.get(), "stereoGraph", true) ||
        !cJSON_AddBoolToObject(root.get(), "fm4", true) ||
        !cJSON_AddBoolToObject(root.get(), "reverb", true) ||
        !cJSON_AddBoolToObject(root.get(), "resourceTelemetry", true) ||
        !cJSON_AddBoolToObject(root.get(), "simpleEffects", true) ||
        !cJSON_AddBoolToObject(root.get(), "tb303", true) ||
        !cJSON_AddBoolToObject(root.get(), "audioInput", board_has_audio_input) ||
        !cJSON_AddBoolToObject(root.get(), "modulationEffects", true) ||
        !cJSON_AddBoolToObject(root.get(), "sequencers", true) ||
        !cJSON_AddNumberToObject(root.get(), "maxSequenceBytes", max_sequence_bytes) ||
        !cJSON_AddNumberToObject(output, "inputChannels", 2) ||
        !cJSON_AddNumberToObject(root.get(), "maxPatches", max_patches) ||
        !cJSON_AddNumberToObject(root.get(), "maxBytes", max_patch_bytes) ||
        !cJSON_AddNumberToObject(root.get(), "maxWaves", max_patch_waves)) {
        return false;
    }
    if (!cJSON_AddStringToObject(root.get(), "sampleStatus", samples.status()) ||
        !cJSON_AddBoolToObject(root.get(), "sampleNames", true) ||
        !cJSON_AddBoolToObject(root.get(), "sampleLibrary", true) ||
        !cJSON_AddBoolToObject(root.get(), "samplePreview", true) ||
        !cJSON_AddBoolToObject(root.get(), "sampleDeletion", true) ||
        !cJSON_AddBoolToObject(root.get(), "audioRecording", true) ||
        !cJSON_AddNumberToObject(root.get(), "maxRecordingSeconds", 5) ||
        (samples.available() && !cJSON_AddNumberToObject(root.get(), "maxSampleBytes", max_sample_bytes))) return false;
    CatalogWriter writer(response + header_space, sizeof(response) - header_space);
    for (const auto slot : {oscillator, filter, envelope, mixer, lfo, env1, midi, disto, delay, sampler, granulizer,
                             clock1, arp, sample_hold, random1, gain_offset, slew, noise, sub, vca, ring_mod, wavefolder,
                             pan, chorus, rotary, stereo_join, mono_down, stereo_mix, fm4, reverb, decimator, bitcrusher, compressor, tb303, audio_input, phaser, flanger, midi_file, step_seq, euclidean}) {
        cJSON* type = cJSON_CreateObject();
        if (!cJSON_AddItemToArray(types, type)) {
            cJSON_Delete(type);
            return false;
        }
        if (!cJSON_AddStringToObject(type, "type", patch_module_types[slot]) ||
            !cJSON_AddNumberToObject(type, "limit", module_limit(slot)) ||
            !cJSON_AddNumberToObject(type, "inputs", patch_module_inputs[slot]) ||
            !cJSON_AddNumberToObject(type, "inputChannels", (slot == audio_input || slot == step_seq) ? 0 : stereo_input(slot) ? 2 : 1) ||
            !cJSON_AddNumberToObject(type, "outputChannels", stereo_output(slot) ? 2 : 1) ||
            !describe_parameters(type, modules[slot]) || !describe_modulation(type, slot) ||
            !describe_midi_ports(type, slot) || !describe_control_ports(type, slot) ||
            (!audio_source(slot) && !cJSON_AddBoolToObject(type, "controlOutput", true)) ||
            ((slot == audio_input || slot == step_seq) && !cJSON_AddBoolToObject(type, "sharedSource", true)) ||
            (shared_effect(slot) && !cJSON_AddBoolToObject(type, "sharedEffect", true))) {
            return false;
        }
        if (slot == stereo_join) {
            auto* labels = cJSON_AddArrayToObject(type, "inputLabels");
            if (!labels) return false;
            for (const char* name : {"L / Mono", "R"}) {
                auto* label = cJSON_CreateString(name);
                if (!cJSON_AddItemToArray(labels, label)) { cJSON_Delete(label); return false; }
            }
        }
        if (!writer.append(type)) return false;
        cJSON_Delete(cJSON_DetachItemFromArray(types, 0));
    }
    cJSON_DeleteItemFromObjectCaseSensitive(root.get(), "modules");
    if (!writer.finish(root.get())) return false;
    send_body(writer.size());
    return true;
}

void begin_upload(unsigned bytes, Upload kind)
{
    upload_size = bytes;
    upload_kind = kind;
    uploaded = 0;
    last_upload_byte = xTaskGetTickCount();
    reply("READY\n");
}

void make_response(PatchStore& patches, PatchStore::Modules modules, const WaveStore& waves, SampleStore& samples,
                   bool (*prune_waves)(), SampleDeleteStatus (*delete_sample)(const char*), std::string_view line)
{
    sent = 0;
    const auto update_reply = [](const char* error) {
        if (!error) reply("OK 0\n");
        else { response_length = std::snprintf(response, sizeof(response), "ERR %s\n", error); sent = 0; }
    };
    if (line == "FWINFO") {
        const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> info(cJSON_CreateObject(), cJSON_Delete);
        if (!info || !firmware_info(info.get()) || !cJSON_PrintPreallocated(info.get(), response + header_space, sizeof(response) - header_space, false)) reply("ERR firmware-storage\n");
        else send_body(std::strlen(response + header_space));
        return;
    }
    if (line.starts_with("MIDI ")) {
        const auto bytes = line.substr(5);
        const auto first = bytes.find(' ');
        const auto second = first == std::string_view::npos ? first : bytes.find(' ', first + 1);
        unsigned status, data1, data2;
        if (second != std::string_view::npos &&
            parse_number(bytes.substr(0, first), status) && status >= 0x80 && status <= 0xbf &&
            parse_number(bytes.substr(first + 1, second - first - 1), data1) && data1 < 128 &&
            parse_number(bytes.substr(second + 1), data2) && data2 < 128) {
            post_serial_midi(status, data1, data2);
            reply("OK 0\n");
        } else reply("ERR midi-invalid\n");
        return;
    }
    if (line.starts_with("MIDIBLOCK ")) {
        if (firmware_update_active()) reply("ERR firmware-busy\n");
        else if (line == "MIDIBLOCK 32" || line == "MIDIBLOCK 128")
            reply(set_midi_control_frames(line == "MIDIBLOCK 32" ? 32 : 128) ? "OK 0\n" : "ERR storage\n");
        else reply("ERR midi-block-invalid\n");
        return;
    }
    if (line == "AUDIOBENCH") {
        const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> info(cJSON_CreateObject(), cJSON_Delete);
        if (!firmware_update_active() && info && audio_memory_benchmark(info.get()) &&
            cJSON_PrintPreallocated(info.get(), response + header_space, sizeof(response) - header_space, false))
            send_body(std::strlen(response + header_space));
        else reply("ERR audio-bench-unavailable\n");
        return;
    }
    if (line == "RESOURCES") {
        const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> info(cJSON_CreateObject(), cJSON_Delete);
        if (!info || !resource_info(info.get()) || !cJSON_PrintPreallocated(info.get(), response + header_space, sizeof(response) - header_space, false)) reply("ERR storage\n");
        else send_body(std::strlen(response + header_space));
        return;
    }
    if (line == "FWABORT") { firmware_update_abort(); reply("OK 0\n"); return; }
    if (line == "FWEND") { update_reply(firmware_update_finish()); return; }
    if (line == "FWROLLBACK") { update_reply(firmware_request_rollback()); return; }
    if (line.starts_with("FWBEGIN ")) {
        const auto args = line.substr(8); const auto split = args.find(' '); unsigned size;
        if (samples.writing()) { reply("ERR sample-busy\n"); return; }
        if (split == std::string_view::npos || !parse_number(args.substr(0, split), size) || args.size() - split - 1 != 64) { reply("ERR firmware-invalid\n"); return; }
        char hash[65]{}; std::memcpy(hash, args.data() + split + 1, 64);
        update_reply(firmware_update_begin(size, hash)); return;
    }
    if (line.starts_with("FWCHUNK ")) {
        const auto args = line.substr(8); const auto split = args.find(' '); unsigned size;
        if (!firmware_update_active() || split == std::string_view::npos || !parse_number(args.substr(0, split), firmware_offset) ||
            !parse_number(args.substr(split + 1), size) || !size || size > 4096) { reply("ERR firmware-invalid\n"); return; }
        begin_upload(size, Upload::firmware_chunk); return;
    }
    if (firmware_update_active()) { reply("ERR firmware-busy\n"); return; }
    if (line.starts_with("SCREEN ")) {
        const auto args = line.substr(7);
        const auto split = args.find(' ');
        unsigned since = 0, first_band = 0;
        if (split == std::string_view::npos || !parse_number(args.substr(0, split), since) ||
            !parse_number(args.substr(split + 1), first_band)) { reply("ERR screen-invalid\n"); return; }
        const unsigned size = display::read_mirror(since, first_band, std::span{response}.subspan(header_space));
        if (size) send_body(size);
        else reply("ERR screen-invalid\n");
        return;
    }
    if (line.starts_with("UIKEY ")) {
        using enum PanelInput;
        constexpr std::pair<std::string_view, PanelInput> keys[] = {
            {"left", left}, {"center", center}, {"right", right}, {"menu", menu},
            {"push", encoder_press}, {"cw", clockwise}, {"ccw", counterclockwise},
        };
        const auto key = line.substr(6);
        for (const auto& [name, input] : keys) {
            if (key != name) continue;
            reply(display::mirror_available() && post_control_input(input) ? "OK 0\n" : "ERR screen-busy\n");
            return;
        }
        reply("ERR screen-invalid\n");
        return;
    }
    if (line.starts_with("DELETE ")) {
        const std::string filename(line.substr(7));
        reply(patches.remove(filename.c_str()) ? "OK 0\n" : "ERR storage\n");
        return;
    }
    if (line == "DIAG") {
        response_length = format_runtime_diagnostics(response, sizeof(response));
        return;
    }
    if (line == "LIST") {
        const unsigned count = patches.count();
        response_length = std::snprintf(response, sizeof(response), "OK %u\n", count);
        for (unsigned index = 0; index < count; ++index) {
            PatchEntry entry;
            if (!patches.entry(index, entry)) {
                reply("ERR\n");
                return;
            }
            response_length += std::snprintf(response + response_length,
                sizeof(response) - response_length, "%u %s\n", index, entry.file);
        }
        return;
    }
    if (line == "CATALOG") {
        if (!build_catalog(modules, patches.settings(), samples)) {
            reply("ERR\n");
        }
        return;
    }
    if (line.starts_with("SDELETE ") || line.starts_with("SPREVIEW ")) {
        const auto id = line.substr(line.find(' ') + 1);
        if (!valid_wave_key(id)) { reply("ERR sample-invalid\n"); return; }
        WaveKey key{}; std::memcpy(key.data(), id.data(), id.size());
        if (line.starts_with("SDELETE ")) {
            const auto result = delete_sample ? delete_sample(key.data()) : SampleDeleteStatus::error;
            switch (result) {
                case SampleDeleteStatus::deleted: reply("OK 0\n"); break;
                case SampleDeleteStatus::in_use: reply("ERR sample-in-use\n"); break;
                case SampleDeleteStatus::busy: reply("ERR sample-busy\n"); break;
                default: reply("ERR sample-storage\n"); break;
            }
        } else {
            unsigned frames = 0;
            auto* peaks = reinterpret_cast<SamplePeak*>(response + header_space + 4);
            if (!samples.preview(key.data(), std::span<SamplePeak, sample_preview_points>{peaks, sample_preview_points}, frames)) {
                reply("ERR sample-missing\n"); return;
            }
            const uint32_t length = frames;
            std::memcpy(response + header_space, &length, sizeof(length));
            send_body(4 + sample_preview_points * sizeof(SamplePeak));
        }
        return;
    }
    if (line.starts_with("SLIST ")) {
        unsigned offset = 0;
        if (!parse_number(line.substr(6), offset)) { reply("ERR sample-invalid\n"); return; }
        const auto keys = samples.keys();
        if (offset > keys.size()) { reply("ERR sample-invalid\n"); return; }
        const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(cJSON_CreateObject(), cJSON_Delete);
        auto* items = root ? cJSON_AddArrayToObject(root.get(), "items") : nullptr;
        if (!items) { reply("ERR sample-storage\n"); return; }
        const unsigned end = std::min<unsigned>(keys.size(), offset + 32);
        for (unsigned i = offset; i < end; ++i) {
            std::array<char, 32> name{};
            if (!samples.read_name(keys[i].data(), name)) std::strcpy(name.data(), keys[i].data());
            auto* item = cJSON_CreateObject();
            if (!cJSON_AddItemToArray(items, item)) { cJSON_Delete(item); reply("ERR sample-storage\n"); return; }
            if (!cJSON_AddStringToObject(item, "id", keys[i].data()) ||
                !cJSON_AddStringToObject(item, "name", name.data()) ||
                !cJSON_AddNumberToObject(item, "bytes", samples.size(keys[i].data()))) { reply("ERR sample-storage\n"); return; }
        }
        if ((end < keys.size() ? !cJSON_AddNumberToObject(root.get(), "next", end) :
                !cJSON_AddNullToObject(root.get(), "next")) ||
            !cJSON_PrintPreallocated(root.get(), response + header_space, sizeof(response) - header_space, false)) {
            reply("ERR sample-storage\n"); return;
        }
        send_body(std::strlen(response + header_space));
        return;
    }
    if(line=="QABORT"){sequence_store().abort();reply("OK 0\n");return;}
    if (line == "QCOMMIT") {
        const bool ok=sequence_store().commit(); if(!ok)sequence_store().abort();
        reply(ok?"OK 0\n":"ERR sequence-storage\n"); return;
    }
    if(line.starts_with("QCHUNK ")) {
        unsigned n=0;
        if(parse_number(line.substr(7),n)&&n&&n<=sample_chunk_bytes){begin_upload(n,Upload::sequence_chunk);return;}
        reply("ERR sequence-invalid\n");return;
    }
    if(line.starts_with("QHAS ")||line.starts_with("QBEGIN ")||line.starts_with("QGET ")) {
        const auto args=line.substr(line.find(' ')+1); const auto id=args.substr(0,wave_key_size);
        if(!valid_wave_key(id)){reply("ERR sequence-invalid\n");return;}
        WaveKey key{};std::memcpy(key.data(),id.data(),id.size());
        if(line.starts_with("QHAS ")&&args.size()==wave_key_size){SequenceData checked;reply(sequence_store().load(key.data(),checked)?"OK 1\n":"OK 0\n");return;}
        unsigned n=0;
        if(args.size()>wave_key_size+1&&args[wave_key_size]==' '&&parse_number(args.substr(wave_key_size+1),n)) {
            if(line.starts_with("QBEGIN ")){sequence_activity=xTaskGetTickCount();reply(samples.available()&&!samples.writing()&&sequence_store().begin(key.data(),n)?"OK 0\n":"ERR sequence-storage\n");return;}
            const int count=sequence_store().read(key.data(),n,{response+header_space,sample_chunk_bytes});
            if(count>=0)send_body(count);else reply("ERR sequence-missing\n");return;
        }
        reply("ERR sequence-invalid\n");return;
    }
    if (line == "SCOMMIT") {
        const bool result = samples.commit();
        if (!result) samples.abort();
        reply(result ? "OK 0\n" : "ERR sample-storage\n");
        return;
    }
    if (line.starts_with("SCHUNK ")) {
        unsigned bytes = 0;
        if (parse_number(line.substr(7), bytes) && bytes && bytes <= sample_chunk_bytes) {
            begin_upload(bytes, Upload::sample_chunk);
            return;
        }
    }
    if (line.starts_with("SHAS ") || line.starts_with("SBEGIN ") || line.starts_with("SGET ") ||
        line.starts_with("SNAME ")) {
        const auto args = line.substr(line.find(' ') + 1);
        const auto id = args.substr(0, wave_key_size);
        if (!valid_wave_key(id)) {
            reply("ERR sample-invalid\n");
            return;
        }
        WaveKey key{};
        std::memcpy(key.data(), id.data(), id.size());
        if (line.starts_with("SHAS ") && args.size() == wave_key_size) {
            reply(samples.size(key.data()) ? "OK 1\n" : "OK 0\n");
            return;
        }
        unsigned number = 0;
        if (args.size() > wave_key_size + 1 && args[wave_key_size] == ' ' &&
            parse_number(args.substr(wave_key_size + 1), number)) {
            if (line.starts_with("SBEGIN ")) {
                reply(samples.begin(key.data(), number) ? "OK 0\n" : "ERR sample-storage\n");
                return;
            }
            if (line.starts_with("SGET ")) {
                const int count = samples.read(key.data(), number, {response + header_space, sample_chunk_bytes});
                if (count >= 0) send_body(count);
                else reply("ERR sample-missing\n");
                return;
            }
            if (line.starts_with("SNAME ") && number && number <= 31) {
                wave_upload_key = key;
                begin_upload(number, Upload::sample_name);
                return;
            }
        }
        reply("ERR sample-invalid\n");
        return;
    }
    if (line == "WGC") {
        reply(prune_waves() ? "OK 0\n" : "ERR wave-storage\n");
        return;
    }
    if (line.starts_with("WHAS ") || line.starts_with("WGET ") || line.starts_with("WPUT ")) {
        const auto key = line.substr(5);
        if (!valid_wave_key(key)) {
            reply("ERR wave-invalid\n");
            return;
        }
        WaveKey cache_key{};
        std::memcpy(cache_key.data(), key.data(), key.size());
        if (line.starts_with("WHAS")) {
            reply(waves.contains(cache_key.data()) ? "OK 1\n" : "OK 0\n");
        } else if (line.starts_with("WGET")) {
            WaveData data;
            if (!waves.read(cache_key.data(), data)) {
                reply("ERR wave-missing\n");
                return;
            }
            std::memcpy(response + header_space, &data, sizeof(data));
            send_body(sizeof(data));
        } else {
            wave_upload_key = cache_key;
            begin_upload(sizeof(WaveData), Upload::wave);
        }
        return;
    }
    if (line.starts_with("GET ")) {
        unsigned index = 0;
        if (parse_number(line.substr(4), index)) {
            const int size = patches.read(index, {response + header_space,
                                                  max_patch_bytes + 1});
            if (size >= 0) {
                send_body(size);
                return;
            }
        }
    }
    if (line.starts_with("PUT ") && line.find(' ', 4) != std::string_view::npos) {
        const auto separator = line.find(' ', 4);
        const std::string_view key = line.substr(4, separator - 4);
        unsigned size = 0;
        if (((key.size() == user_key_length && key.front() == 'u') ||
             (key.size() == 9 && key.front() == 'f')) && key.substr(1).find_first_not_of("0123456789abcdef") ==
                                     std::string_view::npos &&
            parse_number(line.substr(separator + 1), size) &&
            size > 0 && size <= max_patch_bytes) {
            std::memcpy(upload_key, key.data(), key.size());
            upload_key[key.size()] = '\0';
            begin_upload(size, Upload::patch);
            return;
        }
    }
    reply("ERR\n");
}

void receive_upload(PatchStore& patches, PatchStore::Modules modules, WaveStore& waves, SampleStore& samples)
{
    const auto now = xTaskGetTickCount();
    if (now - last_upload_byte >= pdMS_TO_TICKS(3000)) {
        flush_input();
        upload_size = 0;
        samples.abort();
        sequence_store().abort();
        firmware_update_abort();
        reply("ERR timeout\n");
        return;
    }
    const auto received = read_transport(response + uploaded, upload_size - uploaded);
    if (received) {
        last_upload_byte = now;
        uploaded += received;
    }
    if (uploaded != upload_size) {
        return;
    }
    if (upload_kind == Upload::firmware_chunk) {
        const char* error = firmware_update_write(firmware_offset, {response, upload_size});
        upload_size = 0;
        if (!error) reply("OK 0\n");
        else { response_length = std::snprintf(response, sizeof(response), "ERR %s\n", error); sent = 0; }
        return;
    }
    if (upload_kind == Upload::sample_name) {
        const bool result = samples.write_name(wave_upload_key.data(), {response, upload_size});
        upload_size = 0;
        reply(result ? "OK 0\n" : "ERR sample-storage\n");
        return;
    }
    if(upload_kind==Upload::sequence_chunk) {
        sequence_activity=xTaskGetTickCount();
        const bool ok=sequence_store().append({response,upload_size});if(!ok)sequence_store().abort();
        upload_size=0;reply(ok?"OK 0\n":"ERR sequence-storage\n");return;
    }
    if (upload_kind == Upload::sample_chunk) {
        const bool result = samples.append({response, upload_size});
        if (!result) samples.abort();
        upload_size = 0;
        reply(result ? "OK 0\n" : "ERR sample-storage\n");
        return;
    }
    if (upload_kind == Upload::wave) {
        const auto result = waves.write(wave_upload_key.data(), {response, upload_size});
        upload_size = 0;
        switch (result) {
            case WaveStore::ok: reply("OK 0\n"); break;
            case WaveStore::full: reply("ERR wave-full\n"); break;
            case WaveStore::invalid: reply("ERR wave-invalid\n"); break;
            case WaveStore::storage: reply("ERR wave-storage\n"); break;
        }
        return;
    }
    response[upload_size] = '\0';
    const int index = patches.save(upload_key, {response, upload_size + 1}, modules);
    upload_size = 0;
    if (index >= 0) {
        sent = 0;
        response_length = std::snprintf(response, sizeof(response), "OK %d\n", index);
    } else if (index == PatchStore::invalid) {
        reply("ERR invalid\n");
    } else if (index == PatchStore::full) {
        reply("ERR full\n");
    } else {
        reply("ERR storage\n");
    }
}

}  // namespace

void service_patch_usb(PatchStore& patches, PatchStore::Modules modules, WaveStore& waves, SampleStore& samples,
                       bool (*prune_waves)(), bool recording, SampleDeleteStatus (*delete_sample)(const char*))
{
    firmware_update_service();
#if !CONFIG_IDF_TARGET_ESP32P4
    const bool connected = tud_cdc_connected();
    const bool disconnected = cdc_was_connected && !connected;
    cdc_was_connected = connected;
    if (disconnected) {
        samples.abort();
        sequence_store().abort();
        firmware_update_abort();
        command_length = response_length = sent = upload_size = 0;
        command_overflow = false;
    }
    if (!connected) return;
#endif
    if (!upload_size && sequence_store().writing() &&
        xTaskGetTickCount() - sequence_activity > pdMS_TO_TICKS(10000)) sequence_store().abort();
    if (sent < response_length) {
        sent += write_transport(response + sent, response_length - sent);
        return;
    }
    if (upload_size) {
        receive_upload(patches, modules, waves, samples);
        return;
    }
    for (unsigned i = 0; i < sizeof(command); ++i) {
        char byte;
        if (!read_transport(&byte, 1)) break;
        if (byte == '\n') {
            const auto line = command_overflow ? std::string_view{} : std::string_view{command, command_length};
            // The virtual panel also needs to show and stop an ongoing recording.
            if (recording && !line.starts_with("SCREEN ") && !line.starts_with("UIKEY ")) reply("ERR recording-busy\n");
            else make_response(patches, modules, waves, samples, prune_waves, delete_sample, line);
            command_length = 0;
            command_overflow = false;
            break;
        }
        if (byte != '\r') {
            if (command_length == sizeof(command)) {
                command_overflow = true;
            } else {
                command[command_length++] = static_cast<char>(byte);
            }
        }
    }
}

bool patch_usb_transfer_active()
{
    return upload_size != 0 || sequence_store().writing() || firmware_update_active();
}

