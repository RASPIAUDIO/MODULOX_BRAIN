#pragma once

#include "effects.h"

#include <array>

class Decimator {
public:
    struct Settings { float rate, mix; };
    struct State { float phase = 1, held = 0, mix = -1; };
    ModuleParameters controls() { return {"Decimator", parameters_}; }
    Settings settings(const Modulation* rate) const
    { return {effect_parameter(parameters_[0], rate) / 44100.f, parameters_[1].get() * .01f}; }
    static void process(const float* input, float* output, unsigned frames, Settings settings, State& state, float scale = 1)
    {
        if (state.mix < 0) state.mix = settings.mix;
        const float step = (settings.mix - state.mix) / frames;
        for (unsigned i = 0; i < frames; ++i) {
            if (state.phase >= 1) { state.phase -= 1; state.held = input[i]; }
            state.phase += settings.rate;
            state.mix += step;
            output[i] = input[i] + (state.held - input[i]) * state.mix;
        }
        state.mix = settings.mix;
    }
private:
    Parameter parameters_[2] = {{"Rate", 100, 44100, 1, 11025, "Hz"}, {"Mix", 0, 100, 1, 100, "%"}};
};

class Bitcrusher {
public:
    struct Settings { float steps, mix; bool bypass; };
    struct State { float mix = -1; };
    ModuleParameters controls() { return {"Bitcrusher", parameters_}; }
    Settings settings(const Modulation* bits) const
    {
        const unsigned resolution = unsigned(std::clamp(std::lround(effect_parameter(parameters_[0], bits)), 2l, 16l));
        return {float(1u << (resolution - 1)), parameters_[1].get() * .01f, resolution == 16};
    }
    static void process(const float* input, float* output, unsigned frames, Settings settings, State& state, float scale = 1)
    {
        if (state.mix < 0) state.mix = settings.mix;
        if (settings.bypass || (settings.mix == 0 && state.mix == 0)) {
            if (input != output) std::copy_n(input, frames, output);
            state.mix = settings.mix;
            return;
        }
        const float step = (settings.mix - state.mix) / frames;
        const float inverse = 1 / scale;
        const float quantum = 1 / settings.steps;
        for (unsigned i = 0; i < frames; ++i) {
            state.mix += step;
            if (state.mix == 0) { output[i] = input[i]; continue; }
            const float code = std::clamp(std::round(std::clamp(input[i] * inverse, -1.f, 1.f) * settings.steps),
                -settings.steps, settings.steps - 1);
            const float quantized = code * quantum * scale;
            output[i] = input[i] + (quantized - input[i]) * state.mix;
        }
        state.mix = settings.mix;
    }
private:
    Parameter parameters_[2] = {{"Bits", 2, 16, 1, 8}, {"Mix", 0, 100, 1, 100, "%"}};
};

// Linked stereo peak compressor. The detector sets one target per block.
class Compressor {
public:
    ModuleParameters controls() { return {"Compressor", parameters_}; }
    void reset() { reduction_ = 0; mix_ = -1; }
    void advance_silence(unsigned frames)
    {
        release_silence(frames, parameters_[5].get() * .01f);
    }

    void process(float* left, float* right, unsigned frames, const Modulation* threshold_mod = nullptr)
    {
        process(left, right, left, right, frames, threshold_mod);
    }

    void process(const float* input, const float* input_right, float* left, float* right,
                 unsigned frames, const Modulation* threshold_mod = nullptr)
    {
        const float wet = parameters_[5].get() * .01f;
        const auto copy_dry = [&] {
            if (left != input) std::copy_n(input, frames, left);
            if (right != input_right) std::copy_n(input_right, frames, right);
        };
        const auto apply_gain = [&](unsigned i, float gain) {
            const float l = input[i], r = input_right[i];
            left[i] = l * gain;
            right[i] = r * gain;
        };
        if (wet == 0) {
            reduction_ = 0;
            mix_ = 0;
            copy_dry();
            return;
        }
        float target = 0;
        const int ratio = parameters_[1].get();
        if (ratio > 1) {
            float peak = 0;
            for (unsigned i = 0; i < frames; ++i)
                peak = std::max(peak, std::max(std::abs(input[i]), std::abs(input_right[i])));
            if (peak == 0) {
                release_silence(frames, wet);
                copy_dry();
                return;
            }
            const float threshold = effect_parameter(parameters_[0], threshold_mod);
            if (threshold != last_threshold_) {
                last_threshold_ = threshold;
                threshold_ = std::pow(10.f, threshold * .05f) * 32767;
            }
            if (peak > threshold_) target = 1 - std::pow(threshold_ / peak, ratio_exponents_[ratio]);
        }
        const int makeup = parameters_[4].get();
        if (makeup != last_makeup_) { last_makeup_ = makeup; makeup_ = std::pow(10.f, makeup * .05f); }
        if (mix_ < 0) mix_ = wet;

        if (reduction_ == target && mix_ == wet) {
            const float gain = 1 + ((1 - reduction_) * makeup_ - 1) * wet;
            if (gain == 1) copy_dry();
            else for (unsigned i = 0; i < frames; ++i) apply_gain(i, gain);
            return;
        }

        float pole = 1;
        if (target > reduction_) {
            const int attack = parameters_[2].get();
            if (attack != last_attack_) { last_attack_ = attack; attack_ = std::exp(-1.f / (44.1f * attack)); }
            pole = attack_;
        } else if (target < reduction_) {
            update_release();
            pole = release_;
        }
        float delta = reduction_ - target;
        if (mix_ == wet) {
            const float dry_and_makeup = 1 + ((1 - target) * makeup_ - 1) * wet;
            const float wet_makeup = wet * makeup_;
            for (unsigned i = 0; i < frames; ++i) {
                delta *= pole;
                apply_gain(i, dry_and_makeup - wet_makeup * delta);
            }
        } else {
            const float mix_step = (wet - mix_) / frames;
            for (unsigned i = 0; i < frames; ++i) {
                delta *= pole;
                mix_ += mix_step;
                apply_gain(i, 1 + ((1 - target - delta) * makeup_ - 1) * mix_);
            }
        }
        reduction_ = target + delta;
        if (reduction_ < 1e-7f) reduction_ = 0;
        mix_ = wet;
    }
private:
    void update_release()
    {
        const int release = parameters_[3].get();
        if (release == last_release_) return;
        last_release_ = release;
        release_exponent_ = -1.f / (44.1f * release);
        release_ = std::exp(release_exponent_);
        release_frames_ = 0;
    }

    void release_silence(unsigned frames, float wet)
    {
        mix_ = wet;
        if (wet == 0) reduction_ = 0;
        if (reduction_ == 0 || frames == 0) return;
        update_release();
        if (release_frames_ != frames) {
            release_frames_ = frames;
            block_release_ = std::exp(frames * release_exponent_);
        }
        reduction_ *= block_release_;
        if (reduction_ < 1e-7f) reduction_ = 0;
    }

    static constexpr auto ratio_exponents_ = [] {
        std::array<float, 21> values{};
        for (unsigned i = 1; i < values.size(); ++i) values[i] = 1 - 1.f / i;
        return values;
    }();
    Parameter parameters_[6] = {{"Threshold", -60, 0, 1, -18, "dB"}, {"Ratio", 1, 20, 1, 4, ":1"},
        {"Attack", 1, 100, 1, 10, "ms"}, {"Release", 10, 1000, 10, 100, "ms"},
        {"Makeup", 0, 24, 1, 0, "dB"}, {"Mix", 0, 100, 1, 100, "%"}};
    float reduction_ = 0, mix_ = -1, threshold_ = 1, attack_ = 0, release_ = 0, makeup_ = 1, last_threshold_ = 999;
    float release_exponent_ = 0, block_release_ = 1;
    unsigned release_frames_ = 0;
    int last_attack_ = -1, last_release_ = -1, last_makeup_ = -1;
};
