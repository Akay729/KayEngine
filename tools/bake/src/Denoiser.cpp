// SPDX-License-Identifier: MIT
#include "kay/bake/Denoiser.h"

#include <utility>
#include <vector>

#include <OpenImageDenoise/oidn.h>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::bake
{

namespace
{

using math::Vec3;

static_assert(sizeof(Vec3) == 3 * sizeof(f32), "the images are given as they are");

// The average light of each chart.
class ChartLight
{
public:
    explicit ChartLight(const LightmapImage& image) : m_charts(findCharts(image))
    {
        std::vector<f64> sums(m_charts.count, 0.0);
        std::vector<u32> counts(m_charts.count, 0);
        for (usize i = 0; i < image.states.size(); ++i)
        {
            if (image.states[i] == TexelState::Lit)
            {
                const u32 chart = m_charts.texels[i];
                sums[chart] += f64{luminance(image.light[i])};
                ++counts[chart];
            }
        }
        m_averages.reserve(m_charts.count);
        for (u32 chart = 0; chart < m_charts.count; ++chart)
        {
            m_averages.push_back(counts[chart] > 0 ? static_cast<f32>(sums[chart] / counts[chart]) : 0.0f);
        }
    }

    // Of the chart of a texel that is not Free.
    [[nodiscard]] f32 averageAt(usize texel) const { return m_averages[m_charts.texels[texel]]; }

private:
    LightmapCharts m_charts;
    std::vector<f32> m_averages;
};

} // namespace

struct Denoiser::Impl
{
    OIDNDevice device = nullptr;

    Impl() = default;
    ~Impl() { oidnReleaseDevice(device); } // nothing with nullptr
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    // False, after logging it, when something went wrong since the last time.
    [[nodiscard]] bool check(const char* what) const
    {
        const char* message = nullptr;
        if (oidnGetDeviceError(device, &message) == OIDN_ERROR_NONE)
        {
            return true;
        }
        logError("Open Image Denoise cannot {}: {}", what, message != nullptr ? message : "unknown error");
        return false;
    }

    // `directional`: numbers from -1 to 1 instead of a light.
    [[nodiscard]] bool run(std::vector<Vec3>& texels, u32 width, u32 height, bool directional) const
    {
        OIDNFilter filter = oidnNewFilter(device, "RTLightmap");
        for (const char* image : {"color", "output"})
        {
            oidnSetSharedFilterImage(filter, image, texels.data(), OIDN_FORMAT_FLOAT3, width, height, 0, 0,
                                     0);
        }
        oidnSetFilterBool(filter, "directional", directional);
        oidnCommitFilter(filter);
        oidnExecuteFilter(filter);
        oidnReleaseFilter(filter);
        return check("denoise a lightmap");
    }
};

Denoiser::Denoiser(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
Denoiser::~Denoiser() = default;
Denoiser::Denoiser(Denoiser&& other) noexcept = default;
Denoiser& Denoiser::operator=(Denoiser&& other) noexcept = default;

std::optional<Denoiser> Denoiser::create(u32 threads)
{
    auto impl = std::make_unique<Impl>();
    impl->device = oidnNewDevice(OIDN_DEVICE_TYPE_CPU);
    if (impl->device != nullptr)
    {
        oidnSetDeviceInt(impl->device, "numThreads", static_cast<int>(threads));
        // Its threads are not the only ones at work.
        oidnSetDeviceBool(impl->device, "setAffinity", false);
        oidnCommitDevice(impl->device);
    }
    if (!impl->check("start"))
    {
        return std::nullopt;
    }
    return Denoiser(std::move(impl));
}

bool Denoiser::denoise(LightmapImage& image)
{
    KAY_PROFILE_ZONE("Denoise lightmap");
    const usize count = usize{image.width} * image.height;
    KAY_ASSERT(image.light.size() == count && image.direction.size() == count &&
               image.states.size() == count);
    if (count == 0)
    {
        return true;
    }
    // The charts are two or three texels apart, and the network would bring the light of a bright one into
    // the dark one beside it. Divided by their averages they are all as bright: only what changes inside a
    // chart is left, which is what it has to look at.
    const ChartLight charts(image);
    const auto scale = [&](auto&& factor)
    {
        for (usize i = 0; i < count; ++i)
        {
            if (image.states[i] == TexelState::Lit)
            {
                image.light[i] *= factor(charts.averageAt(i));
            }
        }
    };
    scale([](f32 average) { return average > 0.0f ? 1.0f / average : 0.0f; });
    fillLightmap(image);
    if (!m_impl->run(image.light, image.width, image.height, false) ||
        !m_impl->run(image.direction, image.width, image.height, true))
    {
        return false;
    }
    scale([](f32 average) { return average; });
    fillLightmap(image);
    return true;
}

} // namespace kay::bake
