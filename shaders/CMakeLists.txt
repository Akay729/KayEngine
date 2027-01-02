# SPDX-License-Identifier: MIT
# List only the shaders that have entry points. The modules in common/ are imported, not compiled on their
# own: slangc's depfile rebuilds every shader that imports one when it changes.
kay_add_shaders(kay-shaders
    OUTPUT_DIR "${KAY_SHADER_OUTPUT_DIR}"
    INCLUDE_DIRS "${smaa_SOURCE_DIR}" # SMAA.hlsl, for smaa.slang
    SOURCES
        ambient_occlusion.slang
        debug_draw.slang
        exposure.slang
        forward.slang
        fxaa.slang
        gbuffer.slang
        gbuffer_lightmaps.slang
        gbuffer_view.slang
        imgui.slang
        light_clusters.slang
        lighting.slang
        lighting_vertex.slang
        lightmap_view.slang
        picking.slang
        shadow.slang
        smaa.slang
        taa.slang
        tonemap.slang)

# SGSR 2, and FSR 3.1: our passes around AMD's headers of thirdparty/fsr3/. Warning 39001: they declare the binding of
# the storage textures once for each format.
kay_add_shaders(kay-upscaler-shaders
    OUTPUT_DIR "${KAY_SHADER_OUTPUT_DIR}"
    INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fsr3"
    DISABLED_WARNINGS 39001
    SOURCES
        fsr3/fsr3_accumulate.slang
        fsr3/fsr3_clear.slang
        fsr3/fsr3_luma_instability.slang
        fsr3/fsr3_luma_pyramid.slang
        fsr3/fsr3_prepare_inputs.slang
        fsr3/fsr3_prepare_reactivity.slang
        fsr3/fsr3_shading_change.slang
        fsr3/fsr3_shading_change_pyramid.slang
        sgsr2.slang)
# Whoever needs the shaders (the programs, and F5 in the sandbox) builds kay-shaders.
add_dependencies(kay-shaders kay-upscaler-shaders)
