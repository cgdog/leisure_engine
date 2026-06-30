#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "leisure/core/material.h"
#include "leisure/render/frame_data.h"
#include "leisure/scene/component.h"

namespace leisure {

/**
 * @brief Renderable component containing mesh/material draw slots.
 *
 * The current renderer still consumes one MeshHandle per draw. This component
 * keeps the public model ready for multi-submesh renderers while preserving the
 * existing single-mesh SceneNode API through slot 0.
 */
class MeshRenderer : public Component {
public:
    struct SubmeshSlot {
        MeshHandle mesh = INVALID_MESH;
        PipelineHandle pipeline = INVALID_PIPELINE;
        TextureHandle texture = INVALID_TEXTURE;
        std::shared_ptr<Material> material;
        MaterialParameters material_parameters;
        uint32_t submesh_index = 0;
        InstanceBufferHandle instance_buffer = INVALID_INSTANCE_BUFFER;
        uint32_t instance_count = 1;
        bool visible = true;
    };

    MeshRenderer();

    void SetSubmeshCount(size_t count);
    size_t GetSubmeshCount() const { return slots_.size(); }
    SubmeshSlot* GetSubmeshSlot(size_t index);
    const SubmeshSlot* GetSubmeshSlot(size_t index) const;

    void SetMesh(MeshHandle mesh);
    MeshHandle GetMesh() const;
    void SetSubmeshMesh(size_t slot, MeshHandle mesh);

    void SetPipeline(PipelineHandle pipeline);
    PipelineHandle GetPipeline() const;
    PipelineHandle GetResolvedPipeline(size_t slot = 0) const;
    void SetSubmeshPipeline(size_t slot, PipelineHandle pipeline);

    void SetTexture(TextureHandle texture);
    TextureHandle GetTexture() const;
    void SetSubmeshTexture(size_t slot, TextureHandle texture);

    void SetMaterial(std::shared_ptr<Material> material);
    void SetMaterial(const Material& material);
    Material* GetMaterial();
    const Material* GetMaterial() const;
    std::shared_ptr<Material> GetMaterialResource() const;

    void SetSubmeshMaterial(size_t slot, std::shared_ptr<Material> material);
    void SetSubmeshMaterial(size_t slot, const Material& material);
    Material* GetSubmeshMaterial(size_t slot);
    const Material* GetSubmeshMaterial(size_t slot) const;
    std::shared_ptr<Material> GetSubmeshMaterialResource(size_t slot) const;

    void SetLighting(const LightingParams& lighting);
    const LightingParams& GetLighting() const { return lighting_; }

    void SetViewProjection(const Mat4& view_projection,
                           const Vec3& camera_position = Vec3(0.0f),
                           float time = 0.0f);

    void SetSubmeshIndex(uint32_t index);
    uint32_t GetSubmeshIndex() const;
    void SetSubmeshIndex(size_t slot, uint32_t index);

    void SetInstanceBuffer(InstanceBufferHandle buffer,
                           uint32_t instance_count);
    InstanceBufferHandle GetInstanceBuffer() const;
    uint32_t GetInstanceCount() const;
    void ClearInstances();
    void SetSubmeshInstanceBuffer(size_t slot, InstanceBufferHandle buffer,
                                  uint32_t instance_count);
    void ClearSubmeshInstances(size_t slot);

    bool HasRenderableSubmesh() const;
    DrawCall CreateDrawCall(const Transform& transform, LayerMask layer_mask,
                            bool frustum_culling,
                            size_t slot = 0) const;
    void AppendDrawCalls(const Transform& transform, LayerMask layer_mask,
                         bool frustum_culling,
                         std::vector<DrawCall>* draws) const;

private:
    SubmeshSlot& EnsureSubmeshSlot(size_t index);
    const SubmeshSlot& DefaultSlot() const;
    MeshHandle ResolveSlotMesh(const SubmeshSlot& slot) const;

    MeshHandle mesh_ = INVALID_MESH;
    std::vector<SubmeshSlot> slots_;
    LightingParams lighting_;
    FrameParams frame_;
};

}  // namespace leisure
