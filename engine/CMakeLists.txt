# SPDX-License-Identifier: MIT
# In the order of the module table (ARCHITECTURE.md §3): each module uses only the ones before it.
add_subdirectory(core)
add_subdirectory(math)
add_subdirectory(platform)
add_subdirectory(io)
add_subdirectory(rhi)
add_subdirectory(assets)
add_subdirectory(scene)
add_subdirectory(render)
add_subdirectory(physics)
add_subdirectory(audio)
add_subdirectory(net)
add_subdirectory(game)
# Not a module of the running engine: the readers of the source formats, for the tools and for the programs that
# want them. It uses assets and the modules before it.
add_subdirectory(import)
