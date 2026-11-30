#include "../Source/AnalogVoice.h"
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace room;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void checkAtRate(int rate) {
    AnalogVoice voice;
    voice.prepare(rate);
    Patch p;
    p.level = {1,0,0};
    p.shape = {0,0,0};
    p.cutoff = 12000;
    p.contour = 0;
    p.amp = {0.001f,0.01f,1,0.025f};
    voice.setPatch(p);
    require(voice.next()==0,"silent startup");
    voice.noteOn(69,1);
    int crossings=0;
    float previous=0;
    for(int i=0;i<rate;++i) {
        auto sample=voice.next();
        if(i>=rate/2 && sample>0 && previous<=0) ++crossings;
        previous=sample;
    }
    require(std::abs(crossings*2-440)<=2,"A4 oscillator pitch");
    voice.noteOn(128+74,.9f);
    require(voice.activeNote()==74,"last note priority");
    voice.noteOff(74);
    require(voice.activeNote()==74,"independent MIDI and typing inputs");
    voice.noteOff(128+74);
    require(voice.activeNote()==69,"return to held note");
    voice.noteOff(69);
    for(int i=0;i<rate;++i) voice.next();
    require(voice.next()==0,"release must reach silence");
    p.cutoff=30; p.resonance=0;
    voice.setPatch(p); voice.noteOn(69,1);
    auto energy=[&]() {
        double sum=0;
        for(int i=0;i<rate/3;++i) {
            float x=voice.next();
            if(i>rate/8) sum+=x*x;
        }
        return sum;
    };
    double closed=energy();
    p.cutoff=12000; voice.setPatch(p);
    require(energy()>100*closed,"audible cutoff sweep");
    p.resonance=1; p.contour=6; p.noise=1; p.semitones={24,24,24};
    p.filterSpacing=4; p.oscillatorSync=true;
    p.modulation.fmDepth=1;
    p.modulation.buses[0]={ModSource::lfo,ModDestination::pitch,1};
    p.modulation.buses[1]={ModSource::filterEnvelope,ModDestination::cutoff,1};
    voice.setPatch(p); voice.noteOn(127,1);
    for(int i=0;i<rate;++i) {
        for (float x : voice.nextStereo())
            require(std::isfinite(x) && std::abs(x)<=1,"bounded output at extreme settings");
    }
    voice.panic();
    require(voice.activeNote()==-1 && voice.next()==0,"panic clears voice and filter");
}
void checkFilterSpacing() {
    auto channelEnergy=[](float spacing) {
        AnalogVoice voice;
        voice.prepare(48000);
        Patch patch;
        patch.cutoff=500;
        patch.contour=0;
        patch.resonance=0;
        patch.filterSpacing=spacing;
        voice.setPatch(patch);
        voice.noteOn(81,1);
        std::array<double,2> energy{};
        for (int i=0;i<12000;++i) {
            const auto sample=voice.nextStereo();
            if (i>=6000)
                for (int ch=0;ch<2;++ch) energy[ch]+=sample[ch]*sample[ch];
        }
        return energy;
    };
    const auto centered=channelEnergy(0);
    const auto positive=channelEnergy(3);
    const auto negative=channelEnergy(-3);
    require(centered[0]==centered[1],"zero spacing altered stereo balance");
    require(positive[1]>10*positive[0],"positive spacing did not separate filter cutoffs");
    require(std::abs(positive[0]-negative[1])<0.00001 && std::abs(positive[1]-negative[0])<0.00001,
            "spacing sign did not swap filter cutoffs");
}
void checkOscillatorSync() {
    auto periodError=[](bool sync, float shape) {
        AnalogVoice voice;
        voice.prepare(48000);
        Patch patch;
        patch.shape[1]=shape;
        patch.level={0,1,0};
        patch.semitones[0]=float(12*std::log2(400.0/440.0));
        patch.semitones[1]=patch.semitones[0]+7;
        patch.oscillatorSync=sync;
        patch.cutoff=7000;
        voice.setPatch(patch);
        voice.noteOn(69,1);
        for (int i=0;i<12000;++i) voice.next();
        std::array<float,120> period{};
        double error=0;
        for (auto& sample : period) sample=voice.next();
        for (float sample : period) error+=std::pow(sample-voice.next(),2);
        return error;
    };
    for (float shape : {0.0f,0.4f,1.0f}) {
        const auto free=periodError(false,shape);
        require(free>0.01 && periodError(true,shape)<free*0.001,
                "OSC 2 did not repeat at OSC 1's period with sync enabled");
    }
}
void checkFmSideband() {
    auto sideband=[](float depth) {
        AnalogVoice voice;
        voice.prepare(48000);
        Patch patch;
        patch.shape={0,0,0};
        patch.level={1,0,0};
        patch.semitones={0,0,-12};
        patch.cutoff=12000;
        patch.contour=0;
        patch.modulation.fmDepth=depth;
        voice.setPatch(patch);
        voice.noteOn(69,1);
        double cosine=0, sine=0;
        for (int i=0;i<48000;++i) {
            const auto sample=voice.next();
            if (i>=24000) {
                const auto phase=2*std::numbers::pi*220*i/48000;
                cosine+=sample*std::cos(phase);
                sine+=sample*std::sin(phase);
            }
        }
        return std::hypot(cosine,sine);
    };
    const auto dry=sideband(0);
    require(sideband(0.5f)>100*std::max(0.01,dry),
            "OSC 3 FM produced no sideband with OSC 3 muted in the mixer");
}
void checkModulationBuses() {
    AnalogVoice voice;
    voice.prepare(48000);
    Patch patch;
    patch.shape={0,0,0};
    patch.level={1,0,0};
    patch.cutoff=12000;
    patch.contour=0;
    patch.modulation.buses={ModBus{ModSource::velocity,ModDestination::pitch,1},
                            ModBus{ModSource::modWheel,ModDestination::pitch,-1}};
    voice.setPatch(patch);
    voice.noteOn(69,1);
    auto frequency=[&]() {
        int crossings=0;
        float previous=0;
        for (int i=0;i<48000;++i) {
            const auto sample=voice.next();
            if (i>=24000 && sample>0 && previous<=0) ++crossings;
            previous=sample;
        }
        return crossings*2;
    };
    require(std::abs(frequency()-880)<=2,"velocity bus did not raise pitch by an octave");
    voice.modWheel(1);
    require(std::abs(frequency()-440)<=2,"MIDI wheel bus did not cancel the velocity bus");
}
int main() {
    for(int rate : {44100,48000,96000,192000}) checkAtRate(rate);
    checkFilterSpacing();
    checkOscillatorSync();
    checkFmSideband();
    checkModulationBuses();
    std::cout<<"Voice regression, stereo filtering, sync, FM and modulation buses passed.\n";
}
