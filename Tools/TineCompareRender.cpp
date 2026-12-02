#include "../Source/TinePiano.h"
#include "../Source/SuitcasePreamp.h"
#include "WavWriter.h"
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr int rate=48000;
constexpr int noteOn=7200, hold=48000, frames=86400;
constexpr std::array notes{45,57,69};
constexpr std::array velocities{32,76,115};
constexpr room::SuitcaseSettings preampSettings;

double renderPair(const std::filesystem::path& directory,const std::string& name,int note,int velocity) {
    room::TinePiano piano;
    room::SuitcasePreamp preamp;
    piano.prepare(rate);
    preamp.prepare(rate,preampSettings);
    std::vector<float> dry;
    std::vector<std::array<float,2>> wet;
    dry.reserve(frames);
    wet.reserve(frames);
    double dryEnergy=0,wetEnergy=0;
    for (int i=0;i<frames;++i) {
        if (i==noteOn) piano.noteOn(note,float(velocity)/127.f);
        if (i==noteOn+hold) piano.noteOff(note);
        const auto sample=piano.next();
        const auto stereo=preamp.process(sample);
        if (i>=noteOn && i<noteOn+hold) {
            dryEnergy+=double(sample)*sample;
            wetEnergy+=(double(stereo[0])*stereo[0]+double(stereo[1])*stereo[1])*0.5;
        }
        dry.push_back(sample);
        wet.push_back(stereo);
    }
    if (dryEnergy<=0 || wetEnergy<=0)
        throw std::runtime_error("Silent strike in "+name);
    const auto gain=std::sqrt(dryEnergy/wetEnergy);
    room::tools::WavWriter dryFile(directory/(name+"-dry.wav"),frames,2,rate);
    room::tools::WavWriter wetFile(directory/(name+"-suitcase.wav"),frames,2,rate);
    for (int i=0;i<frames;++i) {
        dryFile.sample(dry[i]);
        dryFile.sample(dry[i]);
        for (const auto channel : wet[i]) wetFile.sample(float(channel*gain));
    }
    dryFile.close();
    wetFile.close();
    return gain;
}
}

int main(int argc,char* argv[]) {
    if (argc!=2) {
        std::cerr << "Usage: TineCompareRender <empty output directory>\n";
        return 2;
    }
    try {
        const std::filesystem::path directory=argv[1];
        std::filesystem::create_directories(directory);
        if (!std::filesystem::is_empty(directory))
            throw std::runtime_error("Output directory must be empty.");
        std::ofstream manifest(directory/"tine-comparison.json");
        manifest.exceptions(std::ios::badbit|std::ios::failbit);
        manifest << std::setprecision(10)
                 << "{\n  \"formatVersion\": 1,\n  \"sampleRate\": " << rate
                 << ",\n  \"noteOnMs\": " << 1000*noteOn/rate
                 << ",\n  \"holdMs\": " << 1000*hold/rate
                 << ",\n  \"preamp\": {\"bassDb\": " << preampSettings.bassDb
                 << ", \"trebleDb\": " << preampSettings.trebleDb
                 << ", \"rateHz\": " << preampSettings.rateHz
                 << ", \"depth\": " << preampSettings.depth << "},\n  \"pairs\": [\n";
        bool first=true;
        for (const auto note : notes) for (const auto velocity : velocities) {
            const auto name="note-"+std::to_string(note)+"-vel-"+std::to_string(velocity);
            const auto gain=renderPair(directory,name,note,velocity);
            manifest << (first ? "" : ",\n") << "    {\"name\": \"" << name << "\", \"note\": " << note
                     << ", \"velocity\": " << velocity << ", \"wetGainDb\": " << 20*std::log10(gain) << "}";
            first=false;
        }
        manifest << "\n  ]\n}\n";
        manifest.close();
        std::cout << "Rendered " << notes.size()*velocities.size() << " level-matched dry/Suitcase pairs.\n";
    } catch (const std::exception& error) {
        std::cerr << "TineCompareRender: " << error.what() << '\n';
        return 1;
    }
}
