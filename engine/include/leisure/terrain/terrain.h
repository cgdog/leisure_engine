#pragma once

#include <functional>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/render/handles.h"
#include "leisure/render/material.h"
#include "leisure/render/renderer.h"
#include "leisure/scene/scene_node_handle.h"

namespace leisure {

class IRenderer;
class Material;
class Scene;

/** Height-grid dimensions, subdivision, UV, and source data. */
struct TerrainDesc {
    /** World-space X/Z footprint. */
    Vec2 size = Vec2(64.0f, 64.0f);
    /** Number of generated components along X. */
    uint32_t component_count_x = 4;
    /** Number of generated components along Z. */
    uint32_t component_count_z = 4;
    /** Quad resolution of each component on both axes. */
    uint32_t quads_per_component = 16;
    /** Multiplier applied to sampled heights. */
    float height_scale = 1.0f;
    /** Texture-coordinate tiling across the full terrain. */
    Vec2 uv_scale = Vec2(8.0f, 8.0f);
    /** Optional row-major samples for the complete vertex grid. */
    std::vector<float> heights;
    /** Optional procedural height provider in local X/Z space. */
    std::function<float(float x, float z)> height_function;
};

/** Renderer-owned height-grid mesh with matching height sampling helpers. */
class Terrain {
public:
    /** Creates an empty terrain. */
    Terrain() = default;
    /** Destroys the generated mesh if still initialized. */
    ~Terrain();

    /** Builds and uploads terrain mesh data described by desc. */
    bool Initialize(IRenderer* renderer, const TerrainDesc& desc);
    /** Releases the generated renderer mesh. */
    void Cleanup();

    /** Returns the generated renderer mesh handle. */
    MeshHandle GetMesh() const { return mesh_; }
    /** Returns the description used by the current terrain. */
    const TerrainDesc& GetDesc() const { return desc_; }
    /** Samples terrain height at local X/Z coordinates. */
    float GetHeight(float x, float z) const;

    /** Creates a Scene node using a Material and the generated mesh. */
    SceneNodeHandle CreateNode(
        Scene* scene, PipelineHandle pipeline,
        const Material& material) const;
    /** Creates a Scene node using raw material parameters. */
    SceneNodeHandle CreateNode(
        Scene* scene, PipelineHandle pipeline,
        const MaterialParameters& material = {}) const;

    /** Generates CPU mesh data without uploading it. */
    static MeshData BuildMeshData(const TerrainDesc& desc);

private:
    IRenderer* renderer_ = nullptr;
    TerrainDesc desc_;
    MeshHandle mesh_ = INVALID_MESH;
};

}  // namespace leisure
