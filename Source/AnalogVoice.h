#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include "EffectsDetail.h"
#include "TinePiano.h"
#include "SuitcasePreamp.h"

namespace room {
struct EnvelopeSettings {
    float attack, decay, sustain, release;
    bool operator==(const EnvelopeSettings&) const = default;
};
enum class ModSource { off, lfo, filterEnvelope, velocity, modWheel, count };
enum class ModDestination { pitch, cutoff, spacing, fmDepth, count };
struct ModBus {
    ModSource source = ModSource::off;
    ModDestination destination = ModDestination::pitch;
    float amount = 0;
    bool operator==(const ModBus&) const = default;
};
struct ModulationSettings {
    float fmDepth = 0;
    std::array<ModBus, 2> buses{};
    bool operator==(const ModulationSettings&) const = default;
};
struct Patch {
    enum class Engine { analogue, tine };
    Engine engine=Engine::analogue;
    TineSettings tine;
    SuitcaseSettings suitcase{.trimDb=-1.4,.enabled=false};
    std::array<float, 3> shape{0, 0.35f, 1}, level{0.75f, 0.32f, 0.22f};
    std::array<float, 3> semitones{0, 0.06f, -12};
    float noise = 0, cutoff = 1300, resonance = 0.24f, contour = 2, glide = 0;
    float lfoRate = 4, vibrato = 0, volume = 0.55f;
    float chorus = 0, delay = 0, reverb = 0;
    EffectsDetail effectsDetail;
    EffectRack effectRack;
    float filterSpacing = 0;
    bool oscillatorSync = false;
    ModulationSettings modulation;
    EnvelopeSettings amp{0.008f, 0.18f, 0.72f, 0.15f};
    EnvelopeSettings filter{0.006f, 0.22f, 0.24f, 0.15f};
    bool operator==(const Patch&) const = default;
};

class Envelope {
    enum Stage { idle, attack, decay, release };
    Stage stage = idle;
    float value = 0, attackStep = 1, decayRate = 1, releaseRate = 1, sustain = 1;
public:
    void configure(EnvelopeSettings s, double rate) {
        auto coefficient = [rate](float seconds) {
            return float(-std::expm1(-5.0 / (rate * std::max(0.001f, seconds))));
        };
        attackStep = float(1 / (rate * std::max(0.001f, s.attack)));
        decayRate = coefficient(s.decay);
        releaseRate = coefficient(s.release);
        sustain = s.sustain;
    }
    void on() { stage = attack; }
    void off() { stage = release; }
    float next() {
        if (stage == attack && (value += attackStep) >= 1) { value = 1; stage = decay; }
        else if (stage == decay) value += decayRate * (sustain - value);
        else if (stage == release) {
            value -= value * releaseRate;
            if (value < 0.00001f) { value = 0; stage = idle; }
        }
        return value;
    }
};

class AnalogVoice {
    struct Note { int key; float velocity; };
    std::array<Note, 256> notes{};
    int count = 0;
    Patch patch;
    double rate = 48000, pitch = 60, destination = 60, glideCoefficient = 1;
    double lfoPhase = 0;
    std::array<double, 3> phase{0, 0.37, 0.68}, ratio{};
    std::array<std::array<float, 4>, 2> filterPoles{};
    Envelope amp, filter;
    float velocity = 0, cutoff = 1300, smoothing = 0.01f, bend = 0;
    float spacing = 0;
    float wheel = 0, wheelTarget = 0, fmDepth = 0;
    double syncCorrection = 0;
    std::uint32_t seed = 42;
    static double blep(double t, double dt) {
        if (t < dt) { t /= dt; return 2*t - t*t - 1; }
        if (t > 1-dt) { t = (t-1)/dt; return t*t + 2*t + 1; }
        return 0;
    }
    static float saturate(float x) { return x / (1 + std::abs(x)); }
    static double wrap(double phase) { return phase - std::floor(phase); }
    static double oscillator(double t, double step, double shape) {
        const auto saw = 2*t - 1 - blep(t,step);
        const auto square = (t < 0.5 ? 1 : -1) + blep(t,step) - blep(std::fmod(t+0.5,1.0),step);
        return std::lerp(saw,square,shape);
    }
    float modulationSource(ModSource source, float lfo, float envelope) const {
        switch (source) {
            case ModSource::lfo: return lfo;
            case ModSource::filterEnvelope: return envelope;
            case ModSource::velocity: return velocity;
            case ModSource::modWheel: return wheel;
            case ModSource::off:
            case ModSource::count: return 0;
        }
        return 0;
    }

    double syncedOscillator(double step, double resetAt) {
        const double shape = patch.shape[1];
        const auto wave = [shape](double t) {
            return std::lerp(2*t - 1, t < 0.5 ? 1.0 : -1.0, shape);
        };
        double sample = wave(phase[1]) + syncCorrection;
        syncCorrection = 0;

        // Split each discontinuity's PolyBLEP correction across the samples
        // immediately before and after the fractional edge.
        const auto edge = [&](double time, double jump) {
            const double before = 1 - time;
            sample += 0.5 * jump * before * before;
            syncCorrection -= 0.5 * jump * time * time;
        };
        const auto advance = [&](double start, double from, double to) {
            const auto end = start + step * (to - from);
            if (start < 0.5 && end >= 0.5)
                edge(from + (0.5 - start) / step, -2 * shape);
            if (end >= 1)
                edge(from + (1 - start) / step, 4 * shape - 2);
            return wrap(end);
        };
        if (resetAt <= 1) {
            const auto beforeReset = advance(phase[1], 0, resetAt);
            edge(resetAt, wave(0) - wave(beforeReset));
            phase[1] = advance(0, resetAt, 1);
        } else {
            phase[1] = advance(phase[1], 0, 1);
        }
        return sample;
    }

    float processFilter(std::array<float, 4>& poles, float mix, float coefficient) const {
        // Four one-poles with saturating feedback and two half steps per sample.
        for (int step = 0; step < 2; ++step) {
            float input = saturate(mix*1.5f - 4.f*patch.resonance*poles.back());
            for (auto& pole : poles) { pole += coefficient*(input-pole); input = pole; }
        }
        return poles.back();
    }
    void remove(int key) {
        for (int i = 0; i < count; ++i)
            if (notes[i].key == key) {
                std::move(notes.begin()+i+1, notes.begin()+count, notes.begin()+i);
                --count;
                break;
            }
    }
public:
    void prepare(double sampleRate) {
        *this = AnalogVoice{};
        rate = sampleRate;
        smoothing = float(-std::expm1(-1.0 / (0.008 * rate)));
        setPatch(patch);
    }
    void setPatch(const Patch& p) {
        if (patch.oscillatorSync != p.oscillatorSync) syncCorrection = 0;
        patch = p;
        amp.configure(p.amp, rate);
        filter.configure(p.filter, rate);
        glideCoefficient = p.glide <= 0 ? 1 : -std::expm1(-1.0/(rate*p.glide));
        for (int i = 0; i < 3; ++i) ratio[i] = std::exp2(p.semitones[i]/12.0);
    }
    void noteOn(int key, float strength) {
        if (key < 0 || key >= 256) return;
        bool legato = count > 0;
        remove(key);
        notes[count++] = {key, strength};
        destination = key % 128;
        velocity = strength;
        if (!legato) { pitch = destination; amp.on(); filter.on(); }
    }
    void noteOff(int key) {
        remove(key);
        if (count == 0) { amp.off(); filter.off(); }
        else { destination = notes[count-1].key % 128; velocity = notes[count-1].velocity; }
    }
    void panic() {
        count = 0;
        amp = {};
        filter = {};
        filterPoles = {};
        syncCorrection = 0;
        setPatch(patch);
        bend = 0;
    }
    void pitchBend(float semitones) { bend = semitones; }
    void modWheel(float value) { wheelTarget = std::clamp(value,0.f,1.f); }
    int activeNote() const { return count ? notes[count-1].key % 128 : -1; }
    std::array<float, 2> nextStereo() {
        float gain = amp.next();
        float contour = filter.next();
        wheel += smoothing * (wheelTarget-wheel);
        fmDepth += smoothing * (patch.modulation.fmDepth-fmDepth);
        if (std::abs(patch.modulation.fmDepth-fmDepth)<0.00001f) fmDepth=patch.modulation.fmDepth;
        if (gain == 0) return {};
        pitch += (destination - pitch) * glideCoefficient;
        const double lfo = std::sin(2*std::numbers::pi*lfoPhase);
        double vibrato = patch.vibrato * lfo;
        lfoPhase += patch.lfoRate / rate;
        lfoPhase -= std::floor(lfoPhase);
        std::array<float,static_cast<std::size_t>(ModDestination::count)> mod{};
        for (const auto& bus : patch.modulation.buses)
            if (bus.source != ModSource::off && bus.amount != 0)
                mod[static_cast<std::size_t>(bus.destination)] += bus.amount
                    * modulationSource(bus.source,float(lfo),contour);
        const auto amount = [&mod](ModDestination target) { return mod[static_cast<std::size_t>(target)]; };
        double base = 440.0/rate * std::exp2((pitch-69+bend+vibrato+12*amount(ModDestination::pitch))/12);
        seed = 1664525u*seed + 1013904223u;
        float mix = patch.noise * (float(seed >> 8)/8388608.f-1.f);
        const auto fm = std::clamp(fmDepth+amount(ModDestination::fmDepth),0.f,1.f);
        const double modulatorStep = std::min(0.45,base*ratio[2]);
        const auto modulator = oscillator(phase[2],modulatorStep,patch.shape[2]);
        const double masterStep = std::clamp(base * ratio[0] * (1 + fm*modulator),0.0,0.45);
        const double resetAt = phase[0] + masterStep >= 1 ? (1 - phase[0]) / masterStep : 2;
        for (int i = 0; i < 3; ++i) {
            double t = phase[i], dt = i==0 ? masterStep : std::min(0.45,base*ratio[i]);
            if (i == 1 && patch.oscillatorSync) {
                mix += patch.level[i] * float(syncedOscillator(dt, resetAt));
                continue;
            }
            const auto value = i==2 ? modulator : oscillator(t,dt,patch.shape[i]);
            mix += patch.level[i] * float(value);
            phase[i] = wrap(t+dt);
        }
        cutoff += smoothing * (patch.cutoff-cutoff);
        spacing += smoothing * (patch.filterSpacing-spacing);
        if (std::abs(patch.filterSpacing-spacing)<0.00001f) spacing=patch.filterSpacing;
        const auto center = cutoff * std::exp2(double(contour*patch.contour+4*amount(ModDestination::cutoff)));
        const auto effectiveSpacing = std::clamp(spacing+4*amount(ModDestination::spacing),-4.f,4.f);
        const auto spread = std::exp2(0.5 * effectiveSpacing);
        const auto coefficient = [this](double hz) {
            return float(-std::expm1(-std::numbers::pi*std::clamp(hz,20.,rate*0.39)/rate));
        };
        const auto leftCoefficient = coefficient(center / spread);
        const auto rightCoefficient = effectiveSpacing == 0 ? leftCoefficient : coefficient(center * spread);
        return {processFilter(filterPoles[0], mix, leftCoefficient) * gain * velocity * patch.volume,
                processFilter(filterPoles[1], mix, rightCoefficient) * gain * velocity * patch.volume};
    }
    float next() {
        const auto stereo = nextStereo();
        return (stereo[0] + stereo[1]) * 0.5f;
    }
};
}
