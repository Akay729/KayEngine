// SPDX-License-Identifier: MIT
#pragma once

// Takes the noise of the path tracer away from the lightmaps, with the neural network that Open Image Denoise
// has for them.

#include <memory>
#include <optional>

#include "kay/bake/LightmapImage.h"
#include "kay/core/Types.h"

namespace kay::bake
{

class Denoiser
{
public:
    // It works on the CPU, with threads of its own: as many as `threads`, or one for each core with 0.
    // nullopt, after logging why, when it cannot start.
    [[nodiscard]] static std::optional<Denoiser> create(u32 threads = 0);
    ~Denoiser();
    Denoiser(Denoiser&& other) noexcept;
    Denoiser& operator=(Denoiser&& other) noexcept;
    Denoiser(const Denoiser&) = delete;
    Denoiser& operator=(const Denoiser&) = delete;

    // The light and the directions of the texels that are Lit; the others come out as fillLightmap leaves
    // them. False, after logging why, when it fails: the image is then to be thrown away.
    [[nodiscard]] bool denoise(LightmapImage& image);

private:
    struct Impl;
    explicit Denoiser(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::bake
