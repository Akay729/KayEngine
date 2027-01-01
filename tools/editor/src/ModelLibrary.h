// SPDX-License-Identifier: MIT
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/render/GpuAssets.h"
#include "kay/scene/Level.h"

namespace kay
{
class JobSystem;
} // namespace kay

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::editor
{

// A mesh of a model, on the GPU.
struct LibraryMesh
{
    std::string name;
    u32 number = 0; // in the GpuAssets
    math::Aabb bounds;
    u32 model = 0; // among ModelLibrary::models
};

// The models of a level on the GPU, as kay-cook has made them: meshes, materials and images.
class ModelLibrary
{
public:
    struct Model
    {
        Guid guid;
        std::string path;
        Hash128 key; // assets::CookedSource::key of the files that were loaded
        // In the order of the file. Empty for a model that cannot be read.
        std::vector<Guid> meshes;
    };

    // `cookedFolder` is the one of the cooked files: "content:/.cooked". All must outlive the library.
    ModelLibrary(rhi::Device& device, const io::FileSystem& files, JobSystem& jobs, std::string cookedFolder);

    // Loads the models that the level names and that are not here yet, and waits for them. A model that
    // cannot be read is an error in the log, and what it has is not drawn. Images larger than `maxImageSize`
    // pixels on a side lose their largest levels. When none of the models that are here is in the level, or
    // kay-cook has made one of them again, they leave their place first. Not between Device::beginFrame and
    // endFrame.
    void load(const scene::Level& level, u32 maxImageSize);

    // nullptr when no model has it.
    [[nodiscard]] const LibraryMesh* find(const Guid& mesh) const;
    [[nodiscard]] const std::vector<Model>& models() const { return m_models; }
    [[nodiscard]] const render::GpuAssets& assets() const { return *m_assets; }
    // The mesh of game::addProbeSpheres among the assets, which the first call adds to them. nullopt, after
    // logging why, when it cannot.
    [[nodiscard]] std::optional<u32> probeSphere();
    [[nodiscard]] std::optional<u32> mirrorSphere(); // that of game::addReflectionSpheres
    // Another number each time that the meshes change.
    [[nodiscard]] u32 generation() const { return m_generation; }
    // Whether the light that the materials emit is that of real lamps, in cd/m²
    // (KHR_materials_emissive_strength), and not a color between 0 and 1.
    [[nodiscard]] bool givesLuminances() const { return m_givesLuminances; }

private:
    void clear();
    void loadModel(const scene::LevelModel& source, const Hash128& key, u32 maxImageSize);

    rhi::Device& m_device;
    const io::FileSystem& m_files;
    JobSystem& m_jobs;
    std::string m_cookedFolder;
    std::optional<render::GpuAssets> m_assets; // never empty
    std::vector<Model> m_models;
    std::map<Guid, LibraryMesh> m_meshes;
    u32 m_generation = 0;
    bool m_givesLuminances = false;
    std::optional<u32> m_probeSphere;
    std::optional<u32> m_mirrorSphere;
};

} // namespace kay::editor
