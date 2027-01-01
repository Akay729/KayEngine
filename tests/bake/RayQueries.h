// SPDX-License-Identifier: MIT
#pragma once

#include <optional>

#include <doctest/doctest.h>

#include "kay/rhi/Device.h"

namespace kay::tests
{

// Whether kay-bake can work on this GPU; otherwise the test says so, and checks nothing. No other device may
// be there.
[[nodiscard]] inline bool hasRayQueries()
{
    rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    desc.rayQueries = true;
    const std::optional<rhi::Device> device = rhi::Device::create(desc);
    REQUIRE(device.has_value());
    if (!device->rayQueriesSupported())
    {
        MESSAGE("no ray queries on " << device->gpuInfo().name << ": nothing is checked");
        return false;
    }
    return true;
}

} // namespace kay::tests
