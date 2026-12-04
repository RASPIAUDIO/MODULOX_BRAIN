#pragma once
#include "sampler.h"
#include "transport.h"
#include <array>
#include <atomic>
#include <span>

inline constexpr unsigned max_sequence_bytes = 65536;
inline uint32_t sequence_u32(const uint8_t* p) { return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
// MSEQ, version 1, 960 ticks/quarter, duration ticks, event count; then
// eight-byte events: tick LE32, note, velocity (zero = off), channel, reserved.
inline bool valid_sequence(std::span<const uint8_t> bytes)
{
    if (bytes.size() < 16 || bytes.size() > max_sequence_bytes ||
        bytes[0] != 'M' || bytes[1] != 'S' || bytes[2] != 'E' || bytes[3] != 'Q' ||
        sequence_u32(bytes.data() + 4) != 1) return false;
    const auto duration = sequence_u32(bytes.data() + 8), count = sequence_u32(bytes.data() + 12);
    if (!duration || count > (max_sequence_bytes - 16) / 8 || duration > 960u * 60 * 60 || !count || bytes.size() != 16 + count * 8u) return false;
    uint32_t previous = 0, group = 0, density = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto* e = bytes.data() + 16 + i * 8;
        const auto tick = sequence_u32(e);
        if (tick < previous || tick >= duration || e[4] > 127 || e[5] > 127 || e[6] > 15 || e[7]) return false;
        // At 300 BPM a block spans fewer than four ticks. Bound callback work.
        if (tick / 4 != group) { group = tick / 4; density = 0; }
        if (++density > 24) return false;
        previous = tick;
    }
    return true;
}

class MidiFileSequencer {
public:
    ModuleParameters controls() { return {"MIDI File", parameters_}; }
    void set_data(std::span<const uint8_t> data) { data_ = data; }
    void reset() { parameters_[0].set(0); playing_ = false; tick_ = 0; cursor_ = 0; position.store(0); }
    template<class On, class Off, class Clear> void advance(unsigned frames, On on, Off off, Clear clear)
    {
        if (!parameters_[0].get() || data_.empty()) {
            if (playing_) clear();
            playing_ = false; tick_ = 0; cursor_ = 0; return;
        }
        if (!playing_) { clear(); playing_ = true; tick_ = 0; cursor_ = 0; }
        const double end = tick_ + parameters_[1].get() * (960.0 / (60 * 44100)) * frames;
        const unsigned count = sequence_u32(data_.data() + 12);
        unsigned emitted = 0;
        while (cursor_ < count) {
            const auto* e = data_.data() + 16 + cursor_ * 8;
            if (sequence_u32(e) >= end) break;
            if (++emitted > 64) { parameters_[0].set(0); clear(); playing_ = false; return; }
            if (e[5]) on(e[6], e[4], e[5]); else off(e[6], e[4]);
            ++cursor_;
        }
        tick_ = end; position.store(unsigned(tick_), std::memory_order_relaxed);
        if (tick_ >= sequence_u32(data_.data() + 8)) {
            clear(); cursor_ = 0; tick_ -= sequence_u32(data_.data() + 8);
            if (!parameters_[2].get()) { parameters_[0].set(0); playing_ = false; }
        }
    }
    std::atomic<unsigned> position{0};
private:
    static constexpr const char* states[]{"Stop", "Play"};
    Parameter parameters_[3]{{"Run",0,1,1,0,"",states},{"Tempo",30,300,1,120,"BPM"},{"Loop",0,1,1,1}};
    std::span<const uint8_t> data_;
    unsigned cursor_ = 0; double tick_ = 0; bool playing_ = false;
};

class EuclideanSequencer {
public:
    ModuleParameters controls() { return {"Euclidean", parameters_}; }
    static bool hit(unsigned step, unsigned length, unsigned pulses, unsigned rotation)
    { return ((step + length - rotation % length) % length * std::min(pulses, length)) % length < std::min(pulses, length); }
    void reset() { parameters_[0].set(0); playing_ = sounding_ = false; beat_ = 0; position.store(0); }
    template<class On, class Off, class Clear> void advance(unsigned frames, On on, Off off, Clear clear)
    {
        if (!parameters_[0].get()) { if (playing_) clear(); playing_ = sounding_ = false; return; }
        const unsigned length = parameters_[2].get(), pulses = parameters_[3].get(), rotation = parameters_[4].get();
        const double duration = division_beats[parameters_[5].get()];
        if (!playing_) { clear(); playing_ = true; beat_ = 0; next_ = 0; sounding_ = false; }
        if(division_index_!=unsigned(parameters_[5].get())){division_index_=parameters_[5].get();next_=beat_;}
        if (sounding_ && beat_ >= off_) { off(note_); sounding_ = false; }
        if (beat_ >= next_) {
            const auto step = unsigned(std::floor(beat_ / duration)) % length;
            position.store(step, std::memory_order_relaxed);
            if (sounding_) { off(note_); sounding_ = false; }
            if (hit(step,length,pulses,rotation)) {
                note_ = parameters_[6].get(); on(note_,parameters_[7].get()); sounding_ = true;
                off_ = beat_ + duration * parameters_[8].get() * .01;
            }
            next_ = (std::floor(beat_ / duration) + 1) * duration;
        }
        beat_ += parameters_[1].get() * (1.0 / (60 * 44100)) * frames;
    }
    std::atomic<unsigned> position{0};
private:
    static constexpr const char* states[]{"Stop", "Play"};
    Parameter parameters_[9]{{"Run",0,1,1,0,"",states},{"Tempo",30,300,1,120,"BPM"},
        {"Steps",1,32,1,16},{"Pulses",0,32,1,5},{"Rotation",0,31,1,0},
        {"Division",0,9,1,2,"",division_names},{"Note",0,127,1,60},{"Velocity",1,127,1,100},{"Gate",1,100,1,50,"%"}};
    double beat_ = 0, next_ = 0, off_ = 0;
    unsigned division_index_=~0u;
    unsigned note_ = 60; bool playing_ = false, sounding_ = false;
};

class StepSequencer {
public:
    enum Index { page, pattern, chain, run, tempo, division, level, row1, row2, row3, row4 };
    using Patterns = std::array<uint8_t,16>;
    ModuleParameters controls() { return {"Step Seq", parameters_}; }
    void set_sample(unsigned row, std::span<const int16_t> pcm) { samplers_[row].set_data(pcm); }
    void set_patterns(const Patterns& p) { for (unsigned i=0;i<16;++i) masks_[i].store(p[i]); }
    Patterns patterns() const { Patterns p{}; for(unsigned i=0;i<16;++i)p[i]=masks_[i].load(); return p; }
    void toggle(unsigned row, unsigned col) { masks_[parameters_[pattern].get()*4+row].fetch_xor(1u<<col); }
    void reset() { parameters_[run].set(0); playing_=false; beat_=next_=0; step_=0; position.store(0); for(auto& v:voices_)v.reset(); }
    bool needs_render() const { return playing_ || parameters_[run].get(); }
    void process(float* output, unsigned frames)
    {
        std::fill_n(output, frames, 0.f);
        if (!parameters_[run].get()) { if(playing_)for(auto& v:voices_)v.reset(); playing_=false; return; }
        if (!playing_) { playing_=true; beat_=next_=0; step_=0; }
        if(division_index_!=unsigned(parameters_[division].get())){division_index_=parameters_[division].get();next_=beat_;}
        if (beat_ >= next_) {
            const unsigned count=1u<<parameters_[chain].get();
            const unsigned at=step_%(8*count), pat=count==1 ? unsigned(parameters_[pattern].get()) : at/8;
            position.store((pat<<3)|(at%8),std::memory_order_relaxed);
            const float gain = parameters_[level].get() * .01f * 8192.f;
            for (unsigned row = 0; row < voices_.size(); ++row) {
                if (masks_[pat * 4 + row].load() & (1u << (at % 8)))
                    voices_[row].preview(samplers_[row], gain * parameters_[row1 + row].get() * .01f);
            }
            ++step_;
            const double duration=division_beats[parameters_[division].get()];
            next_=(std::floor(beat_/duration)+1)*duration;
        }
        for (unsigned row = 0; row < voices_.size(); ++row) {
            if (voices_[row].active()) voices_[row].render<true>(output, frames, samplers_[row].samples());
        }
        beat_+=parameters_[tempo].get()*(1.0/(60*44100))*frames;
    }
    std::atomic<unsigned> position{0};
private:
    static constexpr const char* pages[]{"Grid","Chain","Transport"};
    static constexpr const char* chains[]{"1","2","4"};
    static constexpr const char* states[]{"Stop","Play"};
    Parameter parameters_[11]{{"Page",0,2,1,0,"",pages},{"Pattern",0,3,1,0},{"Chain",0,2,1,0,"",chains},
        {"Run",0,1,1,0,"",states},{"Tempo",30,300,1,120,"BPM"},{"Division",0,9,1,2,"",division_names},
        {"Level",0,100,1,80,"%"},{"1 Level",0,100,1,100,"%"},{"2 Level",0,100,1,100,"%"},
        {"3 Level",0,100,1,100,"%"},{"4 Level",0,100,1,100,"%"}};
    std::array<std::atomic<uint8_t>,16> masks_{};
    std::array<Sampler,4> samplers_;
    std::array<Sampler::Voice,4> voices_;
    unsigned division_index_=~0u;
    double beat_=0,next_=0; unsigned step_=0; bool playing_=false;
};

StepSequencer& step_sequencer();
EuclideanSequencer& euclidean_sequencer();
