#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/render/handles.h"
#include "leisure/render/material.h"
#include "leisure/render/renderer.h"

namespace leisure {

class IRenderer;
class Material;
class MaterialPipeline;
class Scene;
class SceneNode;

struct TerrainDesc {
    Vec2 size = Vec2(64.0f, 64.0f);
    uint32_t component_count_x = 4;
    uint32_t component_count_z = 4;
    uint32_t quads_per_component = 16;
    float height_scale = 1.0f;
    Vec2 uv_scale = Vec2(8.0f, 8.0f);
    std::vector<float> heights;
    std::function<float(float x, float z)> height_function;
};

class Terrain {
public:
    Terrain() = default;
    ~Terrain();

    bool Initialize(IRenderer* renderer, const TerrainDesc& desc);
    void Cleanup();

    MeshHandle GetMesh() const { return mesh_; }
    const TerrainDesc& GetDesc() const { return desc_; }
    float GetHeight(float x, float z) const;

    std::shared_ptr<SceneNode> CreateNode(
        Scene* scene, PipelineHandle pipeline,
        const Material& material) const;
    std::shared_ptr<SceneNode> CreateNode(
        Scene* scene, std::shared_ptr<MaterialPipeline> pipeline,
        const Material& material) const;
    std::shared_ptr<SceneNode> CreateNode(
        Scene* scene, PipelineHandle pipeline,
        const MaterialParameters& material = {}) const;
    std::shared_ptr<SceneNode> CreateNode(
        Scene* scene, std::shared_ptr<MaterialPipeline> pipeline,
        const MaterialParameters& material = {}) const;

    static MeshData BuildMeshData(const TerrainDesc& desc);

private:
    IRenderer* renderer_ = nullptr;
    TerrainDesc desc_;
    MeshHandle mesh_ = INVALID_MESH;
};

}  // namespace leisure
