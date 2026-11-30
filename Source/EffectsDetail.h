#pragma once
#include <array>

namespace room {

struct EffectsDetail {
    double chorusRate = 0.33;
    double chorusDepthMs = 3;
    double delayTimeMs = 280;
    float delayFeedback = 0.32f;
    float reverbSize = 0.48f;
    float reverbDamping = 0.56f;
    bool operator==(const EffectsDetail&) const = default;
};

enum class EffectStage { chorus, delay, reverb };
inline constexpr std::array effectOrders{
    std::array{EffectStage::chorus,EffectStage::delay,EffectStage::reverb},
    std::array{EffectStage::chorus,EffectStage::reverb,EffectStage::delay},
    std::array{EffectStage::delay,EffectStage::chorus,EffectStage::reverb},
    std::array{EffectStage::delay,EffectStage::reverb,EffectStage::chorus},
    std::array{EffectStage::reverb,EffectStage::chorus,EffectStage::delay},
    std::array{EffectStage::reverb,EffectStage::delay,EffectStage::chorus}
};
struct EffectRack {
    int order = 0;
    std::array<bool,3> bypassed{};
    std::array<bool,3> installed{true,true,true};
    bool operator==(const EffectRack&) const = default;

    bool isActive(std::size_t stage) const noexcept {
        return installed[stage] && !bypassed[stage];
    }
};

}
