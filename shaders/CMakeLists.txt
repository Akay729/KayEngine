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
