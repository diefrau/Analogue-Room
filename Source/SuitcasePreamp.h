#pragma once

#include <array>
#include <cmath>
#include <numbers>

namespace room {

struct SuitcaseSettings {
    double bassDb=1.25, trebleDb=-0.75, rateHz=3.7, depth=0.42;
};

class SuitcasePreamp {
    double phase=0, phaseStep=0;
    double bass=0, treble=0, bassPole=0, treblePole=0;
    double bassGain=0, trebleGain=0, depth=0;
    double rise=0, fall=0;
    std::array<double,2> optical{0.5,0.5};

public:
    void prepare(double rate, const SuitcaseSettings& settings) {
        const auto coefficient=[rate](double seconds) {
            return -std::expm1(-1/(seconds*rate));
        };
        bassPole=coefficient(1/(2*std::numbers::pi*180));
        treblePole=coefficient(1/(2*std::numbers::pi*2400));
        bassGain=std::pow(10.0,settings.bassDb/20)-1;
        trebleGain=std::pow(10.0,settings.trebleDb/20)-1;
        phaseStep=settings.rateHz/rate;
        depth=settings.depth;
        rise=coefficient(0.014);
        fall=coefficient(0.045);
        phase=bass=treble=0;
        optical={0.5,0.5};
    }

    std::array<float,2> process(float dry) noexcept {
        bass+=bassPole*(dry-bass);
        treble+=treblePole*(dry-treble);
        const auto equalized=dry+bassGain*bass+trebleGain*(dry-treble);
        const auto leftTarget=0.5+0.5*std::cos(2*std::numbers::pi*phase);
        phase+=phaseStep;
        phase-=std::floor(phase);
        const std::array target{leftTarget,1-leftTarget};
        std::array<float,2> stereo{};
        for (std::size_t channel=0;channel<stereo.size();++channel) {
            const auto change=target[channel]-optical[channel];
            optical[channel]+=(change>0 ? rise : fall)*change;
            stereo[channel]=float(equalized*(1+depth*(2*optical[channel]-1)));
        }
        return stereo;
    }
};

}
