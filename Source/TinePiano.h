#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace room {

struct TineSettings {
    float bell = 0.32f;
    float pickup = 0.18f;
    float damping = 0.5f;
    bool operator==(const TineSettings&) const = default;
};

class TinePiano {
    struct Mode {
        double x=0, y=0, cosine=1, sine=0;
        void tune(double frequency, double decay, double rate) {
            const auto angle=2*std::numbers::pi*frequency/rate;
            const auto radius=std::exp(-1/(decay*rate));
            cosine=radius*std::cos(angle);
            sine=radius*std::sin(angle);
        }
        float next() {
            const auto nextX=cosine*x-sine*y;
            y=sine*x+cosine*y;
            x=nextX;
            return float(y);
        }
    };
    struct Voice {
        int key=-1;
        bool held=false, sustained=false;
        std::uint64_t age=0;
        std::array<Mode,3> modes;
        int attackRemaining=0;
        float gate=0, strike=0;
    };
    std::array<Voice,16> voices;
    TineSettings settings;
    double rate=48000;
    float bend=0;
    bool sustain=false;
    std::uint64_t noteCounter=0;
    float attackStep=0, releaseMultiplier=0;
    float dcPole=0, previousInput=0, previousOutput=0;

    void tune(Voice& voice) const {
        const auto frequency=440*std::exp2((voice.key%128-69+double(bend))/12);
        const auto registerScale=std::clamp(std::sqrt(220/frequency),0.4,1.8);
        constexpr std::array ratios{1.0,2.74,6.9}, decays{1.7,0.36,0.095};
        for (std::size_t i=0;i<ratios.size();++i) {
            auto& mode=voice.modes[i];
            if (frequency*ratios[i]<rate*0.44)
                mode.tune(frequency*ratios[i],decays[i]*registerScale,rate);
            else mode={};
        }
    }

public:
    static constexpr int auditionKeyOffset=256;
    void prepare(double sampleRate) {
        rate=sampleRate;
        attackStep=float(1/(0.0015*rate));
        dcPole=float(std::exp(-2*std::numbers::pi*6/rate));
        panic();
        setSettings(settings);
    }
    void setSettings(const TineSettings& value) {
        settings=value;
        releaseMultiplier=float(std::exp(-1/(rate*std::lerp(0.105,0.025,double(settings.damping)))));
    }
    void noteOn(int key, float velocity) {
        if (key<0 || key>=auditionKeyOffset+128) return;
        auto target=std::find_if(voices.begin(),voices.end(),[key](const auto& voice) { return voice.key==key; });
        if (target==voices.end())
            target=std::find_if(voices.begin(),voices.end(),[](const auto& voice) { return voice.key<0; });
        if (target==voices.end())
            target=std::min_element(voices.begin(),voices.end(),[](const auto& a,const auto& b) {
                return a.held!=b.held ? !a.held : a.age<b.age;
            });
        *target={};
        target->key=key;
        target->held=true;
        target->age=++noteCounter;
        target->attackRemaining=std::max(1,int(std::ceil(0.0015*rate)));
        target->strike=std::clamp(velocity,0.f,1.f);
        tune(*target);
        const auto force=target->strike;
        target->modes[0].x=0.62*force;
        if (target->modes[1].sine!=0) target->modes[1].x=0.35*force*force;
        if (target->modes[2].sine!=0) target->modes[2].x=0.2*force*force*force;
    }
    void noteOff(int key, bool allowSustain=true) {
        for (auto& voice : voices)
            if (voice.key==key && voice.held) {
                voice.held=false;
                voice.sustained=allowSustain && sustain;
            }
    }
    void sustainPedal(bool down) {
        sustain=down;
        if (!down) for (auto& voice : voices) voice.sustained=false;
    }
    void pitchBend(float semitones) {
        if (bend==semitones) return;
        bend=semitones;
        for (auto& voice : voices) if (voice.key>=0) tune(voice);
    }
    void panic() {
        voices={};
        bend=0;
        sustain=false;
        noteCounter=0;
        previousInput=previousOutput=0;
    }
    float next() {
        float output=0;
        bool sounding=false;
        for (auto& voice : voices) {
            if (voice.key<0) continue;
            // A hammer strike still excites the tine when on/off arrive in one block.
            if (voice.attackRemaining>0) {
                --voice.attackRemaining;
                voice.gate=std::min(1.f,voice.gate+attackStep);
            } else if (!voice.held && !voice.sustained) {
                voice.gate*=releaseMultiplier;
            }
            const auto fundamental=voice.modes[0].next();
            const auto overtone=voice.modes[1].next();
            const auto strike=voice.modes[2].next();
            if (voice.gate<0.00001f || std::abs(voice.modes[0].x)+std::abs(voice.modes[0].y)<0.00001) {
                voice.key=-1;
                continue;
            }
            sounding=true;
            const auto motion=fundamental+(0.10f+0.90f*settings.bell)*overtone
                                         +(0.05f+0.65f*settings.bell)*strike;
            const auto drive=settings.pickup*voice.strike;
            const auto pickup=motion/(1+0.20f*drive*std::abs(motion))+0.12f*drive*motion*motion;
            output+=voice.gate*pickup;
        }
        if (!sounding) {
            previousInput=previousOutput=0;
            return 0;
        }
        // Remove pickup DC and keep the summing bus linear below its peak guard.
        const float input=0.36f*output;
        const float signal=input-previousInput+dcPole*previousOutput;
        previousInput=input;
        previousOutput=signal;
        constexpr float knee=0.82f, headroom=0.16f;
        const auto over=std::abs(signal)-knee;
        return over<=0 ? signal : std::copysign(knee+over/(1+over/headroom),signal);
    }
};

}
