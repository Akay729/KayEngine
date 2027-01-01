// SPDX-License-Identifier: MIT
// The acceleration structures of Device: built on the GPU, with the immediate commands.
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "DeviceImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::rhi
{
namespace
{

// A buffer that lives only while a structure is built.
struct BuildBuffer
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceAddress address = 0;
};

[[nodiscard]] VkDeviceAddress addressOf(VkDevice device, VkBuffer buffer)
{
    VkBufferDeviceAddressInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    info.buffer = buffer;
    return vkGetBufferDeviceAddress(device, &info);
}

// `alignment` of the address. A null buffer (logged) when there is no memory.
[[nodiscard]] BuildBuffer createBuildBuffer(VmaAllocator allocator, VkDevice device, u64 size, u64 alignment,
                                            VkBufferUsageFlags usage, bool isMapped)
{
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = isMapped ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (isMapped)
    {
        allocation.flags =
            VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        allocation.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    }
    BuildBuffer result;
    VmaAllocationInfo allocated{};
    const VkResult created = vmaCreateBufferWithAlignment(allocator, &bufferInfo, &allocation, alignment,
                                                          &result.buffer, &result.allocation, &allocated);
    if (created != VK_SUCCESS)
    {
        logError("Cannot create a buffer of {} bytes to build an acceleration "
                 "structure: {}",
                 size, toString(created));
        return {};
    }
    result.mapped = allocated.pMappedData;
    result.address = addressOf(device, result.buffer);
    return result;
}

} // namespace

AccelerationStructureHandle Device::Impl::buildAccelerationStructure(
    VkAccelerationStructureTypeKHR type, std::span<const VkAccelerationStructureGeometryKHR> geometries,
    std::span<const VkAccelerationStructureBuildRangeInfoKHR> ranges, std::string_view debugName)
{
    KAY_ASSERT(geometries.size() == ranges.size());
    std::vector<u32> counts;
    counts.reserve(ranges.size());
    for (const VkAccelerationStructureBuildRangeInfoKHR& range : ranges)
    {
        counts.push_back(range.primitiveCount);
    }
    VkAccelerationStructureBuildGeometryInfoKHR build{};
    build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    build.type = type;
    // Built once, and then asked by billions of rays.
    build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    build.geometryCount = static_cast<u32>(geometries.size());
    build.pGeometries = geometries.data();
    VkAccelerationStructureBuildSizesInfoKHR sizes{};
    sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    vkGetAccelerationStructureBuildSizesKHR(device.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                            &build, counts.data(), &sizes);

    AccelerationStructureRecord record;
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = sizes.accelerationStructureSize;
    bufferInfo.usage =
        VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VkResult result =
        vmaCreateBuffer(allocator, &bufferInfo, &allocation, &record.buffer, &record.allocation, nullptr);
    if (result != VK_SUCCESS)
    {
        logError("Cannot create the acceleration structure '{}' ({} bytes): {}", debugName,
                 sizes.accelerationStructureSize, toString(result));
        return {};
    }
    countAllocation(record.allocation, MemoryCategory::Buffers);
    setDebugName(VK_OBJECT_TYPE_BUFFER, std::bit_cast<u64>(record.buffer), debugName);

    VkAccelerationStructureCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
    info.buffer = record.buffer;
    info.size = sizes.accelerationStructureSize;
    info.type = type;
    result = vkCreateAccelerationStructureKHR(device.device, &info, nullptr, &record.structure);
    const BuildBuffer scratch =
        result == VK_SUCCESS
            ? createBuildBuffer(allocator, device.device, std::max<u64>(sizes.buildScratchSize, 1),
                                scratchAlignment, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false)
            : BuildBuffer{};
    if (result != VK_SUCCESS)
    {
        logError("Cannot create the acceleration structure '{}': {}", debugName, toString(result));
    }
    // The uploads of the vertices, recorded and not yet sent, go first and on their own: in the same commands
    // nothing would make the build wait for them.
    if (immediateRecording)
    {
        submitImmediateCommandsAndWait();
    }
    // The commands begin and end with barriers for everything: the rays of later commands see the structure.
    if (scratch.buffer == VK_NULL_HANDLE || !beginImmediateCommands())
    {
        if (scratch.buffer != VK_NULL_HANDLE)
        {
            vmaDestroyBuffer(allocator, scratch.buffer, scratch.allocation);
        }
        vkDestroyAccelerationStructureKHR(device.device, record.structure, nullptr);
        freeBuffer(record.buffer, record.allocation);
        return {};
    }
    setDebugName(VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, std::bit_cast<u64>(record.structure), debugName);
    build.dstAccelerationStructure = record.structure;
    build.scratchData.deviceAddress = scratch.address;
    const VkAccelerationStructureBuildRangeInfoKHR* const rangeData = ranges.data();
    vkCmdBuildAccelerationStructuresKHR(immediateCommands, 1, &build, &rangeData);
    submitImmediateCommandsAndWait();
    vmaDestroyBuffer(allocator, scratch.buffer, scratch.allocation);

    VkAccelerationStructureDeviceAddressInfoKHR addressInfo{};
    addressInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
    addressInfo.accelerationStructure = record.structure;
    record.address = vkGetAccelerationStructureDeviceAddressKHR(device.device, &addressInfo);
    record.isScene = type == VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    const AccelerationStructureHandle handle = accelerationStructures.emplace(record);
    checkMemoryBudget();
    return handle;
}

void Device::Impl::destroyAccelerationStructures()
{
    accelerationStructures.forEach(
        [this](AccelerationStructureHandle, AccelerationStructureRecord& record)
        {
            vkDestroyAccelerationStructureKHR(device.device, record.structure, nullptr);
            freeBuffer(record.buffer, record.allocation);
        });
    accelerationStructures.clear();
}

bool Device::rayQueriesSupported() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->rayQueries;
}

AccelerationStructureHandle Device::createRayMesh(std::span<const RayGeometry> geometries,
                                                  std::string_view debugName)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.rayQueries, "createRayMesh: this device has no ray queries");
    KAY_ASSERT_MSG(!impl.frameInProgress && !impl.insideSubmitImmediate,
                   "createRayMesh cannot run while commands are recorded");
    std::vector<VkAccelerationStructureGeometryKHR> triangles;
    std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges;
    for (const RayGeometry& source : geometries)
    {
        const BufferRecord* const vertices = impl.buffers.get(source.vertices);
        const BufferRecord* const indices = impl.buffers.get(source.indices);
        KAY_ASSERT_MSG(vertices != nullptr && indices != nullptr,
                       "createRayMesh: invalid or stale buffer handle");
        KAY_ASSERT_MSG(vertices->rayGeometry && indices->rayGeometry,
                       "createRayMesh: the buffers must be created with "
                       "BufferDesc::rayGeometry");
        KAY_ASSERT_MSG(source.vertexCount > 0 && source.vertexStride >= sizeof(f32) * 3 &&
                           source.vertexStride % sizeof(f32) == 0 &&
                           u64{source.vertexStride} * source.vertexCount <= vertices->size,
                       "createRayMesh: the vertices are not in their buffer");
        KAY_ASSERT_MSG(source.indexCount % 3 == 0 &&
                           (u64{source.firstIndex} + source.indexCount) * sizeof(u32) <= indices->size,
                       "createRayMesh: the indices are not in their buffer");
        VkAccelerationStructureGeometryKHR& geometry = triangles.emplace_back();
        geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        if (source.opaque)
        {
            geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        }
        VkAccelerationStructureGeometryTrianglesDataKHR& data = geometry.geometry.triangles;
        data.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        data.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        data.vertexData.deviceAddress = vertices->address;
        data.vertexStride = source.vertexStride;
        data.maxVertex = source.vertexCount - 1;
        data.indexType = VK_INDEX_TYPE_UINT32;
        data.indexData.deviceAddress = indices->address;
        VkAccelerationStructureBuildRangeInfoKHR& range = ranges.emplace_back();
        range.primitiveCount = source.indexCount / 3;
        range.primitiveOffset = source.firstIndex * static_cast<u32>(sizeof(u32));
    }
    return impl.buildAccelerationStructure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, triangles, ranges,
                                           debugName);
}

AccelerationStructureHandle Device::createRayScene(std::span<const RayInstance> instances,
                                                   std::string_view debugName)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    KAY_ASSERT_MSG(impl.rayQueries, "createRayScene: this device has no ray queries");
    KAY_ASSERT_MSG(!impl.frameInProgress && !impl.insideSubmitImmediate,
                   "createRayScene cannot run while commands are recorded");
    KAY_ASSERT_MSG(instances.size() <= std::numeric_limits<u32>::max(), "createRayScene: too many instances");
    std::vector<VkAccelerationStructureInstanceKHR> records;
    records.reserve(instances.size());
    for (const RayInstance& source : instances)
    {
        const AccelerationStructureRecord* const mesh = impl.accelerationStructures.get(source.mesh);
        KAY_ASSERT_MSG(mesh != nullptr && !mesh->isScene, "createRayScene: an instance needs a ray mesh");
        KAY_ASSERT_MSG(source.number < (1u << 24), "createRayScene: the number of an instance has 24 bits");
        VkAccelerationStructureInstanceKHR& record = records.emplace_back();
        static_assert(sizeof(record.transform.matrix) == sizeof(source.worldFromObject));
        std::memcpy(record.transform.matrix, source.worldFromObject.data(), sizeof(record.transform.matrix));
        record.instanceCustomIndex = source.number & 0xffffffu;
        record.mask = 0xff;
        // No flag for the winding: without one the front of a triangle is the side from which its vertices go
        // counter-clockwise in a right-handed space such as ours (Vulkan says clockwise, because it takes the
        // coordinates as left-handed). It is decided in the space of the mesh, so a transform that mirrors
        // the mesh does not turn it over.
        record.accelerationStructureReference = mesh->address;
    }
    // Each instance must be at a multiple of 16.
    const u64 bytes = std::max<usize>(records.size(), 1) * sizeof(VkAccelerationStructureInstanceKHR);
    const BuildBuffer buffer =
        createBuildBuffer(impl.allocator, impl.device.device, bytes, 16,
                          VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true);
    if (buffer.buffer == VK_NULL_HANDLE)
    {
        return {};
    }
    if (!records.empty())
    {
        std::memcpy(buffer.mapped, records.data(), records.size() * sizeof(records[0]));
    }
    VkAccelerationStructureGeometryKHR geometry{};
    geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    geometry.geometry.instances.data.deviceAddress = buffer.address;
    VkAccelerationStructureBuildRangeInfoKHR range{};
    range.primitiveCount = static_cast<u32>(records.size());
    const AccelerationStructureHandle handle = impl.buildAccelerationStructure(
        VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, {&geometry, 1}, {&range, 1}, debugName);
    vmaDestroyBuffer(impl.allocator, buffer.buffer, buffer.allocation);
    return handle;
}

void Device::destroyAccelerationStructure(AccelerationStructureHandle structure)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const AccelerationStructureRecord* const record = impl.accelerationStructures.get(structure);
    if (record == nullptr)
    {
        return;
    }
    PendingDestruction objects;
    objects.accelerationStructure = record->structure;
    objects.buffer = record->buffer;
    objects.allocation = record->allocation;
    impl.accelerationStructures.remove(structure);
    impl.releaseLater(objects);
}

bool Device::isAlive(AccelerationStructureHandle structure) const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->accelerationStructures.contains(structure);
}

u64 Device::accelerationStructureAddress(AccelerationStructureHandle structure) const
{
    KAY_ASSERT(m_impl != nullptr);
    const AccelerationStructureRecord* const record = m_impl->accelerationStructures.get(structure);
    KAY_ASSERT_MSG(record != nullptr, "accelerationStructureAddress: invalid or stale handle");
    return record->address;
}

} // namespace kay::rhi
