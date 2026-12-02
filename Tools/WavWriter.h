#pragma once

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace room::tools {
class WavWriter {
    std::ofstream out;

    void littleEndian(std::uint32_t value,int bytes) {
        for (int i=0;i<bytes;++i) out.put(static_cast<char>((value>>(8*i))&0xff));
    }

public:
    WavWriter(const std::filesystem::path& path,int frames,int channels,int rate)
        : out(path,std::ios::binary) {
        out.exceptions(std::ios::badbit|std::ios::failbit);
        const auto bytes=frames*channels*2;
        out.write("RIFF",4);
        littleEndian(36+bytes,4);
        out.write("WAVEfmt ",8);
        littleEndian(16,4);
        littleEndian(1,2);
        littleEndian(channels,2);
        littleEndian(rate,4);
        littleEndian(rate*channels*2,4);
        littleEndian(channels*2,2);
        littleEndian(16,2);
        out.write("data",4);
        littleEndian(bytes,4);
    }

    void sample(float value) {
        if (!std::isfinite(value) || std::abs(value)>1)
            throw std::runtime_error("Non-finite or clipped WAV sample");
        littleEndian(static_cast<std::uint16_t>(std::lround(value*32767)),2);
    }

    void close() { out.close(); }
};
}
