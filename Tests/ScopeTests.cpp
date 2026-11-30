#include "../Source/ScopeCapture.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkAtRate(double rate, int decimation) {
    room::ScopeCapture capture;
    capture.prepare(rate, 1);
    for (int i = 0; i < decimation * 10 + 1; ++i)
        require(capture.push(1, 1) == nullptr, "Partial frame was published");
    capture.reset(2);

    const room::ScopeFrame* frame = nullptr;
    for (std::size_t i = 0; i < room::ScopeFrame::visibleSamples + room::ScopeFrame::triggerSamples; ++i) {
        const float signal = i < 8 ? -0.5f : 0.5f;
        for (int j = 0; j < decimation; ++j) {
            const float left = j % 2 == 0 ? signal * 0.5f : signal * 1.5f;
            frame = capture.push(left, -signal);
            const bool complete = i + 1 == room::ScopeFrame::visibleSamples + room::ScopeFrame::triggerSamples
                && j + 1 == decimation;
            require((frame != nullptr) == complete, "Frame timing was incorrect");
        }
    }
    require(frame->generation == 2, "Frame kept the previous generation");
    require(frame->samples.front()[0] == -0.5f && frame->samples.front()[1] == 0.5f,
            "Decimation or channel routing was incorrect");
    require(frame->triggerOffset() == 8, "The trace did not align to the rising crossing");
}
}

int main() {
    try {
        checkAtRate(44100, 4);
        checkAtRate(48000, 4);
        checkAtRate(96000, 8);
    } catch (const std::exception& failure) {
        std::cerr << failure.what() << '\n';
        return 1;
    }
}
