# SPDX-License-Identifier: MIT
# Third-party dependencies, pinned by URL and SHA256 (no package manager):
#   SDL3            the installed package when it is compatible, otherwise built from the pinned source archive
#   Vulkan-Headers  always fetched: the build never depends on the system's Vulkan headers or SDK
#   volk            loads the Vulkan loader at run time, so nothing links libvulkan
#   vk-bootstrap    instance, device and swapchain creation
#   VMA             GPU memory allocation (header only)
#   stb_image       PNG and JPEG decoding (header only); from the same archive, stb_vorbis for miniaudio
#   stb_image_resize2  the mipmaps of the cooked textures (header only)
#   bc7enc_rdo      the BC7, BC5 and BC4 encoders of the cooked textures (engine/import)
#   zstd            lossless compression, behind kay/io/Compression.h (engine/io)
#   cgltf           glTF 2.0 parsing (header only)
#   GLM             math (header only)
#   Dear ImGui      the debug interface, built into kay-imgui
#   ImGuizmo        the handles that move things in kay-editor (tools/editor); with the editor or the tests only
#   enkiTS          the task scheduler behind kay::JobSystem (engine/core)
#   xxHash          the hashes of kay/core/Hash.h (engine/core)
#   yyjson          JSON reading and writing, behind kay::io::Json (engine/io)
#   meshoptimizer   the order of vertices and indices, the levels of detail and the compression of the cooked
#                   meshes (engine/import), which engine/assets decodes
#   xatlas          the layout of the meshes on the lightmaps (engine/import)
#   Open Image Denoise  takes the noise away from the lightmaps, in the tools alone (tools/bake): the official binary
#                   package, the only dependency that is not built from its sources
#   Jolt Physics    collision detection and rigid bodies, behind kay/physics/PhysicsWorld.h (engine/physics)
#   miniaudio       the output of the sound, its mixer and, with stb_vorbis, the reader of WAV and Ogg Vorbis, behind
#                   kay/audio (engine/audio)
#   GameNetworkingSockets  the connections between the players, behind kay/net (engine/net), with protobuf, which it
#                   needs, and the OpenSSL of the system
#   Tracy           the profiler's client, only with KAY_TRACY (the profile preset)
#   doctest         always fetched, and only when KAY_BUILD_TESTS is ON
#   NVIDIA FLIP     compares the images of the tests with the saved ones (header only), with the tests only
# Consumers link SDL3::SDL3, Vulkan::Headers, volk::volk, vk-bootstrap::vk-bootstrap, kay-stb, kay-cgltf,
# kay-glm, kay-imgui and doctest::doctest; enkiTS, kay-xxhash and Tracy::TracyClient are linked only by
# kay-core, yyjson and kay-zstd only by kay-io, meshoptimizer only by kay-assets and kay-import, kay-stb-resize and
# kay-bc7enc only by kay-import (and the tests, for the decoders), kay-xatlas only by kay-import, kay-oidn only by kay-bake-library, Jolt only by kay-physics, kay-miniaudio only by
# kay-audio, kay-gns only by kay-net, kay-imguizmo only by kay-editor (and the tests). Each library built into the programs copies its license
# texts into bin/licenses/ (cmake/KayLicenses.cmake): keep NAME, VERSION and FILES in step with the archive.
include_guard(GLOBAL)
include(FetchContent)
include(KayLicenses)

# Optimizes a third-party library in the Debug builds too. For the ones that work on whole files, where a build
# without optimizations takes ten times as long, and that nobody steps through with a debugger.
function(kay_optimize_in_debug target)
    if(NOT MSVC)
        target_compile_options(${target} PRIVATE $<$<CONFIG:Debug>:-O2>)
    endif()
endfunction()

# SDL build options. They matter only when SDL3 is built from source; normal variables override SDL's
# option()s.
set(SDL_SHARED ON)
set(SDL_STATIC OFF)
set(SDL_TEST_LIBRARY OFF)
set(SDL_EXAMPLES OFF)

FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz
    URL_HASH SHA256=f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f
    SYSTEM
    EXCLUDE_FROM_ALL
    # Must stay last: everything after FIND_PACKAGE_ARGS is passed to find_package().
    FIND_PACKAGE_ARGS 3.4 CONFIG)
FetchContent_MakeAvailable(SDL3)

# FetchContent_MakeAvailable is a macro, so SDL3_FOUND from its find_package() call is visible here.
if(SDL3_FOUND)
    set(KAY_SDL3_SOURCE "system")
else()
    set(KAY_SDL3_SOURCE "fetched")
    # The library built here goes into bin/ with the programs, and its license with it.
    kay_add_license(NAME SDL3 VERSION 3.4.20 TERMS "zlib" SOURCE_DIR "${sdl3_SOURCE_DIR}" FILES LICENSE.txt)
endif()

# Vulkan. The three archives come from the same SDK release (1.4.363), so headers, volk's function list and
# vk-bootstrap's feature structures always agree.
set(VULKAN_HEADERS_ENABLE_TESTS OFF)
set(VULKAN_HEADERS_ENABLE_INSTALL OFF)
# The C++ module of Vulkan-Hpp is not used, and the engine turns C++ module scanning off.
set(VULKAN_HEADERS_ENABLE_MODULE OFF)
FetchContent_Declare(VulkanHeaders
    URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.363.tar.gz
    URL_HASH SHA256=cbaf687d3c59b9666fe080e7f8396b6b4f4d344a768ee6b337c59852f4526b68
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(VulkanHeaders)
kay_add_license(NAME Vulkan-Headers VERSION 1.4.363 TERMS "Apache-2.0 OR MIT"
    SOURCE_DIR "${vulkanheaders_SOURCE_DIR}" FILES LICENSE.md LICENSES/Apache-2.0.txt LICENSES/MIT.txt)

# volk would look for Vulkan headers on its own (FindVulkan, $VULKAN_SDK) and could pick a different version:
# it gets the pinned headers through Vulkan::Headers instead.
set(VOLK_PULL_IN_VULKAN OFF)
set(VOLK_INSTALL OFF)
FetchContent_Declare(volk
    URL https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
    URL_HASH SHA256=1547d8d74395d4048fb3f4a6313da56db626e89b55db238d0d7e8944c8a645f3
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(volk)
kay_add_license(NAME volk VERSION 1.4.363.0 TERMS "MIT" SOURCE_DIR "${volk_SOURCE_DIR}" FILES LICENSE.md)
target_link_libraries(volk PUBLIC Vulkan::Headers)

# vk-bootstrap finds the Vulkan::Headers target declared above.
set(VK_BOOTSTRAP_TEST OFF)
set(VK_BOOTSTRAP_INSTALL OFF)
FetchContent_Declare(vkbootstrap
    URL https://github.com/charles-lunarg/vk-bootstrap/archive/refs/tags/v1.4.363.tar.gz
    URL_HASH SHA256=11927b43a5c5d64646982b273d6436d2243acaa2da8834f7ba382060431155fe
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(vkbootstrap)
kay_add_license(NAME vk-bootstrap VERSION 1.4.363 TERMS "MIT"
    SOURCE_DIR "${vkbootstrap_SOURCE_DIR}" FILES LICENSE.txt)

# Vulkan Memory Allocator, header only: its implementation is compiled once, in engine/rhi/src/VmaUsage.cpp.
# It gets the Vulkan headers and the function pointers from volk (vmaImportVulkanFunctionsFromVolk).
set(VMA_ENABLE_INSTALL OFF)
FetchContent_Declare(VulkanMemoryAllocator
    URL https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v3.5.0.tar.gz
    URL_HASH SHA256=c5f3db848fca9cb9726b41f256cc3007773321fa92a86d1e0902e66474e8a9e3
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(VulkanMemoryAllocator)
kay_add_license(NAME VulkanMemoryAllocator VERSION 3.5.0 TERMS "MIT"
    SOURCE_DIR "${vulkanmemoryallocator_SOURCE_DIR}" FILES LICENSE.txt)

# stb_image, header only and without a CMake project: kay-stb only adds its directory as a system include, so
# its warnings do not reach the build. The implementation is compiled once, in engine/import/src/StbImage.cpp.
FetchContent_Declare(stb
    URL https://github.com/nothings/stb/archive/6b5799bae8a1fe3792691ef4b72ae26434c3e799.tar.gz
    URL_HASH SHA256=87e9ecd2d2e0cb8fa35bf5a93ea6ca3999595ea4f0a4738ed1aac0a34cbd4da9
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(stb)
kay_add_license(NAME stb VERSION "commit 6b5799b" TERMS "MIT OR Unlicense (public domain)"
    SOURCE_DIR "${stb_SOURCE_DIR}" FILES LICENSE)
add_library(kay-stb INTERFACE)
target_include_directories(kay-stb SYSTEM INTERFACE "${stb_SOURCE_DIR}")

# stb_image_resize2, from the same author: it left the stb repository for one of its own. The implementation is
# compiled once, in engine/import/src/StbImageResize.cpp.
FetchContent_Declare(stbresize
    URL https://github.com/nothings/stb_image_resize/archive/7ac3d1fd2d38e4b5969b3c1a472c8e6eb0dfea2b.tar.gz
    URL_HASH SHA256=8b8faf7f69ce680f6b1d01e6bc480d1051b5f3fb4a2a6ce324e98686052de50f
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(stbresize)
kay_add_license(NAME stb_image_resize2 VERSION "2.52 (commit 7ac3d1f)" TERMS "MIT OR Unlicense (public domain)"
    SOURCE_DIR "${stbresize_SOURCE_DIR}" FILES LICENSE)
add_library(kay-stb-resize INTERFACE)
target_include_directories(kay-stb-resize SYSTEM INTERFACE "${stbresize_SOURCE_DIR}")

# SMAA: the reference of its authors, whose shader shaders/smaa.slang includes as it is, and its two tables, which
# engine/render/src/SmaaPass.cpp compiles in. The repository has only files to include and a demo for Windows.
FetchContent_Declare(smaa
    URL https://github.com/iryoku/smaa/archive/71c806a838bdd7d517df19192a20f0c61b3ca29d.tar.gz
    URL_HASH SHA256=046a435f5713f8bfe8148fe6305c2abf1409fc2122bee6070061c675e1e55f57
    SOURCE_SUBDIR kay-no-cmake-project
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(smaa)
kay_add_license(NAME smaa VERSION "commit 71c806a" TERMS "MIT" SOURCE_DIR "${smaa_SOURCE_DIR}" FILES LICENSE.txt)
add_library(kay-smaa INTERFACE)
target_include_directories(kay-smaa SYSTEM INTERFACE "${smaa_SOURCE_DIR}/Textures")

# FSR 3.1: AMD's shaders, in the repository (shaders/thirdparty/fsr3/README.md says why and from where).
kay_add_license(NAME FidelityFX-FSR3 VERSION "1.1.4 (commit c6efa6b)" TERMS "MIT"
    SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../shaders/thirdparty/fsr3" FILES LICENSE.txt)
# SGSR 2: shaders/sgsr2.slang is Qualcomm's, written again in Slang.
kay_add_license(NAME SGSR2 VERSION "commit d926f07" TERMS "BSD-3-Clause"
    SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../shaders/thirdparty/sgsr2" FILES LICENSE)

# bc7enc_rdo: the encoders of the BC formats, their decoders (for the tests, and for the reduction of the
# entropy, which looks at what it makes) and that reduction. Its CMake project builds a command-line program: it
# stays out of the build (SOURCE_SUBDIR, as for GLM), and with it the sources under other licenses (LodePNG,
# bc7e.ispc).
FetchContent_Declare(bc7enc
    URL https://github.com/richgel999/bc7enc_rdo/archive/b9438627eef73a1157e84201b6fa6eb2ffd6d9f0.tar.gz
    URL_HASH SHA256=bbb33d1dbb6178a3a2c044956c3cc0b8ea9fc2f2903824379dd86f87d53b64c6
    SOURCE_SUBDIR kay-no-cmake-project
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(bc7enc)
kay_add_license(NAME bc7enc_rdo VERSION "commit b943862" TERMS "MIT OR Unlicense (public domain)"
    SOURCE_DIR "${bc7enc_SOURCE_DIR}" FILES LICENSE)
add_library(kay-bc7enc STATIC
    "${bc7enc_SOURCE_DIR}/bc7decomp.cpp"
    "${bc7enc_SOURCE_DIR}/bc7enc.cpp"
    "${bc7enc_SOURCE_DIR}/ert.cpp"
    "${bc7enc_SOURCE_DIR}/rgbcx.cpp")
target_include_directories(kay-bc7enc SYSTEM PUBLIC "${bc7enc_SOURCE_DIR}")
if(NOT MSVC)
    # ert.h uses the integer types without including their header. Its authors build it without strict aliasing.
    target_compile_options(kay-bc7enc PUBLIC "SHELL:-include cstdint" PRIVATE -fno-strict-aliasing)
endif()
target_link_libraries(kay-bc7enc PRIVATE kay-sanitizers)
if(NOT MSVC)
    # Its hash of a block reads 16 bits at a time from any address, which x86-64 allows and UBSan reports. On the
    # source file, because the options of a file come after those of kay-sanitizers.
    set_source_files_properties("${bc7enc_SOURCE_DIR}/ert.cpp" PROPERTIES
        COMPILE_OPTIONS -fno-sanitize=alignment)
endif()
kay_optimize_in_debug(kay-bc7enc)

# cgltf, header only and without a CMake project: kay-cgltf only adds its directory as a system include, like
# kay-stb. The implementation is compiled once, in engine/import/src/Cgltf.cpp.
FetchContent_Declare(cgltf
    URL https://github.com/jkuhlmann/cgltf/archive/refs/tags/v1.15.tar.gz
    URL_HASH SHA256=84e352092e5cd6aab7f66de62ddb66beb5e6f18d412ca9d12950d7a55bfef25a
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(cgltf)
kay_add_license(NAME cgltf VERSION 1.15 TERMS "MIT" SOURCE_DIR "${cgltf_SOURCE_DIR}" FILES LICENSE)
add_library(kay-cgltf INTERFACE)
target_include_directories(kay-cgltf SYSTEM INTERFACE "${cgltf_SOURCE_DIR}")

# GLM, header only. Its own CMake project stays out of the build (SOURCE_SUBDIR names a folder without a
# CMakeLists.txt): kay-glm adds the headers as system includes and fixes GLM's configuration macros, so every
# file that sees GLM sees the same configuration. Engine code uses it through kay::math (engine/math).
FetchContent_Declare(glm
    URL https://github.com/g-truc/glm/archive/refs/tags/1.0.3.tar.gz
    URL_HASH SHA256=6775e47231a446fd086d660ecc18bcd076531cfedd912fbd66e576b118607001
    SOURCE_SUBDIR kay-no-cmake-project
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(glm)
kay_add_license(NAME GLM VERSION 1.0.3 TERMS "The Happy Bunny License OR MIT"
    SOURCE_DIR "${glm_SOURCE_DIR}" FILES copying.txt)
add_library(kay-glm INTERFACE)
target_include_directories(kay-glm SYSTEM INTERFACE "${glm_SOURCE_DIR}")
# Depth from 0 to 1, as in Vulkan; no implicit conversions between vector types (vec4 to vec3, double to
# float). The experimental extensions (GLM_ENABLE_EXPERIMENTAL, the gtx folder) stay off.
target_compile_definitions(kay-glm INTERFACE GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_EXPLICIT_CTOR)

# Dear ImGui, the debug interface: only the core files, built into kay-imgui. None of its official backends:
# render draws it through rhi with its own renderer, and the input comes from platform (ARCHITECTURE.md §8).
# The headers are system includes, and the configuration macros sit on the target, so every file that sees
# ImGui sees the same configuration: no obsolete functions, and ImGui never launches external programs (the
# default "open in shell" handler would start a browser from the links of the demo window). It is the tag of the
# same version with docking, which the windows of kay-editor need: who does not turn it on
# (ImGuiConfigFlags_DockingEnable) has the ImGui without it.
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1-docking.tar.gz
    URL_HASH SHA256=055a0b9023905e7ad9c0852706a7b19ca4cc8a34e56f4b25732edb9d8efda961
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(imgui)
kay_add_license(NAME imgui VERSION 1.93.1 TERMS "MIT" SOURCE_DIR "${imgui_SOURCE_DIR}" FILES LICENSE.txt
    NOTES
        "Dear ImGui embeds two fonts under the same MIT text (see imgui_draw.cpp):"
        "ProggyClean, Copyright (c) 2004, 2005 Tristan Grimmer,"
        "ProggyForever, Copyright (c) 2026 Disco Hello, Copyright (c) 2019,2023 Tristan Grimmer.")
add_library(kay-imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_demo.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp")
target_include_directories(kay-imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}")
target_compile_definitions(kay-imgui
    PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
# Built with the sanitizers too, when they are on, so they also check what the engine asks of ImGui.
target_link_libraries(kay-imgui PRIVATE kay-sanitizers)

# ImGuizmo, the handles that move, turn and scale a node in kay-editor: only tools/editor/src/Gizmo.cpp
# includes its header. Its CMake project stays out of the build (SOURCE_SUBDIR, as for GLM): the library is one
# file, and the other tools that come with it are left out.
if(KAY_BUILD_EDITOR OR KAY_BUILD_TESTS)
    FetchContent_Declare(imguizmo
        URL https://github.com/CedricGuillemet/ImGuizmo/archive/refs/tags/1.10.tar.gz
        URL_HASH SHA256=a467155ee60a262430478a06c6534ab56fe62b053b896308581f5aa7057f5094
        SOURCE_SUBDIR kay-no-cmake-project
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(imguizmo)
    kay_add_license(NAME ImGuizmo VERSION 1.10 TERMS "MIT" SOURCE_DIR "${imguizmo_SOURCE_DIR}" FILES LICENSE)
    add_library(kay-imguizmo STATIC "${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp")
    target_include_directories(kay-imguizmo SYSTEM PUBLIC "${imguizmo_SOURCE_DIR}/src")
    target_link_libraries(kay-imguizmo PUBLIC kay-imgui PRIVATE kay-sanitizers)
endif()

# enkiTS, the task scheduler behind kay::JobSystem (engine/core): only engine/core/src/JobSystem.cpp includes
# its header. Without the C interface and the examples; three task priorities, enkiTS's default.
set(ENKITS_BUILD_C_INTERFACE OFF)
set(ENKITS_BUILD_EXAMPLES OFF)
set(ENKITS_BUILD_SHARED OFF)
set(ENKITS_INSTALL OFF)
FetchContent_Declare(enkiTS
    URL https://github.com/dougbinks/enkiTS/archive/refs/tags/v1.12.tar.gz
    URL_HASH SHA256=8373b6199d56816bd3ba58432eae74e2ebd5afcfdffb723073cc34730b189fd5
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(enkiTS)
kay_add_license(NAME enkiTS VERSION 1.12 TERMS "zlib" SOURCE_DIR "${enkits_SOURCE_DIR}" FILES License.txt)
# Built with the sanitizers too: ThreadSanitizer must see the atomics of the scheduler, or it reports races that
# are not there.
target_link_libraries(enkiTS PRIVATE kay-sanitizers)

# xxHash, in C, behind kay/core/Hash.h: only engine/core/src/Hash.cpp includes its header. One source file; its own
# CMake project, in a folder apart, is not used.
FetchContent_Declare(xxhash
    URL https://github.com/Cyan4973/xxHash/archive/refs/tags/v0.8.4.tar.gz
    URL_HASH SHA256=5738270935e7c3d38a79b3adf7c9692566ce7895a25f67de43ad52ab504acd32
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(xxhash)
kay_add_license(NAME xxHash VERSION 0.8.4 TERMS "BSD-2-Clause" SOURCE_DIR "${xxhash_SOURCE_DIR}" FILES LICENSE)
add_library(kay-xxhash STATIC "${xxhash_SOURCE_DIR}/xxhash.c")
target_include_directories(kay-xxhash SYSTEM PUBLIC "${xxhash_SOURCE_DIR}")
target_link_libraries(kay-xxhash PRIVATE kay-sanitizers)
kay_optimize_in_debug(kay-xxhash)

# meshoptimizer: engine/import optimizes and encodes the meshes, engine/assets decodes them.
set(MESHOPT_INSTALL OFF)
FetchContent_Declare(meshoptimizer
    URL https://github.com/zeux/meshoptimizer/archive/refs/tags/v1.0.tar.gz
    URL_HASH SHA256=30d1c3651986b2074e847b17223a7269c9612ab7f148b944250f81214fed4993
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(meshoptimizer)
kay_add_license(NAME meshoptimizer VERSION 1.0 TERMS "MIT" SOURCE_DIR "${meshoptimizer_SOURCE_DIR}" FILES LICENSE.md)
target_link_libraries(meshoptimizer PRIVATE kay-sanitizers)
kay_optimize_in_debug(meshoptimizer)

# xatlas, which lays the meshes flat for the lightmaps: only engine/import/src/Xatlas.cpp sees its source, which it
# compiles without the threads and the messages of the library. Its project, for premake, is not used. It has no
# releases: this is the last commit.
FetchContent_Declare(xatlas
    URL https://github.com/jpcy/xatlas/archive/f700c7790aaa030e794b52ba7791a05c085faf0c.tar.gz
    URL_HASH SHA256=57b56dbedab3bf0a487e4c0ed3cc3fe79210d4a008d59a8326af59196a3487eb
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(xatlas)
kay_add_license(NAME xatlas VERSION "commit f700c77" TERMS "MIT" SOURCE_DIR "${xatlas_SOURCE_DIR}" FILES LICENSE)
add_library(kay-xatlas INTERFACE)
target_include_directories(kay-xatlas SYSTEM INTERFACE "${xatlas_SOURCE_DIR}/source/xatlas")

# Open Image Denoise, behind kay::bake::Denoiser: only tools/bake/src/Denoiser.cpp includes its header, the C one. A
# binary package with its shared libraries, which the programs load from where it is unpacked: the compiler of its
# sources (ISPC, and the GPU ones) is not needed, and no game links it. It brings oneTBB with it. Linux and Windows
# on x86-64, as the engine. On Windows its DLLs have to be copied beside the programs (M18).
if(WIN32)
    set(_kayOidnArchive oidn-2.5.1.x64.windows.zip)
    set(_kayOidnHash f11f91bc072a5e3a564515724cb72ab8fcfbc445c84a84c197ff9b16cc01396f)
else()
    set(_kayOidnArchive oidn-2.5.1.x86_64.linux.tar.gz)
    set(_kayOidnHash 743c3e2aff8c220d5d70fe6cb970fb3d36f2702d2693c61d1d148e404cf37cd6)
endif()
FetchContent_Declare(oidn
    URL "https://github.com/RenderKit/oidn/releases/download/v2.5.1/${_kayOidnArchive}"
    URL_HASH "SHA256=${_kayOidnHash}"
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(oidn)
unset(_kayOidnArchive)
unset(_kayOidnHash)
kay_add_license(NAME OpenImageDenoise VERSION 2.5.1 TERMS "Apache-2.0" SOURCE_DIR "${oidn_SOURCE_DIR}/doc"
    FILES LICENSE.txt third-party-programs.txt third-party-programs-oneTBB.txt third-party-programs-DPCPP.txt
    NOTES "Only in the programs that compute lightmaps (kay-tests too); loaded as a shared library.")
find_package(OpenImageDenoise 2.5.1 EXACT CONFIG REQUIRED PATHS "${oidn_SOURCE_DIR}" NO_DEFAULT_PATH)
add_library(kay-oidn INTERFACE)
target_link_libraries(kay-oidn INTERFACE OpenImageDenoise)

# yyjson, in C, behind kay::io::Json (engine/io): only engine/io/src/Json.cpp includes its header. Standard JSON
# only, from memory, without JSON Pointer and patches; the depth limit is Json::kMaxDepth.
set(YYJSON_INSTALL OFF)
set(YYJSON_DISABLE_INCR_READER ON)
set(YYJSON_DISABLE_FILE ON)
set(YYJSON_DISABLE_UTILS ON)
set(YYJSON_DISABLE_NON_STANDARD ON)
set(YYJSON_READER_DEPTH_LIMIT 100)
FetchContent_Declare(yyjson
    URL https://github.com/ibireme/yyjson/archive/refs/tags/0.13.0.tar.gz
    URL_HASH SHA256=34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae
    SYSTEM
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(yyjson)
kay_add_license(NAME yyjson VERSION 0.13.0 TERMS "MIT" SOURCE_DIR "${yyjson_SOURCE_DIR}" FILES LICENSE)
target_link_libraries(yyjson PRIVATE kay-sanitizers)

# zstd, in C, behind kay/io/Compression.h: only engine/io/src/Compression.cpp includes its header. Its CMake
# project stays out of the build (SOURCE_SUBDIR, as for GLM): the library is its three folders of sources,
# without its own threads, the formats before 1.0 and the assembly version of a decoder.
FetchContent_Declare(zstd
    URL https://github.com/facebook/zstd/releases/download/v1.6.0/zstd-1.6.0.tar.gz
    URL_HASH SHA256=2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8
    SOURCE_SUBDIR kay-no-cmake-project
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(zstd)
kay_add_license(NAME zstd VERSION 1.6.0 TERMS "BSD-3-Clause OR GPL-2.0-only"
    SOURCE_DIR "${zstd_SOURCE_DIR}" FILES LICENSE)
file(GLOB kay_zstd_sources
    "${zstd_SOURCE_DIR}/lib/common/*.c"
    "${zstd_SOURCE_DIR}/lib/compress/*.c"
    "${zstd_SOURCE_DIR}/lib/decompress/*.c")
add_library(kay-zstd STATIC ${kay_zstd_sources})
target_include_directories(kay-zstd SYSTEM PUBLIC "${zstd_SOURCE_DIR}/lib")
target_compile_definitions(kay-zstd PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0)
target_link_libraries(kay-zstd PRIVATE kay-sanitizers)
kay_optimize_in_debug(kay-zstd)

# Jolt Physics, behind kay/physics (engine/physics): no other module includes its headers. In a block, because the
# names of its options are of everyone (ENABLE_INSTALL, USE_ASSERTS): they must not reach the other projects.
# - The instructions of the engine: the baseline of x86-64 (SSE2), or those of KAY_X86_64_V3. Its headers choose their
#   code from the macros of the compiler, so the library and kay-physics must be built for the same ones.
# - Off, because the engine does not use them: the simulation of hair on the GPU, the reading of its own text and
#   binary scenes (ObjectStream), its profiler and its debug renderer, whose macros change its classes in every file
#   that includes them. The engine draws the shapes with its own lines (ARCHITECTURE.md §8).
# - Its asserts are on in the Debug builds only (JPH_DEBUG), and end in the engine's (engine/physics/src/
#   PhysicsLibrary.cpp).
# Its definitions are PUBLIC on its target: kay-physics sees its headers as they were compiled.
block(PROPAGATE jolt_SOURCE_DIR)
    set(JPH_BUILD_SHARED_LIBS OFF)
    set(ENABLE_ALL_WARNINGS OFF)
    set(ENABLE_INSTALL OFF)
    set(ENABLE_OBJECT_STREAM OFF)
    set(GENERATE_DEBUG_SYMBOLS OFF)
    set(OVERRIDE_CXX_FLAGS OFF)
    set(INTERPROCEDURAL_OPTIMIZATION OFF)
    set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF)
    set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF)
    set(PROFILER_IN_DEBUG_AND_RELEASE OFF)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF)
    foreach(instructions SSE4_1 SSE4_2 AVX AVX2 LZCNT TZCNT F16C FMADD)
        set(USE_${instructions} ${KAY_X86_64_V3})
    endforeach()
    foreach(compute DX12 VK MTL CPU_COMPUTE)
        set(JPH_USE_${compute} OFF)
    endforeach()
    FetchContent_Declare(jolt
        URL https://github.com/jrouwe/JoltPhysics/archive/refs/tags/v5.7.0.tar.gz
        URL_HASH SHA256=9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc
        SOURCE_SUBDIR Build
        SYSTEM
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(jolt)
endblock()
kay_add_license(NAME JoltPhysics VERSION 5.7.0 TERMS "MIT" SOURCE_DIR "${jolt_SOURCE_DIR}" FILES LICENSE)
# With the sanitizers too: ThreadSanitizer must see the atomics of its jobs.
target_link_libraries(Jolt PRIVATE kay-sanitizers)
kay_optimize_in_debug(Jolt)

# miniaudio, in C, behind kay/audio (engine/audio): only its own sources include the header, through
# engine/audio/src/Miniaudio.h. Its CMake project stays out of the build (SOURCE_SUBDIR, as for GLM): the library is one
# source file, and stb_vorbis another. The macros sit on the target, because the header declares other structures with others:
# - of the system's outputs, those that the engine uses, and the null one, which plays into nothing. The library opens
#   the one that is there while the program runs, so the build needs none of them;
# - without the readers of FLAC and MP3, the writers, and its own manager of the files, which kay/io reads.
FetchContent_Declare(miniaudio
    URL https://github.com/mackron/miniaudio/archive/refs/tags/0.11.26.tar.gz
    URL_HASH SHA256=838ba55a21c9142adf7b76bdc4351e5cd8b7ae128f46b25ec25f94ae9969c600
    SOURCE_SUBDIR kay-no-cmake-project
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(miniaudio)
kay_add_license(NAME miniaudio VERSION 0.11.26 TERMS "MIT-0 OR Unlicense (public domain)"
    SOURCE_DIR "${miniaudio_SOURCE_DIR}" FILES LICENSE)
find_package(Threads REQUIRED)
add_library(kay-miniaudio STATIC "${miniaudio_SOURCE_DIR}/miniaudio.c" "${stb_SOURCE_DIR}/stb_vorbis.c")
# miniaudio reads Ogg Vorbis with stb_vorbis, of the stb above, when its declarations come first.
set_source_files_properties("${miniaudio_SOURCE_DIR}/miniaudio.c" PROPERTIES
    COMPILE_DEFINITIONS STB_VORBIS_HEADER_ONLY
    COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/FI,-include>;${stb_SOURCE_DIR}/stb_vorbis.c")
# A damaged file breaks its assertions, on the way to an error that the engine handles.
set_source_files_properties("${stb_SOURCE_DIR}/stb_vorbis.c" PROPERTIES COMPILE_DEFINITIONS NDEBUG)
target_include_directories(kay-miniaudio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
target_compile_definitions(kay-miniaudio PUBLIC
    MA_ENABLE_ONLY_SPECIFIC_BACKENDS MA_ENABLE_WASAPI MA_ENABLE_PULSEAUDIO MA_ENABLE_ALSA MA_ENABLE_NULL
    MA_NO_FLAC MA_NO_MP3 MA_NO_ENCODING MA_NO_GENERATION MA_NO_RESOURCE_MANAGER)
target_link_libraries(kay-miniaudio
    PUBLIC Threads::Threads ${CMAKE_DL_LIBS} "$<$<NOT:$<PLATFORM_ID:Windows>>:m>"
    PRIVATE kay-sanitizers)
# Not with the sanitizers: optimizing the checks that AddressSanitizer adds, GCC 16 warns of a null pointer that the code
# never has (-Wstringop-overflow in ma_engine_node_process_pcm_frames__sound).
if(NOT KAY_SANITIZERS)
    kay_optimize_in_debug(kay-miniaudio)
endif()

# GameNetworkingSockets, of Valve, behind kay/net (engine/net): only engine/net/src/Steam.h includes its headers. It needs
# protobuf for the packets between two programs, and a library of cryptography.
#
# protobuf, built from its sources: 21.12 is the last version that does not need Abseil too. Its compiler, protoc, runs in
# this build alone, for three files, so nobody waits for the compiler to optimize it. In a block for the names of its
# options, as Jolt. Its project was written for an old CMake: with the policies of ours it listens to those options.
block(PROPAGATE protobuf_SOURCE_DIR)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.28)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/protoc")
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
    set(protobuf_BUILD_TESTS OFF)
    set(protobuf_BUILD_SHARED_LIBS OFF)
    set(protobuf_INSTALL OFF)
    set(protobuf_WITH_ZLIB OFF)
    FetchContent_Declare(protobuf
        URL https://github.com/protocolbuffers/protobuf/releases/download/v21.12/protobuf-cpp-3.21.12.tar.gz
        URL_HASH SHA256=4eab9b524aa5913c6fffb20b2a8abf5ef7f95a80bc0701f3a6dbb4c607f73460
        SYSTEM
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(protobuf)
endblock()
kay_add_license(NAME protobuf VERSION 3.21.12 TERMS "BSD-3-Clause" SOURCE_DIR "${protobuf_SOURCE_DIR}" FILES LICENSE)
target_link_libraries(libprotobuf PRIVATE kay-sanitizers)
target_link_libraries(libprotoc PRIVATE kay-sanitizers)
kay_optimize_in_debug(libprotobuf)
if(NOT MSVC)
    target_compile_options(libprotobuf PRIVATE -w)
    target_compile_options(libprotoc PRIVATE -O0 -w)
endif()

# The cryptography of GameNetworkingSockets: that of Windows, and OpenSSL elsewhere, the one dependency that the system
# must give, because it has no CMake project and its security fixes come with the system's updates.
if(NOT WIN32)
    find_package(OpenSSL 1.1.1 COMPONENTS Crypto)
    if(NOT OPENSSL_FOUND)
        message(FATAL_ERROR
            "The headers of OpenSSL are missing: install them with 'sudo dnf install openssl-devel' on Fedora, "
            "'sudo apt install libssl-dev' on Debian and Ubuntu, then configure again.")
    endif()
endif()

# Its CMake project stays out of the build (SOURCE_SUBDIR, as for GLM): the library is the sources below, its own list
# without the connections through a server that lets two players meet (STEAMNETWORKINGSOCKETS_ENABLE_ICE), which the
# engine has no server for.
FetchContent_Declare(gamenetworkingsockets
    URL https://github.com/ValveSoftware/GameNetworkingSockets/archive/refs/tags/v1.6.1.tar.gz
    URL_HASH SHA256=4091ddcb5285134d5d0e97385ae4792b828e5b103c8ae2c79652dc7d177366d9
    SOURCE_SUBDIR kay-no-cmake-project
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(gamenetworkingsockets)
kay_add_license(NAME GameNetworkingSockets VERSION 1.6.1 TERMS "BSD-3-Clause"
    SOURCE_DIR "${gamenetworkingsockets_SOURCE_DIR}" FILES LICENSE)
add_library(kay-gns STATIC)
block()
    set(source "${gamenetworkingsockets_SOURCE_DIR}/src")
    set(generated "${CMAKE_BINARY_DIR}/gns-messages")
    file(MAKE_DIRECTORY "${generated}")
    foreach(messages certs udp "")
        string(JOIN "_" name steamnetworkingsockets_messages ${messages})
        add_custom_command(
            OUTPUT "${generated}/${name}.pb.cc" "${generated}/${name}.pb.h"
            COMMAND protobuf::protoc "--cpp_out=${generated}" "-I${source}/common" "${source}/common/${name}.proto"
            DEPENDS protobuf::protoc "${source}/common/${name}.proto"
            COMMENT "Generating ${name}.pb.cc"
            VERBATIM)
        target_sources(kay-gns PRIVATE "${generated}/${name}.pb.cc" "${generated}/${name}.pb.h")
    endforeach()
    set(clientlib steamnetworkingsockets/clientlib)
    set(files
        common/steamid.cpp common/crypto.cpp common/crypto_textencode.cpp common/keypair.cpp
        steamnetworkingsockets/steamnetworkingsockets_certs.cpp
        steamnetworkingsockets/steamnetworkingsockets_certstore.cpp
        steamnetworkingsockets/steamnetworkingsockets_shared.cpp
        steamnetworkingsockets/steamnetworkingsockets_stats.cpp
        steamnetworkingsockets/steamnetworkingsockets_thinker.cpp
        ${clientlib}/csteamnetworkingsockets.cpp
        ${clientlib}/csteamnetworkingmessages.cpp
        ${clientlib}/steamnetworkingsockets_flat.cpp
        ${clientlib}/steamnetworkingsockets_connections.cpp
        ${clientlib}/steamnetworkingsockets_socketthread.cpp
        ${clientlib}/steamnetworkingsockets_lowlevel_misc.cpp
        ${clientlib}/steamnetworkingsockets_spew.cpp
        ${clientlib}/steamnetworkingsockets_taskqueue.cpp
        ${clientlib}/steamnetworkingsockets_p2p.cpp
        ${clientlib}/steamnetworkingsockets_snp.cpp
        ${clientlib}/steamnetworkingsockets_udp.cpp
        tier0/dbg.cpp tier0/platformtime.cpp tier0/valve_tracelogging.cpp
        tier1/netadr.cpp tier1/utlbuffer.cpp tier1/utlmemory.cpp tier1/ipv6text.c
        vstdlib/strtools.cpp)
    if(WIN32)
        list(APPEND files common/crypto_bcrypt.cpp common/crypto_25519_donna.cpp
            external/curve25519-donna/curve25519.c external/curve25519-donna/curve25519_VALVE_sse2.c
            external/ed25519-donna/ed25519_VALVE.c external/ed25519-donna/ed25519_VALVE_sse2.c)
        target_compile_definitions(kay-gns
            PRIVATE VALVE_CRYPTO_BCRYPT VALVE_CRYPTO_25519_DONNA ED25519_HASH_BCRYPT
            PUBLIC _WINDOWS)
        target_link_libraries(kay-gns PRIVATE ws2_32 crypt32 winmm iphlpapi bcrypt)
    else()
        list(APPEND files common/crypto_openssl.cpp common/crypto_25519_openssl.cpp common/crypto_digest_opensslevp.cpp
            common/crypto_symmetric_opensslevp.cpp common/opensslwrapper.cpp)
        target_compile_definitions(kay-gns
            PRIVATE VALVE_CRYPTO_OPENSSL VALVE_CRYPTO_25519_OPENSSLEVP
            PUBLIC LINUX)
        target_link_libraries(kay-gns PRIVATE OpenSSL::Crypto)
    endif()
    list(TRANSFORM files PREPEND "${source}/")
    target_sources(kay-gns PRIVATE ${files})
    target_include_directories(kay-gns
        SYSTEM PUBLIC "${gamenetworkingsockets_SOURCE_DIR}/include"
        PRIVATE "${source}/common" "${source}/public" "${generated}")
endblock()
# As its own project does: its functions are made here, and its users find them in a static library.
target_compile_definitions(kay-gns
    PRIVATE STEAMNETWORKINGSOCKETS_FOREXPORT GOOGLE_PROTOBUF_NO_RTTI VALVE_CRYPTO_ENABLE_25519 ENABLE_OPENSSLCONNECTION
    INTERFACE STEAMNETWORKINGSOCKETS_STATIC_LINK)
set_target_properties(kay-gns PROPERTIES CXX_EXTENSIONS ON CXX_VISIBILITY_PRESET hidden C_VISIBILITY_PRESET hidden)
target_link_libraries(kay-gns PRIVATE protobuf::libprotobuf Threads::Threads kay-sanitizers)
if(NOT MSVC)
    target_compile_options(kay-gns PRIVATE -w -fno-strict-aliasing $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)
endif()
kay_optimize_in_debug(kay-gns)

# Tracy, the profiler's client, only with KAY_TRACY (the profile preset). The client is one source file, built
# into TracyClient, which kay-core links behind kay/core/Profile.h.
# - On demand: nothing is collected until a profiler connects, and only a profiler on this machine can connect.
# - Off, because the engine does not use them and each costs a thread or work at start-up: call stacks; system
#   tracing, which needs root; frame images; the crash handler, which would take the signals that core's own
#   handler wants (M7.6) and would treat SIGPIPE as a crash.
# - The lookup of the ROCm profiler SDK is disabled: Tracy would link it wherever ROCm is installed.
# Plain variables set Tracy's options: Tracy requires CMake 3.13, so its option() calls keep them (CMP0077).
# On Linux the client also defines dlclose() as a function that does nothing (client/TracyOverride.cpp), so that
# call stacks can name the code of unloaded libraries. The programs export it: in the builds with Tracy no library
# is ever unloaded, the Vulkan drivers and layers included. volk's call to dlclose() alone is enough to pull the
# client into every program that links volk, even without a zone.
if(KAY_TRACY)
    set(TRACY_ENABLE ON)
    set(TRACY_ON_DEMAND ON)
    set(TRACY_ONLY_LOCALHOST ON)
    set(TRACY_NO_CALLSTACK ON)
    set(TRACY_NO_SYSTEM_TRACING ON)
    set(TRACY_NO_FRAME_IMAGE ON)
    set(TRACY_NO_CRASH_HANDLER ON)
    set(CMAKE_DISABLE_FIND_PACKAGE_rocprofiler-sdk ON)
    FetchContent_Declare(tracy
        URL https://github.com/wolfpld/tracy/archive/refs/tags/v0.15.0.tar.gz
        URL_HASH SHA256=3d57da54aa67d7875da1e8fecd0bd5957675cef73c27dd52bffb6ab8d290a5e6
        SYSTEM
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(tracy)
    # The three source files besides LICENSE are there for the license texts at their top: binary
    # redistributions must reproduce them.
    kay_add_license(NAME Tracy VERSION 0.15.0 TERMS "BSD-3-Clause" SOURCE_DIR "${tracy_SOURCE_DIR}"
        FILES LICENSE public/common/tracy_lz4.hpp public/client/tracy_concurrentqueue.h
              public/client/tracy_SPSCQueue.h
        NOTES
            "The client contains three libraries whose license texts are the comments at the top of the files"
            "copied here: LZ4 (BSD-2-Clause, Copyright (c) Yann Collet) in tracy_lz4.hpp, moodycamel's"
            "ConcurrentQueue (Simplified BSD, Copyright (c) 2013-2016, Cameron Desrochers) in"
            "tracy_concurrentqueue.h, and SPSCQueue (MIT, Copyright (c) 2020 Erik Rigtorp) in tracy_SPSCQueue.h."
            "It also contains rpmalloc (Mattias Jansson), which is in the public domain. Call stacks are off, so"
            "libbacktrace is not compiled in."
            "Only the builds with KAY_TRACY (the profile preset) contain Tracy: they are for development.")
    # Compiled with the sanitizers too, when they are on, like enkiTS: ThreadSanitizer must see the atomics of the
    # client. Only their compile options: linking kay-sanitizers would put it into the link interface of
    # TracyClient, which Tracy exports and installs, and CMake refuses to export a target that needs another one
    # outside its export set. The programs link the sanitizer runtimes through the engine's targets.
    target_compile_options(TracyClient PRIVATE $<TARGET_PROPERTY:kay-sanitizers,INTERFACE_COMPILE_OPTIONS>)
endif()

if(KAY_BUILD_TESTS)
    set(DOCTEST_NO_INSTALL ON)
    set(DOCTEST_WITH_TESTS OFF)
    # tests/main.cpp provides main(), so doctest's prebuilt main library is not needed.
    set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF)
    FetchContent_Declare(doctest
        URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
        URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
        SYSTEM
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(doctest)

    # FLIP is one header: the archive of its repository is 57 MB, nearly all of it pictures.
    set(kay_flip_folder "${FETCHCONTENT_BASE_DIR}/flip-header")
    FetchContent_Declare(flip
        URL https://raw.githubusercontent.com/NVlabs/flip/6540b718977062a930874cd054e82b866a2e8a70/src/cpp/FLIP.h
        URL_HASH SHA256=c6dfe508adb7802a9f602114ece3d822dccb739ba389b97320c91cf2b1ddbc07
        DOWNLOAD_NO_EXTRACT ON
        DOWNLOAD_DIR "${kay_flip_folder}")
    FetchContent_MakeAvailable(flip)
    add_library(kay-flip INTERFACE)
    target_include_directories(kay-flip SYSTEM INTERFACE "${kay_flip_folder}")
endif()

kay_write_license_index()
