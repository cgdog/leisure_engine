#include "leisure/terrain/terrain.h"

#include "leisure/core/material.h"
#include "leisure/scene/node.h"
#include "leisure/scene/scene.h"

#include <algorithm>
#include <cmath>

namespace leisure {
namespace {

uint32_t VertexCountX(const TerrainDesc& desc) {
    return std::max(1u, desc.component_count_x) *
        std::max(1u, desc.quads_per_component) + 1u;
}

uint32_t VertexCountZ(const TerrainDesc& desc) {
    return std::max(1u, desc.component_count_z) *
        std::max(1u, desc.quads_per_component) + 1u;
}

float SampleHeightGrid(const TerrainDesc& desc, uint32_t x, uint32_t z) {
    const uint32_t count_x = VertexCountX(desc);
    const uint32_t count_z = VertexCountZ(desc);
    if (desc.heights.size() ==
        static_cast<size_t>(count_x) * static_cast<size_t>(count_z)) {
        return desc.heights[static_cast<size_t>(z) * count_x + x] *
            desc.height_scale;
    }
    const float u = count_x > 1 ?
        static_cast<float>(x) / static_cast<float>(count_x - 1) : 0.0f;
    const float v = count_z > 1 ?
        static_cast<float>(z) / static_cast<float>(count_z - 1) : 0.0f;
    const float world_x = (u - 0.5f) * desc.size.x;
    const float world_z = (v - 0.5f) * desc.size.y;
    if (desc.height_function) {
        return desc.height_function(world_x, world_z) * desc.height_scale;
    }
    return 0.0f;
}

Vec3 CalculateNormal(const TerrainDesc& desc, uint32_t x, uint32_t z) {
    const uint32_t count_x = VertexCountX(desc);
    const uint32_t count_z = VertexCountZ(desc);
    const uint32_t left = x > 0 ? x - 1 : x;
    const uint32_t right = std::min(count_x - 1, x + 1);
    const uint32_t down = z > 0 ? z - 1 : z;
    const uint32_t up = std::min(count_z - 1, z + 1);
    const float h_l = SampleHeightGrid(desc, left, z);
    const float h_r = SampleHeightGrid(desc, right, z);
    const float h_d = SampleHeightGrid(desc, x, down);
    const float h_u = SampleHeightGrid(desc, x, up);
    const float dx = desc.size.x / static_cast<float>(
        std::max(1u, count_x - 1));
    const float dz = desc.size.y / static_cast<float>(
        std::max(1u, count_z - 1));
    return Normalize(Vec3(
        -(h_r - h_l) / std::max(dx, 0.0001f),
        2.0f,
        -(h_u - h_d) / std::max(dz, 0.0001f)));
}

}  // namespace

Terrain::~Terrain() {
    Cleanup();
}

bool Terrain::Initialize(IRenderer* renderer, const TerrainDesc& desc) {
    Cleanup();
    if (!renderer) return false;
    renderer_ = renderer;
    desc_ = desc;
    MeshData mesh_data = BuildMeshData(desc_);
    mesh_ = renderer_->CreateMesh(mesh_data);
    return mesh_ != INVALID_MESH;
}

void Terrain::Cleanup() {
    if (renderer_ && mesh_ != INVALID_MESH) {
        renderer_->DestroyMesh(mesh_);
    }
    mesh_ = INVALID_MESH;
    renderer_ = nullptr;
}

float Terrain::GetHeight(float x, float z) const {
    if (desc_.height_function) {
        return desc_.height_function(x, z) * desc_.height_scale;
    }
    return 0.0f;
}

std::shared_ptr<SceneNode> Terrain::CreateNode(
    Scene* scene, PipelineHandle pipeline,
    const Material& material) const {
    if (pipeline == INVALID_PIPELINE) {
        return nullptr;
    }
    return CreateNode(
        scene, std::make_shared<MaterialPipeline>(pipeline, "terrain"),
        material);
}

std::shared_ptr<SceneNode> Terrain::CreateNode(
    Scene* scene, std::shared_ptr<MaterialPipeline> pipeline,
    const Material& material) const {
    if (!scene || mesh_ == INVALID_MESH || !pipeline ||
        !pipeline->IsValid()) {
        return nullptr;
    }
    auto node = scene->CreateNode("terrain");
    node->SetMesh(mesh_);
    Material material_with_pipeline = material;
    material_with_pipeline.SetPipeline(pipeline);
    node->SetMaterial(material_with_pipeline);
    return node;
}

std::shared_ptr<SceneNode> Terrain::CreateNode(
    Scene* scene, PipelineHandle pipeline,
    const MaterialParameters& material) const {
    Material material_resource;
    material_resource.GetParameters() = material;
    return CreateNode(scene, pipeline, material_resource);
}

std::shared_ptr<SceneNode> Terrain::CreateNode(
    Scene* scene, std::shared_ptr<MaterialPipeline> pipeline,
    const MaterialParameters& material) const {
    Material material_resource;
    material_resource.GetParameters() = material;
    return CreateNode(scene, std::move(pipeline), material_resource);
}

MeshData Terrain::BuildMeshData(const TerrainDesc& desc) {
    MeshData data;
    const uint32_t count_x = VertexCountX(desc);
    const uint32_t count_z = VertexCountZ(desc);
    data.vertices.reserve(
        static_cast<size_t>(count_x) * static_cast<size_t>(count_z));
    const float inv_x = count_x > 1 ?
        1.0f / static_cast<float>(count_x - 1) : 0.0f;
    const float inv_z = count_z > 1 ?
        1.0f / static_cast<float>(count_z - 1) : 0.0f;

    for (uint32_t z = 0; z < count_z; ++z) {
        for (uint32_t x = 0; x < count_x; ++x) {
            const float u = static_cast<float>(x) * inv_x;
            const float v = static_cast<float>(z) * inv_z;
            Vertex vertex;
            vertex.position = Vec3(
                (u - 0.5f) * desc.size.x,
                SampleHeightGrid(desc, x, z),
                (v - 0.5f) * desc.size.y);
            vertex.normal = CalculateNormal(desc, x, z);
            vertex.texcoord = Vec2(u, v) * desc.uv_scale;
            vertex.color = Mix(
                Vec3(0.28f, 0.42f, 0.22f),
                Vec3(0.62f, 0.58f, 0.48f),
                Clamp((vertex.position.y + 2.0f) / 6.0f, 0.0f, 1.0f));
            vertex.tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f);
            data.vertices.push_back(vertex);
        }
    }

    data.indices.reserve(
        static_cast<size_t>(count_x - 1) *
        static_cast<size_t>(count_z - 1) * 6);
    for (uint32_t z = 0; z + 1 < count_z; ++z) {
        for (uint32_t x = 0; x + 1 < count_x; ++x) {
            const uint32_t i0 = z * count_x + x;
            const uint32_t i1 = i0 + 1;
            const uint32_t i2 = i0 + count_x;
            const uint32_t i3 = i2 + 1;
            data.indices.push_back(i0);
            data.indices.push_back(i2);
            data.indices.push_back(i1);
            data.indices.push_back(i1);
            data.indices.push_back(i2);
            data.indices.push_back(i3);
        }
    }
    return data;
}

}  // namespace leisure
