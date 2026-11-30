#include "../Source/AnalogVoice.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
constexpr int sampleRate=48000;
constexpr int note=57;
constexpr int noteOnFrame=7200;
constexpr int noteOffFrame=55200;
constexpr int totalFrames=86400;
constexpr int channels=2;

struct TestSignal {
    std::string_view name;
    float level, cutoff, resonance, spacing;
    room::EnvelopeSettings envelope;
};

constexpr room::EnvelopeSettings steady{0.005f,0.1f,1.0f,0.05f};
constexpr std::array signals{
    TestSignal{"oscillator-saw",0.65f,18000,0,0,steady},
    TestSignal{"ladder-closed",0.65f,450,0.15f,0,steady},
    TestSignal{"ladder-resonant",0.65f,850,0.8f,0,steady},
    TestSignal{"ladder-drive-low",0.15f,4000,0.35f,0,steady},
    TestSignal{"ladder-drive-high",0.85f,4000,0.35f,0,steady},
    TestSignal{"ladder-spacing",0.65f,850,0.25f,2,steady},
    TestSignal{"envelope",0.65f,4000,0,0,{0.075f,0.18f,0.55f,0.35f}}
};

void writeLittleEndian(std::ostream& out, std::uint32_t value, int bytes) {
    for (int i=0;i<bytes;++i) out.put(static_cast<char>((value>>(8*i))&0xff));
}

void render(const std::filesystem::path& path, const TestSignal& signal) {
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    constexpr auto dataBytes=totalFrames*channels*2;
    out.write("RIFF",4);
    writeLittleEndian(out,36+dataBytes,4);
    out.write("WAVEfmt ",8);
    writeLittleEndian(out,16,4);
    writeLittleEndian(out,1,2);
    writeLittleEndian(out,channels,2);
    writeLittleEndian(out,sampleRate,4);
    writeLittleEndian(out,sampleRate*channels*2,4);
    writeLittleEndian(out,channels*2,2);
    writeLittleEndian(out,16,2);
    out.write("data",4);
    writeLittleEndian(out,dataBytes,4);

    room::AnalogVoice voice;
    voice.prepare(sampleRate);
    room::Patch patch;
    patch.shape={0,0,0};
    patch.level={signal.level,0,0};
    patch.semitones={0,0,0};
    patch.cutoff=signal.cutoff;
    patch.resonance=signal.resonance;
    patch.filterSpacing=signal.spacing;
    patch.contour=0;
    patch.volume=1;
    patch.amp=signal.envelope;
    voice.setPatch(patch);
    for (int i=0;i<totalFrames;++i) {
        if (i==noteOnFrame) voice.noteOn(note,1);
        if (i==noteOffFrame) voice.noteOff(note);
        for (float sample : voice.nextStereo()) {
            if (!std::isfinite(sample) || std::abs(sample)>1)
                throw std::runtime_error("Non-finite or clipped output while rendering "+std::string(signal.name));
            writeLittleEndian(out,static_cast<std::uint16_t>(std::lround(sample*32767)),2);
        }
    }
    out.close();
}

void writeManifest(const std::filesystem::path& path) {
    std::ofstream out(path);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out << "{\n  \"formatVersion\": 1,\n  \"sampleRate\": " << sampleRate
        << ",\n  \"midiNote\": " << note << ",\n  \"fundamentalHz\": "
        << 440.0*std::exp2((note-69)/12.0)
        << ",\n  \"noteOnMs\": " << 1000*noteOnFrame/sampleRate
        << ",\n  \"holdMs\": " << 1000*(noteOffFrame-noteOnFrame)/sampleRate
        << ",\n  \"signals\": [\n";
    for (std::size_t i=0;i<signals.size();++i) {
        const auto& signal=signals[i];
        const auto& env=signal.envelope;
        out << "    {\"file\": \"" << signal.name << ".wav\", \"osc1Level\": " << signal.level
            << ", \"cutoffHz\": " << signal.cutoff << ", \"resonance\": " << signal.resonance
            << ", \"spacingOctaves\": " << signal.spacing << ", \"ampADSR\": ["
            << env.attack << ", " << env.decay << ", " << env.sustain << ", " << env.release << "]}"
            << (i+1==signals.size() ? "\n" : ",\n");
    }
    out << "  ]\n}\n";
    out.close();
}
}

int main(int argc, char* argv[]) {
    if (argc!=2) {
        std::cerr << "Usage: CalibrationRender <empty output directory>\n";
        return 2;
    }
    try {
        const std::filesystem::path directory=argv[1];
        std::filesystem::create_directories(directory);
        if (!std::filesystem::is_empty(directory))
            throw std::runtime_error("Output directory must be empty.");
        for (const auto& signal : signals)
            render(directory/(std::string(signal.name)+".wav"),signal);
        writeManifest(directory/"calibration.json");
        std::cout << "Rendered " << signals.size() << " calibration signals at " << sampleRate << " Hz.\n";
    } catch (const std::exception& error) {
        std::cerr << "CalibrationRender: " << error.what() << '\n';
        return 1;
    }
}
