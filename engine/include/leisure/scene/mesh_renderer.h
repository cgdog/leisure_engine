#pragma once

#include <cstddef>
#include <optional>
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
    /** One independently configurable mesh/material draw slot. */
    struct SubmeshSlot {
        /** Geometry, pipeline, and legacy texture handles. */
        MeshHandle mesh = INVALID_MESH;
        PipelineHandle pipeline = INVALID_PIPELINE;
        TextureHandle texture = INVALID_TEXTURE;
        /** Optional full material plus slot-specific overrides. */
        std::optional<Material> material;
        MaterialParameters material_parameters;
        /** Mesh submesh and optional instancing state. */
        uint32_t submesh_index = 0;
        InstanceBufferHandle instance_buffer = INVALID_INSTANCE_BUFFER;
        uint32_t instance_count = 1;
        /** Whether this slot contributes a draw. */
        bool visible = true;
    };

    /** Creates a renderer with one default submesh slot. */
    MeshRenderer();

    /** Resizes and queries the submesh slot collection. */
    void SetSubmeshCount(size_t count);
    size_t GetSubmeshCount() const { return slots_.size(); }
    SubmeshSlot* GetSubmeshSlot(size_t index);
    const SubmeshSlot* GetSubmeshSlot(size_t index) const;

    /** Sets/gets default geometry and per-slot geometry. */
    void SetMesh(MeshHandle mesh);
    MeshHandle GetMesh() const;
    void SetSubmeshMesh(size_t slot, MeshHandle mesh);

    /** Sets/gets default, resolved, and per-slot pipelines. */
    void SetPipeline(PipelineHandle pipeline);
    PipelineHandle GetPipeline() const;
    PipelineHandle GetResolvedPipeline(size_t slot = 0) const;
    void SetSubmeshPipeline(size_t slot, PipelineHandle pipeline);

    /** Sets/gets legacy default and per-slot textures. */
    void SetTexture(TextureHandle texture);
    TextureHandle GetTexture() const;
    void SetSubmeshTexture(size_t slot, TextureHandle texture);

    /** Sets/gets default and per-slot material resources. */
    void SetMaterial(Material material);
    Material* GetMaterial();
    const Material* GetMaterial() const;

    void SetSubmeshMaterial(size_t slot, Material material);
    Material* GetSubmeshMaterial(size_t slot);
    const Material* GetSubmeshMaterial(size_t slot) const;

    /** Sets legacy per-draw lighting parameters. */
    void SetLighting(const LightingParams& lighting);
    const LightingParams& GetLighting() const { return lighting_; }

    /** Sets legacy frame camera parameters stored on generated draws. */
    void SetViewProjection(const Mat4& view_projection,
                           const Vec3& camera_position = Vec3(0.0f),
                           float time = 0.0f);

    void SetSubmeshIndex(uint32_t index);
    uint32_t GetSubmeshIndex() const;
    void SetSubmeshIndex(size_t slot, uint32_t index);

    /** Configures or clears default and per-slot instanced drawing. */
    void SetInstanceBuffer(InstanceBufferHandle buffer,
                           uint32_t instance_count);
    InstanceBufferHandle GetInstanceBuffer() const;
    uint32_t GetInstanceCount() const;
    void ClearInstances();
    void SetSubmeshInstanceBuffer(size_t slot, InstanceBufferHandle buffer,
                                  uint32_t instance_count);
    void ClearSubmeshInstances(size_t slot);

    /** Returns whether at least one visible slot has valid draw resources. */
    bool HasRenderableSubmesh() const;
    /** Builds one draw or appends every renderable slot. */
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
