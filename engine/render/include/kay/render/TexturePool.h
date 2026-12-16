// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

// The temporary textures of render graphs (RenderGraph::createTexture), kept between executions: each frame
// reuses the textures of the frame before instead of creating new ones. A texture is reused for a temporary
// texture of the same size, format, samples and usages; among those that fit, the pool prefers the one
// created for a texture of the same name, so RenderDoc shows the right names. Within one execution every
// temporary texture has a texture of its own.
//
// Textures that the last kMaxIdleExecutions executions did not use are destroyed, for example the ones of the
// old size after the window is resized. The pool may serve several graphs, executed one after the other.
// Destroy it before the device: its destructor destroys its textures.
class TexturePool
{
public:
    static constexpr u32 kMaxIdleExecutions = 3;

    explicit TexturePool(rhi::Device& device) : m_device(&device) {}
    ~TexturePool();
    TexturePool(const TexturePool&) = delete;
    TexturePool& operator=(const TexturePool&) = delete;
    TexturePool(TexturePool&&) = delete;
    TexturePool& operator=(TexturePool&&) = delete;

    // Textures the pool holds, in use or not.
    [[nodiscard]] u32 textureCount() const { return static_cast<u32>(m_entries.size()); }
    // The memory of their pixels, in bytes: width × height × bytes per pixel × samples of each, without the
    // padding and the alignment the GPU adds. It shows, for example, how much the G-buffer grows with MSAA.
    [[nodiscard]] u64 pixelBytes() const;

private:
    friend class RenderGraph;

    struct Entry
    {
        rhi::TextureHandle texture;
        u32 width = 0;
        u32 height = 0;
        rhi::Format format = rhi::Format::Undefined;
        u32 samples = 1;
        rhi::TextureUsage usage = rhi::TextureUsage::None;
        std::string name;      // of the temporary texture it was created for
        u64 lastExecution = 0; // the last execution that used it
        bool inUse = false;    // taken in the current execution
    };

    // An execution (RenderGraph::execute) takes its textures between beginExecution and endExecution.
    void beginExecution();
    // A free texture that fits, created if there is none; invalid when it cannot be created (logged).
    [[nodiscard]] rhi::TextureHandle acquire(u32 width, u32 height, rhi::Format format, u32 samples,
                                             rhi::TextureUsage usage, std::string_view name);
    // Gives back the textures of the execution and destroys those left idle too long.
    void endExecution();

    rhi::Device* m_device;
    std::vector<Entry> m_entries;
    u64 m_execution = 0; // executions begun so far
    bool m_executing = false;
};

} // namespace kay::render
