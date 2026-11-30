#include "../Source/Effects.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkAtRate(double rate) {
    room::Effects effects;
    const auto process=[&](float sample) { return effects.process({sample,sample}); };
    effects.prepare(rate, 0, 0, 0);
    for (int i = 0; i < int(rate); ++i) {
        const float dry = i % 2 == 0 ? 0.25f : -0.25f;
        const auto sample = effects.process({dry,-dry});
        require(sample[0] == dry && sample[1] == -dry, "Dry stereo output changed");
    }

    effects.prepare(rate, 1, 0, 0);
    process(0.5f);
    float stereoDifference = 0;
    for (int i = 0; i < int(rate * 0.025); ++i) {
        const auto sample = process(0);
        stereoDifference += std::abs(sample[0] - sample[1]);
    }
    require(stereoDifference > 0.1f, "Chorus produced no stereo signal");

    effects.prepare(rate, 0, 1, 0);
    process(0.5f);
    const auto echoTime = std::lround(rate * 0.28);
    for (int i = 1; i < echoTime; ++i)
        require(process(0)[0] == 0, "Delay returned an early echo");
    require(std::abs(process(0)[0] - 0.29f) < 0.00001f, "Incorrect delay echo");

    effects.prepare(rate, 0, 0, 1);
    process(0.5f);
    float tail = 0;
    for (int i = 0; i < int(rate * 0.25); ++i) {
        const auto sample = process(0);
        require(std::isfinite(sample[0]) && std::isfinite(sample[1]), "Invalid reverb sample");
        tail += std::abs(sample[0]) + std::abs(sample[1]);
    }
    require(tail > 0.05f, "Reverb produced no tail");

    effects.prepare(rate, 1, 1, 1);
    for (int i = 0; i < int(rate * 0.4); ++i)
        process(i == 0 ? 0.5f : 0.0f);
    effects.clear();
    for (int i = 0; i < int(rate); ++i) {
        const auto sample = process(0);
        require(sample[0] == 0 && sample[1] == 0, "Panic left an effect tail");
    }
}

void checkEffectDetails() {
    room::Effects effects;
    room::EffectsDetail settings;
    constexpr double rate=48000;
    settings.delayTimeMs=125;
    settings.delayFeedback=0.5f;
    effects.prepare(rate,0,1,0,settings);
    effects.process({0.5f,0});
    for (int i=1;i<=12000;++i) {
        const auto output=effects.process({0,0});
        const float expectedLeft=i==6000 ? 0.29f : 0.0f;
        const float expectedRight=i==12000 ? 0.145f : 0.0f;
        require(std::abs(output[0]-expectedLeft)<0.00001f && std::abs(output[1]-expectedRight)<0.00001f,
                "Delay time or ping-pong feedback was incorrect");
    }
    settings.delayTimeMs=1000;
    settings.delayFeedback=0;
    effects.clear();
    effects.setParameters(0,1,0,settings);
    for (int i=0;i<4800;++i) effects.process({0,0});
    effects.process({0.5f,0});
    for (int i=1;i<48000;++i)
        require(effects.process({0,0})[0]==0,"Updated delay returned an early echo");
    require(std::abs(effects.process({0,0})[0]-0.29f)<0.00001f,"Updated maximum delay was incorrect");

    auto chorusRender=[&](double speed, double depth) {
        room::EffectsDetail detail;
        detail.chorusRate=speed;
        detail.chorusDepthMs=depth;
        effects.prepare(rate,1,0,0,detail);
        std::vector<float> output;
        for (int i=0;i<4800;++i) {
            const auto dry=float(0.3*std::sin(juce::MathConstants<double>::twoPi*440*i/rate));
            output.push_back(effects.process({dry,dry})[1]);
        }
        return output;
    };
    require(chorusRender(0.5,0)==chorusRender(5,0),"Chorus rate changed a fixed tap with zero depth");
    require(chorusRender(0.5,3)!=chorusRender(5,3),"Chorus rate did not change modulation");
    require(chorusRender(0.5,0)!=chorusRender(0.5,9),"Chorus depth did not change modulation");

    auto reverbTail=[&](float roomSize, float damping) {
        room::EffectsDetail detail;
        detail.reverbSize=roomSize;
        detail.reverbDamping=damping;
        effects.prepare(rate,0,0,1,detail);
        effects.process({0.5f,0.5f});
        double energy=0;
        for (int i=0;i<48000;++i) {
            const auto output=effects.process({0,0});
            if (i>=12000) energy+=output[0]*output[0]+output[1]*output[1];
        }
        return energy;
    };
    require(reverbTail(1,0.5f)>2*reverbTail(0,0.5f),"Reverb size did not change the late tail");
    require(reverbTail(0.8f,0)>2*reverbTail(0.8f,1),"Reverb damping did not change the late tail");
}

void checkRack() {
    constexpr double rate=48000;
    room::Effects effects;
    room::EffectsDetail detail;
    detail.delayTimeMs=40;
    room::EffectRack rack;
    rack.installed={false,false,true};
    rack.bypassed={false,false,true};
    effects.prepare(rate,1,1,1,detail,rack);
    for (int i=0;i<rate/4;++i) {
        const float dry=i%2==0 ? 0.25f : -0.25f;
        const auto output=effects.process({dry,-dry});
        require(output[0]==dry && output[1]==-dry,"Bypassed rack altered dry output");
    }
    effects.clear();
    rack.installed[1]=true;
    effects.setParameters(1,1,1,detail,rack);
    for (int i=0;i<1920;++i) effects.process({0,0});
    require(effects.process({0.5f,0})[0]==0.5f,"Other effects leaked through bypass");
    for (int i=1;i<1920;++i) effects.process({0,0});
    require(std::abs(effects.process({0,0})[0]-0.29f)<0.00001f,
            "Re-enabling delay did not restore its mix");

    room::Effects original, reordered, switched;
    room::EffectRack newRack;
    newRack.order=2; // Delay, chorus, reverb
    original.prepare(rate,0.9f,0.8f,0,detail);
    reordered.prepare(rate,0.9f,0.8f,0,detail,newRack);
    switched.prepare(rate,0,0,0,detail);
    switched.setParameters(0.9f,0.8f,0,detail,newRack);
    double difference=0;
    for (int i=0;i<12000;++i) {
        const float sample=i<4000 ? 0.0f : float(0.3*std::sin(juce::MathConstants<double>::twoPi*440*i/rate));
        const auto a=original.process({sample,sample});
        const auto b=reordered.process({sample,sample});
        const auto runtime=switched.process({sample,sample});
        require(runtime==b,"Runtime routing did not match the selected order after the ramp");
        difference+=std::abs(a[0]-b[0])+std::abs(a[1]-b[1]);
    }
    require(difference>0.1,"Changing rack order did not change signal routing");
}
}

int main() {
    try {
        for (double rate : {44100.0, 48000.0, 96000.0})
            checkAtRate(rate);
        checkEffectDetails();
        checkRack();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
