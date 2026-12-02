#pragma once

#include <array>
#include <cmath>
#include <numbers>

namespace room {

struct SuitcaseSettings {
    double bassDb=1.25, trebleDb=-0.75, rateHz=3.7, depth=0.42;
    double trimDb=0;
    bool enabled=true;
    bool operator==(const SuitcaseSettings&) const = default;
};

class SuitcasePreamp {
    struct Controls {
        double bassGain, trebleGain, phaseStep, depth, gain, mix;
    };
    Controls target{}, current{};
    double sampleRate=48000, smoothing=0, phase=0;
    double bass=0, treble=0, bassPole=0, treblePole=0;
    double rise=0, fall=0;
    std::array<double,2> optical{0.5,0.5};

public:
    void prepare(double rate, const SuitcaseSettings& settings) {
        sampleRate=rate;
        const auto coefficient=[rate](double seconds) {
            return -std::expm1(-1/(seconds*rate));
        };
        bassPole=coefficient(1/(2*std::numbers::pi*180));
        treblePole=coefficient(1/(2*std::numbers::pi*2400));
        smoothing=coefficient(0.008);
        rise=coefficient(0.014);
        fall=coefficient(0.045);
        setSettings(settings);
        current=target;
        reset();
    }
    void setSettings(const SuitcaseSettings& settings) noexcept {
        target={std::pow(10.0,settings.bassDb/20)-1,std::pow(10.0,settings.trebleDb/20)-1,
                settings.rateHz/sampleRate,settings.depth,std::pow(10.0,settings.trimDb/20),
                settings.enabled ? 1.0 : 0.0};
    }
    void reset() noexcept {
        phase=bass=treble=0;
        optical={0.5,0.5};
    }

    std::array<float,2> process(float dry) noexcept {
        const auto smooth=[this](double& value,double destination) {
            const auto difference=destination-value;
            value=std::abs(difference)<0.0000001 ? destination : value+smoothing*difference;
        };
        smooth(current.bassGain,target.bassGain);
        smooth(current.trebleGain,target.trebleGain);
        smooth(current.phaseStep,target.phaseStep);
        smooth(current.depth,target.depth);
        smooth(current.gain,target.gain);
        smooth(current.mix,target.mix);
        bass+=bassPole*(dry-bass);
        treble+=treblePole*(dry-treble);
        const auto equalized=dry+current.bassGain*bass+current.trebleGain*(dry-treble);
        const auto leftTarget=0.5+0.5*std::cos(2*std::numbers::pi*phase);
        phase+=current.phaseStep;
        phase-=std::floor(phase);
        const std::array opticalTarget{leftTarget,1-leftTarget};
        std::array<float,2> stereo{};
        for (std::size_t channel=0;channel<stereo.size();++channel) {
            const auto change=opticalTarget[channel]-optical[channel];
            optical[channel]+=(change>0 ? rise : fall)*change;
            const auto wet=current.gain*equalized*(1+current.depth*(2*optical[channel]-1));
            stereo[channel]=float(std::lerp(double(dry),wet,current.mix));
        }
        return stereo;
    }
};

}
