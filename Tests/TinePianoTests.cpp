#include "../Source/TinePiano.h"
#include "../Source/SuitcasePreamp.h"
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
    piano.sustainPedal(true);
    const int preview=room::TinePiano::auditionKeyOffset+69;
    piano.noteOn(preview,0.8f);
    require(toneEnergy(piano,rate,440,rate/4)>0.03,"Audition note did not sound");
    piano.noteOff(preview,false);
    for (int i=0;i<rate*2;++i) piano.next();
    require(piano.next()==0,"Pedal held an internal audition note");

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

void checkStrikeVoicing(int rate) {
    const auto modalRatio=[rate](int key,float velocity,int startMs,int endMs) {
        room::TinePiano piano;
        piano.prepare(rate);
        piano.noteOn(key,velocity);
        const auto pitch=440*std::exp2((key-69)/12.0);
        const int start=rate*startMs/1000, end=rate*endMs/1000;
        double baseSin=0,baseCos=0,bellSin=0,bellCos=0;
        for (int i=0;i<end;++i) {
            const auto sample=piano.next();
            if (i<start) continue;
            const auto window=0.5-0.5*std::cos(2*std::numbers::pi*(i-start)/(end-start-1));
            const auto phase=2*std::numbers::pi*pitch*i/rate;
            baseSin+=sample*window*std::sin(phase);
            baseCos+=sample*window*std::cos(phase);
            bellSin+=sample*window*std::sin(phase*room::TinePiano::modeRatios[2]);
            bellCos+=sample*window*std::cos(phase*room::TinePiano::modeRatios[2]);
        }
        return std::hypot(bellSin,bellCos)/std::hypot(baseSin,baseCos);
    };
    for (int key : {45,57,69}) {
        const auto soft=modalRatio(key,32.f/127,0,40);
        const auto medium=modalRatio(key,76.f/127,0,40);
        const auto hard=modalRatio(key,115.f/127,0,40);
        require(soft<medium && medium<hard,"Hammer brightness did not track velocity");
        require(hard>2*modalRatio(key,115.f/127,160,240),"Strike mode did not decay after the attack");
        require(hard<0.1,"Hard strike mode dominated the fundamental");
    }
}

void checkPreamp(int rate) {
    room::SuitcasePreamp preamp;
    preamp.prepare(rate,{0,0,4,0});
    for (int i=0;i<rate/10;++i) {
        const float sample=i%2==0 ? 0.25f : -0.25f;
        require(preamp.process(sample)==std::array{sample,sample},"Flat preamp changed the input");
    }
    preamp.prepare(rate,{0,0,4,0.5});
    float leftAhead=0,rightAhead=0;
    for (int i=0;i<rate;++i) {
        const auto frame=preamp.process(0.25f);
        require(frame[0]>=0.125f && frame[0]<=0.375f
             && frame[1]>=0.125f && frame[1]<=0.375f,"Tremolo exceeded the gain range");
        leftAhead=std::max(leftAhead,frame[0]-frame[1]);
        rightAhead=std::max(rightAhead,frame[1]-frame[0]);
    }
    require(leftAhead>0.1f && rightAhead>0.1f,"Stereo tremolo did not alternate channels");
    preamp.setSettings({1.25,-0.75,4,0.5,-1.4,false});
    for (int i=0;i<rate/4;++i) preamp.process(0.25f);
    require(preamp.process(0.25f)==std::array{0.25f,0.25f},"Live bypass did not restore dry output");
}
}

int main() {
    try {
        for (int rate : {44100,48000,96000}) {
            checkAtRate(rate);
            checkPreamp(rate);
            checkStrikeVoicing(rate);
        }
        checkCleanSumming();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
