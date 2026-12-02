#include "../Source/TinePiano.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}

double toneEnergy(room::TinePiano& piano,int rate,double hertz,int samples) {
    double a=0,b=0;
    for (int i=0;i<samples;++i) {
        const auto signal=piano.next();
        const auto angle=2*std::numbers::pi*hertz*i/rate;
        a+=signal*std::cos(angle);
        b+=signal*std::sin(angle);
    }
    return std::hypot(a,b)/samples;
}

void checkAtRate(int rate) {
    room::TinePiano piano;
    piano.prepare(rate);
    require(piano.next()==0,"Startup must be silent");
    piano.noteOn(69,0.8f);
    piano.noteOff(69);
    require(toneEnergy(piano,rate,440,rate/50)>0.02,"A tap inside one block lost its hammer strike");
    piano.panic();
    piano.noteOn(69,0.25f);
    const auto soft=toneEnergy(piano,rate,440,rate/4);
    require(soft>0.01,"A4 fundamental missing");
    piano.panic();
    piano.noteOn(69,1);
    const auto hard=toneEnergy(piano,rate,440,rate/4);
    require(hard>2*soft,"Velocity did not increase the strike");
    piano.panic();
    piano.noteOn(69,0.8f);
    piano.noteOn(128+64,0.8f);
    const auto a=toneEnergy(piano,rate,440,rate/4);
    const auto e=toneEnergy(piano,rate,440*std::exp2(-5.0/12),rate/4);
    require(a>0.03 && e>0.03,"Two input notes did not both sound");
    piano.sustainPedal(true);
    piano.noteOff(69);
    piano.noteOff(128+64);
    require(toneEnergy(piano,rate,440,rate/4)>0.02,"Sustain did not hold a released note");
    piano.sustainPedal(false);
    for (int i=0;i<rate*2;++i) piano.next();
    require(piano.next()==0,"The damper did not reach silence");

    for (int key=36;key<64;++key) piano.noteOn(key,1);
    piano.pitchBend(2);
    for (int i=0;i<rate/8;++i) {
        const auto sample=piano.next();
        require(std::isfinite(sample) && std::abs(sample)<1,"Polyphonic output exceeded bounds");
    }
    piano.panic();
    require(piano.next()==0,"Panic did not silence all voices");
}

void checkCleanSumming() {
    room::TinePiano first, second, chord;
    room::TineSettings settings;
    settings.pickup=0;
    for (auto* piano : {&first,&second,&chord}) {
        piano->prepare(48000);
        piano->setSettings(settings);
    }
    first.noteOn(57,0.8f);
    second.noteOn(64,0.8f);
    chord.noteOn(57,0.8f);
    chord.noteOn(64,0.8f);
    for (int i=0;i<12000;++i)
        require(std::abs(chord.next()-first.next()-second.next())<0.00005f,
                "The summing bus distorted a normal two-note chord");
}
}

int main() {
    try {
        for (int rate : {44100,48000,96000}) checkAtRate(rate);
        checkCleanSumming();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
