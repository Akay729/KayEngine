// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>

#include "Miniaudio.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::audio
{

// What the samples of a sound are multiplied by for each ear.
struct EarGains
{
    f32 left = 1.0f;
    f32 right = 1.0f;
};

// Those of a sound that comes from `direction` (PlayDesc::direction). Its power is the same from wherever it
// comes, and from ahead, from behind or from everywhere both are 1.
[[nodiscard]] EarGains earGains(const math::Vec3& direction);

// The stage between a voice that comes from somewhere and its bus: makes one channel of the sound, and gives
// each ear its part. It is the only place that knows how a direction is heard: something better, as the HRTF
// of Steam Audio, would take its place here, with the same blocks and the same direction.
//
// It does not move: miniaudio keeps its address.
class Spatializer
{
public:
    Spatializer() = default;
    ~Spatializer();
    Spatializer(const Spatializer&) = delete;
    Spatializer& operator=(const Spatializer&) = delete;

    [[nodiscard]] ma_result create(ma_node_graph& graph);

    // Main thread: from now on it gives to `bus` a sound that comes from `direction`. It must not be
    // connected.
    [[nodiscard]] ma_result connect(ma_node* bus, const math::Vec3& direction);
    // Waits, if it must, until the thread of the audio has finished with it.
    void disconnect();
    // It gets there in the next block, without a click.
    void setDirection(const math::Vec3& direction);
    // What a sound is attached to.
    [[nodiscard]] ma_node* node() { return &m_stage.base; }

private:
    // miniaudio wants the node first.
    struct Stage
    {
        ma_node_base base;
        // Where the gains go, from the main thread. One may arrive a block after the other: nobody hears it.
        std::atomic<f32> left = 1.0f;
        std::atomic<f32> right = 1.0f;
        EarGains now; // of the thread of the audio, while it is connected
    };
    static void process(ma_node* node, const float** input, ma_uint32* inputFrames, float** output,
                        ma_uint32* outputFrames);
    static const ma_node_vtable kTable;

    Stage m_stage;
    bool m_created = false;
};

} // namespace kay::audio
