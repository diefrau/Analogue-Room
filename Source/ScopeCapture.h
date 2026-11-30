#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace room {

struct ScopeFrame {
    static constexpr std::size_t visibleSamples = 512;
    static constexpr std::size_t triggerSamples = 256;
    std::array<std::array<float, 2>, visibleSamples + triggerSamples> samples{};
    unsigned generation = 0;

    std::size_t triggerOffset() const noexcept {
        for (std::size_t i = 1; i <= triggerSamples; ++i) {
            if (samples[i - 1][0] <= 0 && samples[i][0] > 0)
                return i;
        }
        return 0;
    }
};

class ScopeCapture {
    ScopeFrame frame;
    std::array<float, 2> sum{};
    std::size_t write = 0;
    int decimation = 4;
    int count = 0;

public:
    void prepare(double sampleRate, unsigned generation) noexcept {
        decimation = std::max(1, static_cast<int>(std::lround(sampleRate / 12000.0)));
        reset(generation);
    }

    void reset(unsigned generation) noexcept {
        frame.generation = generation;
        write = 0;
        count = 0;
        sum = {};
    }

    // The returned frame is complete and is reused by subsequent calls.
    const ScopeFrame* push(float left, float right) noexcept {
        sum[0] += left;
        sum[1] += right;
        if (++count < decimation) return nullptr;

        frame.samples[write++] = {sum[0] / float(decimation), sum[1] / float(decimation)};
        count = 0;
        sum = {};
        if (write < frame.samples.size()) return nullptr;

        write = 0;
        return &frame;
    }
};

}
