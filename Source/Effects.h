#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "EffectsDetail.h"

namespace room {

class Effects {
    using Stereo = std::array<float, 2>;
    std::vector<Stereo> chorusBuffer;
    std::vector<Stereo> delayBuffer;
    std::size_t chorusWrite = 0, delayWrite = 0, delayWritten = 0;
    double rate = 48000, phase = 0;
    juce::Reverb reverb;
    std::array<juce::SmoothedValue<float>,3> mixes;
    juce::SmoothedValue<float> feedback;
    juce::SmoothedValue<double> chorusRate, chorusDepth, delayTime;
    Stereo processChorus(Stereo dry, float mix) noexcept;
    Stereo processDelay(Stereo input, float mix) noexcept;
    Stereo processReverb(Stereo input, float mix) noexcept;
    std::array<float,3> requestedMix{};
    EffectRack requestedRack;
    int activeOrder=0;

    void updateMixTargets() noexcept {
        const bool orderChanging=activeOrder!=requestedRack.order;
        for (std::size_t i=0;i<mixes.size();++i)
            mixes[i].setTargetValue(orderChanging || !requestedRack.isActive(i) ? 0.0f : requestedMix[i]);
    }

    static Stereo tap(const std::vector<Stereo>& buffer, std::size_t write, double samples,
                      std::size_t available) noexcept {
        const auto offset = static_cast<std::size_t>(samples);
        if (offset>available) return {};
        const auto size = buffer.size();
        const auto recent = (write + size - offset) % size;
        const auto older = recent == 0 ? size - 1 : recent - 1;
        const Stereo previous = offset<available ? buffer[older] : Stereo{};
        const auto fraction = float(samples - offset);
        return {std::lerp(buffer[recent][0],previous[0],fraction),
                std::lerp(buffer[recent][1],previous[1],fraction)};
    }

    void setReverbDetail(const EffectsDetail& detail) noexcept {
        auto settings=reverb.getParameters();
        if (settings.roomSize==detail.reverbSize && settings.damping==detail.reverbDamping
            && settings.dryLevel==0) return;
        settings.roomSize=detail.reverbSize;
        settings.damping=detail.reverbDamping;
        settings.dryLevel=0;
        reverb.setParameters(settings);
    }

    double delaySamples(const EffectsDetail& detail) const noexcept {
        return std::round(detail.delayTimeMs*rate/1000.0);
    }

public:
    void prepare(double sampleRate, float chorus, float delay, float room,
                 const EffectsDetail& detail = {}, const EffectRack& rack = {}) {
        rate = sampleRate;
        chorusBuffer.resize(static_cast<std::size_t>(std::ceil(rate * 0.028)) + 2);
        delayBuffer.resize(static_cast<std::size_t>(std::ceil(rate)) + 2);
        setReverbDetail(detail);
        reverb.setSampleRate(rate);
        activeOrder=rack.order;
        requestedRack=rack;
        requestedMix={chorus,delay,room};
        for (std::size_t i=0;i<mixes.size();++i) {
            mixes[i].reset(rate,0.02);
            mixes[i].setCurrentAndTargetValue(rack.isActive(i) ? requestedMix[i] : 0.0f);
        }
        feedback.reset(rate,0.03);
        chorusRate.reset(rate,0.03);
        chorusDepth.reset(rate,0.03);
        delayTime.reset(rate,0.05);
        feedback.setCurrentAndTargetValue(detail.delayFeedback);
        chorusRate.setCurrentAndTargetValue(detail.chorusRate);
        chorusDepth.setCurrentAndTargetValue(detail.chorusDepthMs/1000);
        delayTime.setCurrentAndTargetValue(delaySamples(detail));
        clear();
    }

    void setParameters(float chorus, float delay, float room, const EffectsDetail& detail,
                       const EffectRack& rack = {}) noexcept {
        requestedMix={chorus,delay,room};
        requestedRack=rack;
        updateMixTargets();
        feedback.setTargetValue(detail.delayFeedback);
        chorusRate.setTargetValue(detail.chorusRate);
        chorusDepth.setTargetValue(detail.chorusDepthMs/1000);
        delayTime.setTargetValue(delaySamples(detail));
        setReverbDetail(detail);
    }

    void clear() noexcept {
        std::fill(chorusBuffer.begin(), chorusBuffer.end(), Stereo{});
        chorusWrite = delayWrite = delayWritten = 0;
        phase = 0;
        reverb.reset();
    }

    Stereo process(Stereo dry) noexcept {
        // Switch routes at zero wet gain, then fade in the new chain.
        if (activeOrder!=requestedRack.order
            && std::none_of(mixes.begin(),mixes.end(),[](const auto& mix) { return mix.isSmoothing(); })) {
            activeOrder=requestedRack.order;
            clear();
            updateMixTargets();
        }
        for (const auto stage : effectOrders[std::size_t(activeOrder)]) {
            const auto mix=mixes[std::size_t(stage)].getNextValue();
            switch (stage) {
                case EffectStage::chorus: dry=processChorus(dry,mix); break;
                case EffectStage::delay: dry=processDelay(dry,mix); break;
                case EffectStage::reverb: dry=processReverb(dry,mix); break;
            }
        }
        return dry;
    }
};

inline Effects::Stereo Effects::processChorus(Stereo dry, float mix) noexcept {
    const auto modulation = chorusDepth.getNextValue() * std::sin(phase * juce::MathConstants<double>::twoPi);
    const auto chorus = mix * 0.5f;
    const auto chorusLeft=tap(chorusBuffer,chorusWrite,(0.015 + modulation)*rate,chorusBuffer.size());
    const auto chorusRight=tap(chorusBuffer,chorusWrite,(0.019 - modulation)*rate,chorusBuffer.size());
    Stereo output{dry[0] + chorus * (chorusLeft[0] - dry[0]),
                  dry[1] + chorus * (chorusRight[1] - dry[1])};
    chorusBuffer[chorusWrite] = dry;
    if (++chorusWrite == chorusBuffer.size()) chorusWrite = 0;
    phase += chorusRate.getNextValue() / rate;
    if (phase >= 1) phase -= 1;
    return output;
}

inline Effects::Stereo Effects::processDelay(Stereo output, float mix) noexcept {
    const auto echo = tap(delayBuffer,delayWrite,delayTime.getNextValue(),delayWritten);
    const auto feedbackGain=feedback.getNextValue();
    delayBuffer[delayWrite] = {output[0] + feedbackGain * echo[1], output[1] + feedbackGain * echo[0]};
    if (++delayWrite == delayBuffer.size()) delayWrite = 0;
    if (delayWritten<delayBuffer.size()) ++delayWritten;

    const auto delay = mix * 0.58f;
    output[0] += delay * echo[0];
    output[1] += delay * echo[1];
    return output;
}

inline Effects::Stereo Effects::processReverb(Stereo output, float mix) noexcept {
    auto wet = output;
    reverb.processStereo(&wet[0], &wet[1], 1);
    const auto room = mix * 0.55f;
    output[0] += room * wet[0];
    output[1] += room * wet[1];
    return output;
}

}
