// SPDX-License-Identifier: MIT
// These tests need a Vulkan 1.3 driver. A software one (Mesa's llvmpipe) is enough.
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/core/Log.h"
#include "kay/rhi/Device.h"

#include "ScopedLogLevel.h"

namespace
{

using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::rhi::GpuInfo;
using kay::rhi::GpuType;

[[nodiscard]] DeviceDesc testDeviceDesc()
{
    DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return desc;
}

} // namespace

TEST_CASE("rhi::Device: headless creation selects a GPU with Vulkan 1.3")
{
    std::optional<Device> device = Device::create(testDeviceDesc());
    REQUIRE(device.has_value());

    const GpuInfo& gpu = device->gpuInfo();
    CHECK_FALSE(gpu.name.empty());
    CHECK_FALSE(gpu.driver.empty());
    const bool atLeast13 = gpu.apiVersionMajor > 1 || (gpu.apiVersionMajor == 1 && gpu.apiVersionMinor >= 3);
    CHECK(atLeast13);
    CHECK(gpu.deviceLocalMemory > 0u);

    device->waitIdle();
    CHECK(device->validationMessageCount() == 0u);
    CHECK(device->loaderMessageCount() == 0u);
}

TEST_CASE("rhi::Device: validation follows the build type")
{
    std::optional<Device> device = Device::create(testDeviceDesc());
    REQUIRE(device.has_value());
#if defined(NDEBUG)
    CHECK_FALSE(device->isValidationEnabled());
#else
    // Debug builds ask for validation; it stays off only when the layer is not installed.
    MESSAGE("validation enabled: " << device->isValidationEnabled());
#endif
}

TEST_CASE("rhi::Device: a new device can be created after the previous one is destroyed")
{
    // vk-bootstrap caches the Vulkan entry points of the first instance for the whole process: this checks
    // that a second instance still works, and that its messenger reports nothing.
    for (int round = 0; round < 2; ++round)
    {
        CAPTURE(round);
        std::optional<Device> device = Device::create(testDeviceDesc());
        REQUIRE(device.has_value());
        device->waitIdle();
        CHECK(device->validationMessageCount() == 0u);
        CHECK(device->loaderMessageCount() == 0u);
    }
}

TEST_CASE("rhi::Device: a moved device keeps working")
{
    std::optional<Device> created = Device::create(testDeviceDesc());
    REQUIRE(created.has_value());
    const std::string name = created->gpuInfo().name;

    Device moved = std::move(*created);
    created.reset(); // destroys the moved-from shell, which must not release anything
    CHECK(moved.gpuInfo().name == name);
    moved.waitIdle();
    CHECK(moved.validationMessageCount() == 0u);
    CHECK(moved.loaderMessageCount() == 0u);
}

// The next three cases change the machine through environment variables, so a normal run skips them.
// tests/CMakeLists.txt runs each one in its own ctest entry, with the environment it needs. Their names have no
// commas: doctest's --test-case filter would split the name there and match nothing.

// Run with VK_LAYER_PATH set to an empty directory, which hides the validation layer from the loader.
TEST_CASE("rhi::Device: asking for validation without the layer fails" * doctest::skip())
{
    DeviceDesc desc = testDeviceDesc();
    desc.enableValidation = true;
    CHECK_FALSE(Device::create(desc).has_value());
}

// Run with VK_LAYER_PATH set to an empty directory and KAY_ALLOW_NO_VALIDATION=1.
TEST_CASE("rhi::Device: KAY_ALLOW_NO_VALIDATION=1 starts without the validation layer" * doctest::skip())
{
    DeviceDesc desc = testDeviceDesc();
    desc.enableValidation = true;
    std::optional<Device> device = Device::create(desc);
    REQUIRE(device.has_value());
    CHECK_FALSE(device->isValidationEnabled());
}

// Run with VK_ADD_IMPLICIT_LAYER_PATH listing two directories that hold the same layer manifest
// (tests/rhi/data/duplicate_layer.json): the loader drops one copy with a warning, as it did with the
// manifests an old NVIDIA installer had left in /etc/vulkan (ARCHITECTURE.md §9).
TEST_CASE("rhi::Device: loader warnings are counted apart from validation messages" * doctest::skip())
{
    DeviceDesc desc = testDeviceDesc();
    desc.enableValidation = true;
    std::optional<Device> device = Device::create(desc);
    REQUIRE(device.has_value());
    REQUIRE(device->isValidationEnabled());
    device->waitIdle();
    CHECK(device->loaderMessageCount() > 0u);
    CHECK(device->validationMessageCount() == 0u);
}

TEST_CASE("rhi::Device: a driver that does not run on this machine is skipped without counting a message" *
          doctest::skip())
{
    // kay-tests-incompatible-driver adds a driver whose vkCreateInstance fails with
    // VK_ERROR_INCOMPATIBLE_DRIVER: the loader skips it with a warning, which is logged as information.
    const kay::tests::ScopedLogLevel level{kay::LogLevel::Info};
    std::vector<std::string> messages;
    const kay::LogSinkId sink = kay::addLogSink(
        [](const kay::LogRecord& entry, void* userData)
        { static_cast<std::vector<std::string>*>(userData)->emplace_back(entry.message); },
        &messages);
    {
        DeviceDesc desc = testDeviceDesc();
        desc.enableValidation = true;
        std::optional<Device> device = Device::create(desc);
        REQUIRE(device.has_value());
        device->waitIdle();
        CHECK(device->loaderMessageCount() == 0u);
        CHECK(device->validationMessageCount() == 0u);
    }
    kay::removeLogSink(sink);
    bool skipped = false;
    for (const std::string& message : messages)
    {
        skipped = skipped || (message.find("Received return code -9") != std::string::npos &&
                              message.find("a driver for other hardware") != std::string::npos);
    }
    CHECK(skipped);
}

TEST_CASE("rhi::toString(GpuType) names every type")
{
    // Compared by name, never as an enum inside CHECK: see the note at the top of tests/core/LogTests.cpp.
    CHECK(kay::rhi::toString(GpuType::Discrete) == "discrete");
    CHECK(kay::rhi::toString(GpuType::Integrated) == "integrated");
    CHECK(kay::rhi::toString(GpuType::Virtual) == "virtual");
    CHECK(kay::rhi::toString(GpuType::Cpu) == "cpu");
    CHECK(kay::rhi::toString(GpuType::Other) == "other");
}
