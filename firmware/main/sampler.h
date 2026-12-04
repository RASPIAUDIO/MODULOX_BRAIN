#pragma once

#include "parameter.h"

#include <cmath>
#include <cstdint>

class Sampler {
public:
    enum Index { root, pitch, fine, level, mode, start, end, channel };
    enum Mode { one_shot, gate, loop, drum };

    ModuleParameters controls(const char* name)
    {
        static constexpr unsigned menu_order[] = {start, end, root, pitch, fine, level, mode, channel};
        static constexpr ParameterPage pages[] = {{"",0,2},{"",2,4},{"",6,2}};
        return {name, parameters_, nullptr, nullptr, nullptr, pages, menu_order};
    }
    void set_data(std::span<const int16_t> samples) { samples_ = samples; }
    bool accepts(uint8_t note, uint8_t midi_channel) const
    {
        const int selected_channel = parameters_[channel].get();
        return samples_.size() >= 2 && (!selected_channel || midi_channel + 1 == selected_channel) &&
               (parameters_[mode].get() != drum || note == parameters_[root].get());
    }

    class Voice {
    public:
        bool active() const { return running_; }
        void reset() { running_ = false; }
        void release()
        {
            if (mode_ == gate) reset();
            else if (mode_ == loop) mode_ = one_shot;
        }
        void note_on(const Sampler& source, unsigned note, std::span<const float, 128> ratios, float scale = 1,
                     bool sample_pitch_cv = false)
        {
            const unsigned root_note = source.parameters_[root].get();
            const int play_mode = source.parameters_[mode].get();
            const float ratio = play_mode == drum || note == root_note ? 1.f : ratios[note] / ratios[root_note];
            trigger(source, play_mode, ratio, scale, sample_pitch_cv);
        }
        void preview(const Sampler& source, float scale = 1) { trigger(source, one_shot, 1, scale, false); }
        bool needs_pitch_cv() const { return pitch_cv_pending_; }
        void capture_pitch_cv(float cents)
        {
            if (pitch_cv_pending_) set_step(static_cast<int>(cents));
        }

        template<bool add = false>
        void render(float* target, unsigned frames, std::span<const int16_t> pcm, float scale = 1)
        {
            const float gain = gain_ * scale;
            const unsigned written = read(frames, pcm, [=](unsigned i, float sample) {
                if constexpr (add) target[i] += sample * gain;
                else target[i] = sample * gain;
            });
            if constexpr (!add) std::fill(target + written, target + frames, 0.0f);
        }

        // The caller guarantees headroom for a single voice.
        void render_stereo(int16_t* target, unsigned frames, std::span<const int16_t> pcm, float scale);

    private:
        void set_step(int cv_cents)
        {
            const int cents = trigger_cents_ + cv_cents;
            const float tuning = cents == 0 ? 1.f : std::exp2(cents / 1200.0f);
            step_ = static_cast<uint32_t>(phase_unit * tuning * trigger_ratio_ + 0.5f);
            pitch_cv_pending_ = false;
        }

        void trigger(const Sampler& source, int play_mode, float ratio, float scale, bool sample_pitch_cv)
        {
            const unsigned count = source.samples_.size();
            if (count < 2) {
                reset();
                return;
            }
            mode_ = play_mode;
            trigger_cents_ = source.parameters_[pitch].get() * 100 + source.parameters_[fine].get();
            trigger_ratio_ = ratio;
            pitch_cv_pending_ = sample_pitch_cv;
            if (!pitch_cv_pending_) set_step(0);
            gain_ = source.parameters_[level].get() * (1.0f / (100 * 32768)) * scale;
            first_ = std::min<unsigned>(source.parameters_[start].get() * count / 100, count - 2);
            last_ = std::clamp<unsigned>(source.parameters_[end].get() * count / 100, first_ + 2, count);
            index_ = first_;
            fraction_ = 0;
            running_ = true;
        }
        template<class Store>
        unsigned read(unsigned frames, std::span<const int16_t> pcm, Store store)
        {
            if (!running_ || last_ > pcm.size()) {
                reset();
                return 0;
            }
            unsigned index = index_;
            uint32_t fraction = fraction_;
            unsigned frame = 0;
            const auto write = [&](float sample) { store(frame++, sample); };
            const auto wrap = [&] {
                if (mode_ != loop) {
                    running_ = false;
                    return;
                }
                const unsigned length = last_ - first_;
                index -= length;
                if (index >= last_) index = first_ + (index - first_) % length;
            };
            if (step_ != 0 && (step_ & phase_mask) == 0 && fraction == 0) {
                const unsigned stride = step_ >> 16;
                while (frame < frames && running_) {
                    const unsigned remaining = frames - frame;
                    const unsigned available = last_ - index;
                    const auto* samples = pcm.data() + index;
                    if (stride == 1) {
                        const unsigned count = std::min(remaining, available);
                        for (unsigned i = 0; i < count; ++i) write(samples[i]);
                        index += count;
                    } else {
                        const unsigned count = (remaining - 1) * stride < available
                            ? remaining : (available - 1) / stride + 1;
                        for (unsigned i = 0; i < count; ++i) write(samples[i * stride]);
                        index += count * stride;
                    }
                    if (index >= last_) wrap();
                }
            } else if (frames != 0) {
                const uint32_t step = step_;
                const uint64_t block_phase = uint64_t{step} * frames + fraction;
                // Use a 32-bit position relative to this block for normal playback.
                // Crossing the slice boundary needs the loop or end-of-sample handling.
                if (block_phase <= UINT32_MAX && ((block_phase - step) >> 16) < last_ - index - 1) {
                    const auto* samples = pcm.data() + index;
                    uint32_t position = fraction;
                    for (unsigned i = 0; i < frames; ++i) {
                        const unsigned at = position >> 16;
                        const int sample = samples[at];
                        const float part = (position & phase_mask) * (1.0f / phase_unit);
                        store(i, sample + (samples[at + 1] - sample) * part);
                        position += step;
                    }
                    frame = frames;
                    index += position >> 16;
                    fraction = position & phase_mask;
                    if (index >= last_) wrap();
                } else while (frame < frames && running_) {
                    const unsigned next = index + 1 < last_ ? index + 1 : mode_ == loop ? first_ : index;
                    const int sample = pcm[index];
                    write(sample + (pcm[next] - sample) * (fraction * (1.0f / phase_unit)));
                    fraction += step;
                    index += fraction >> 16;
                    fraction &= phase_mask;
                    if (index >= last_) wrap();
                }
            }
            index_ = index;
            fraction_ = fraction;
            return frame;
        }
        static constexpr uint32_t phase_unit = 1u << 16;
        static constexpr uint32_t phase_mask = phase_unit - 1;
        unsigned index_ = 0;
        uint32_t fraction_ = 0;
        uint32_t step_ = phase_unit;
        unsigned first_ = 0;
        unsigned last_ = 0;
        int mode_ = one_shot;
        int trigger_cents_ = 0;
        float trigger_ratio_ = 1;
        float gain_ = 0;
        bool pitch_cv_pending_ = false;
        bool running_ = false;
    };

    std::span<const int16_t> samples() const { return samples_; }
private:
    static constexpr const char* modes[] = {"One-shot", "Gate", "Loop", "Drum"};
    Parameter parameters_[8] = {
        {"Root", 0, 127, 1, 60}, {"Pitch", -24, 24, 1, 0, "st"},
        {"Fine", -100, 100, 1, 0, "ct"}, {"Level", 0, 100, 1, 100, "%"},
        {"Mode", 0, 3, 1, one_shot, "", modes}, {"Start", 0, 99, 1, 0, "%"},
        {"End", 1, 100, 1, 100, "%"}, {"MIDI Ch", 0, 16, 1, 0},
    };
    std::span<const int16_t> samples_;
};
