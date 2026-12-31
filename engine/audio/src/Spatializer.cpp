// SPDX-License-Identifier: MIT
#include "Spatializer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "kay/audio/Mixer.h"

namespace kay::audio
{
namespace
{

// How far to a side a sound goes, from 0 to 1: with 1 the other ear would hear nothing, which never happens
// to two ears on the same head, and tires who wears headphones.
constexpr f32 kWidth = 0.85f;

} // namespace

EarGains earGains(const math::Vec3& direction)
{
    // An angle from 0, all left, to a right one, all right: the squares of sine and cosine add up to 1.
    const f32 side = std::clamp(direction.x, -1.0f, 1.0f) * kWidth;
    const f32 angle = (side + 1.0f) * 0.25f * math::kPi;
    return {std::numbers::sqrt2_v<f32> * std::cos(angle), std::numbers::sqrt2_v<f32> * std::sin(angle)};
}

const ma_node_vtable Spatializer::kTable{&Spatializer::process, nullptr, 1, 1, 0};

Spatializer::~Spatializer()
{
    if (m_created)
    {
        ma_node_uninit(&m_stage.base, nullptr);
    }
}

ma_result Spatializer::create(ma_node_graph& graph)
{
    constexpr ma_uint32 kNodeChannels = Mixer::kChannels;
    ma_node_config config = ma_node_config_init();
    config.vtable = &kTable;
    config.pInputChannels = &kNodeChannels;
    config.pOutputChannels = &kNodeChannels;
    const ma_result result = ma_node_init(&graph, &config, nullptr, &m_stage.base);
    m_created = result == MA_SUCCESS;
    return result;
}

ma_result Spatializer::connect(ma_node* bus, const math::Vec3& direction)
{
    setDirection(direction);
    m_stage.now = earGains(direction);
    return ma_node_attach_output_bus(&m_stage.base, 0, bus, 0);
}

void Spatializer::disconnect()
{
    ma_node_detach_output_bus(&m_stage.base, 0);
}

void Spatializer::setDirection(const math::Vec3& direction)
{
    const EarGains gains = earGains(direction);
    m_stage.left.store(gains.left, std::memory_order_relaxed);
    m_stage.right.store(gains.right, std::memory_order_relaxed);
}

void Spatializer::process(ma_node* node, const float** input, ma_uint32* inputFrames, float** output,
                          ma_uint32* outputFrames)
{
    auto& stage = *static_cast<Stage*>(node);
    const u32 count = std::min(*inputFrames, *outputFrames);
    const EarGains from = stage.now;
    const EarGains to{stage.left.load(std::memory_order_relaxed),
                      stage.right.load(std::memory_order_relaxed)};
    const f32 step = 1.0f / static_cast<f32>(std::max(count, 1u));
    for (u32 i = 0; i < count; ++i)
    {
        // A sound with one channel comes with the same samples in both.
        const f32 sample = 0.5f * (input[0][2 * i] + input[0][2 * i + 1]);
        const f32 way = static_cast<f32>(i + 1) * step;
        output[0][2 * i] = sample * (from.left + (to.left - from.left) * way);
        output[0][2 * i + 1] = sample * (from.right + (to.right - from.right) * way);
    }
    stage.now = to;
    *inputFrames = count;
    *outputFrames = count;
}

} // namespace kay::audio
