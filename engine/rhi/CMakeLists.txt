# SPDX-License-Identifier: MIT
add_library(kay-rhi STATIC)
add_library(kay::rhi ALIAS kay-rhi)

target_sources(kay-rhi
    PRIVATE
        src/CommandList.cpp
        src/Device.cpp
        src/DeviceImpl.h
        src/DeviceMarkers.cpp
        src/DeviceMemory.cpp
        src/DevicePresent.cpp
        src/DevicePipeline.cpp
        src/DeviceRayTracing.cpp
        src/DeviceTexture.cpp
        src/DeviceUpload.cpp
        src/GpuProfiler.h
        src/Vma.h
        src/VmaUsage.cpp
        src/VulkanCommon.cpp
        src/VulkanCommon.h
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/rhi/AccelerationStructure.h
            include/kay/rhi/Bindless.h
            include/kay/rhi/Buffer.h
            include/kay/rhi/CommandList.h
            include/kay/rhi/Device.h
            include/kay/rhi/Pipeline.h
            include/kay/rhi/Texture.h)

# The GPU zones of the profiler: without KAY_TRACY the header alone is enough, and it is empty.
if(KAY_TRACY)
    target_sources(kay-rhi PRIVATE src/GpuProfiler.cpp)
    # A false alarm inside Tracy: VkCtx uses `tgpu` only after a calibration that has set it. Tracy's folder is a
    # system one, but GCC gives this warning after inlining, when that no longer counts. This file holds nothing
    # but the bridge to Tracy: no other file gets the option.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set_source_files_properties(src/GpuProfiler.cpp PROPERTIES COMPILE_OPTIONS "-Wno-maybe-uninitialized")
    endif()
endif()

# Vulkan is PRIVATE: rhi is the only module that uses Vulkan, and its public headers do not include it.
# platform is PUBLIC because Device.h takes a platform::Window.
target_link_libraries(kay-rhi
    PUBLIC kay::core kay::platform
    PRIVATE volk::volk vk-bootstrap::vk-bootstrap GPUOpen::VulkanMemoryAllocator kay-engine-options)
# volk declares every Vulkan function as a pointer variable, so the prototypes in the Khronos headers must stay
# hidden whatever the include order.
target_compile_definitions(kay-rhi PRIVATE VK_NO_PROTOTYPES)
