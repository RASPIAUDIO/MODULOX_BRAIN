#include "synth_voice.h"
#include <cassert>
#include <cstdio>
#include <memory>

static void set(ModuleParameters controls, const char* name, int value)
{
    for (auto& p : controls.parameters) if (std::string_view(p.name) == name) { p.set(value); return; }
    assert(false);
}

template<class Effect> static void verify(Effect& effect)
{
    set(effect.controls(), "Mix", 0);
    effect.reset();
    for (unsigned block = 0; block < 100; ++block) {
        float l[32], r[32];
        for (unsigned i = 0; i < 32; ++i) { l[i] = float(int(i) * 100 - 1500); r[i] = -l[i]; }
        effect.process(l, r, 32);
        for (unsigned i = 0; i < 32; ++i) { assert(l[i] == float(int(i) * 100 - 1500)); assert(r[i] == -l[i]); }
    }
    // Independent stereo histories: an impulse on L must never leak into R.
    effect.reset(); set(effect.controls(), "Mix", 100); set(effect.controls(), "Feedback", 0);
    double energy = 0;
    for (unsigned block = 0; block < 1000; ++block) {
        float l[32]{}, r[32]{}; if (!block) l[0] = 16000;
        effect.process(l, r, 32);
        for (unsigned i = 0; i < 32; ++i) { assert(r[i] == 0); energy += double(l[i]) * l[i]; }
    }
    assert(energy > 1000);
    // Moving all controls to their limits under full scale and while silent.
    for (int polarity : {-90, 90}) {
        effect.reset(); set(effect.controls(), "Feedback", polarity);
        double changed = 0, stereo = 0, tail = 0;
        for (unsigned block = 0; block < 8000; ++block) {
            if (block % 500 == 0) {
                set(effect.controls(), "Rate", block % 1000 ? 5 : 500);
                set(effect.controls(), "Depth", block % 1000 ? 0 : 100);
                set(effect.controls(), "Mix", block % 1000 ? 0 : 100);
                auto c = effect.controls(); c.parameters[4].set(block % 1000 ? c.parameters[4].minimum : c.parameters[4].maximum);
            }
            float l[32], r[32];
            for (unsigned i = 0; i < 32; ++i) l[i] = r[i] = block < 4000 ? 16000 * std::sin(float(block * 32 + i) * .071f) : 0;
            float dry[32]; std::copy_n(l, 32, dry);
            effect.process(l, r, 32);
            for (unsigned i = 0; i < 32; ++i) {
                assert(std::isfinite(l[i]) && std::isfinite(r[i]));
                assert(std::abs(l[i]) < 1e6f && std::abs(r[i]) < 1e6f);
                changed += std::abs(l[i] - dry[i]); stereo += std::abs(l[i] - r[i]);
                if (block > 7900) tail += std::abs(l[i]) + std::abs(r[i]);
            }
        }
        assert(changed > 10000 && stereo > 10000 && tail < 1000);
    }
}

template<class Effect> static double response(Effect& effect, float frequency)
{
    effect.reset(); set(effect.controls(), "Depth", 0); set(effect.controls(), "Feedback", 0); set(effect.controls(), "Mix", 50);
    double input = 0, output = 0;
    for (unsigned block = 0; block < 2500; ++block) {
        float l[32], r[32];
        for (unsigned i = 0; i < 32; ++i) {
            l[i] = r[i] = 8000 * std::sin(float(block * 32 + i) * (2 * 3.14159265358979323846f * frequency / 44100));
            if (block > 2000) input += double(l[i]) * l[i];
        }
        effect.process(l, r, 32);
        if (block > 2000) for (float value : l) output += double(value) * value;
    }
    return std::sqrt(output / input);
}

int main()
{
    Osc::prepare(44100);
    Phaser ph; Flanger fl;
    assert(fl.allocated_bytes() == 0); assert(fl.prepare() && fl.prepare()); assert(fl.allocated_bytes() == 4096);
    verify(ph); verify(fl);
    // A phaser needs phase cancellation and a flanger needs comb notches,
    // rather than simply changing level or delaying the entire output.
    set(ph.controls(), "Center", 700); set(fl.controls(), "Delay", 20);
    assert(response(ph, 700) < .02 && response(ph, 100) > .3);
    assert(response(fl, 250) < .02 && response(fl, 100) > .3);
    // Full live graph without MIDI: INPUT -> Stereo -> Phaser -> Flanger.
    PatchSettings settings; settings.parameters[polyphony].set(8);
    auto synth = std::make_unique<SynthVoice>(settings); synth->prepare();
    AudioPlan plan; plan.stereo_graph = true;
    for (auto& in : plan.inputs) in.fill(no_module);
    plan.sources.fill(no_module);
    plan.order[0] = audio_input; plan.order[1] = stereo_join; plan.order[2] = phaser; plan.order[3] = flanger; plan.count = 4;
    for (unsigned i = 0; i < plan.count; ++i) {
        plan.modules |= module_bit(plan.order[i]);
        if (i) plan.inputs[plan.order[i]][0] = plan.order[i - 1];
    }
    plan.output = flanger;
    assert(configure_audio_plan(plan)); assert(plan.shared[phaser] && plan.shared[flanger]);
    assert(synth->prepare_patch(plan)); assert(synth->effect_allocated_bytes(flanger) == 4096);
    synth->select_plan(plan);
    int16_t input[64]{}, output[64]{}; double energy = 0;
    for (unsigned block = 0; block < 1000; ++block) {
        for (unsigned i = 0; i < 32; ++i) { input[2*i] = int16_t(8000 * std::sin(float(block * 32 + i) * .071f)); input[2*i+1] = 0; }
        synth->render(output, input);
        for (auto value : output) energy += double(value) * value;
    }
    assert(energy > 10000);
    // Switching patches clears all histories, including retained delay memory.
    synth->select_plan(plan); std::fill_n(input, 64, int16_t(0));
    for (unsigned i = 0; i < 100; ++i) { synth->render(output, input); for (auto value : output) assert(value == 0); }
    // The same shared chain also handles the sum of eight MIDI voices.
    plan.modules = 0; plan.oscillators = 1; plan.has_envelope = true; plan.count = 5;
    plan.order[0] = oscillator; plan.order[1] = envelope; plan.order[2] = pan; plan.order[3] = phaser; plan.order[4] = flanger;
    for (auto& in : plan.inputs) in.fill(no_module);
    for (unsigned i = 0; i < plan.count; ++i) {
        plan.modules |= module_bit(plan.order[i]);
        if (i) plan.inputs[plan.order[i]][0] = plan.order[i - 1];
    }
    assert(configure_audio_plan(plan)); assert(!plan.shared[pan] && plan.shared[phaser] && plan.mix_count == 1);
    synth->select_plan(plan); set(synth->envelope_controls(), "Release", 0);
    for (unsigned i = 0; i < 8; ++i) synth->note_on(1, 0, 48 + i, 100);
    energy = 0;
    for (unsigned i = 0; i < 1000; ++i) { synth->render(output); for (auto value : output) { energy += double(value) * value; assert(std::abs(int(value)) < 32767); } }
    assert(energy > 10000);
    for (unsigned i = 0; i < 8; ++i) synth->note_off(1, 0, 48 + i);
    double tail = 0;
    for (unsigned i = 0; i < 100; ++i) { synth->render(output); for (auto value : output) tail += double(value) * value; }
    assert(tail > 100);
    std::puts("PASS: Phaser/Flanger dry, stereo isolation, spectral notches, feedback +/-90%, automation stability/decay, INPUT and 8-voice graphs/tails, memory/reset");
}
