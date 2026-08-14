#pragma once

#include <cstddef>
#include <vector>

#include "leisure/render/frame_data.h"
#include "leisure/render/material.h"
#include "leisure/scene/component.h"

namespace leisure {

/**
 * @brief Renderable component containing mesh/material draw slots.
 *
 * One component references one mesh. Each slot selects a submesh and owns the
 * material state for that submesh; all slots share the owning node transform.
 */
class MeshRenderer : public Component {
public:
    ComponentTypeId GetComponentTypeId() const noexcept override {
        return ::leisure::GetComponentTypeId<MeshRenderer>();
    }

    /** One independently configurable mesh/material draw slot. */
    struct SubmeshSlot {
        /** Stable material resource plus sparse slot-specific overrides. */
        MaterialHandle material_handle = INVALID_MATERIAL;
        MaterialParameters material_parameters;
        /** Mesh submesh and optional instancing state. */
        uint32_t submesh_index = 0;
        InstanceBufferHandle instance_buffer = INVALID_INSTANCE_BUFFER;
        uint32_t instance_count = 1;
        /** Whether this slot contributes a draw. */
        bool visible = true;
        /** Whether this slot contributes to shadow depth passes. */
        bool casts_shadow = true;
    };

    /** Creates a renderer with one default submesh slot. */
    MeshRenderer();

    /** Resizes and queries the submesh slot collection. */
    void SetSubmeshCount(size_t count);
    size_t GetSubmeshCount() const { return slots_.size(); }
    SubmeshSlot* GetSubmeshSlot(size_t index);
    const SubmeshSlot* GetSubmeshSlot(size_t index) const;

    /** Sets or returns the mesh shared by every submesh slot. */
    void SetMesh(MeshHandle mesh);
    MeshHandle GetMesh() const { return mesh_; }

    /** Sets/gets default and per-slot material resources. */
    void SetMaterialHandle(MaterialHandle material);
    MaterialHandle GetMaterialHandle() const;
    void SetSubmeshMaterialHandle(size_t slot, MaterialHandle material);
    /** Returns sparse per-draw overrides layered over the material resource. */
    MaterialParameters* GetSubmeshMaterialOverrides(size_t slot);
    const MaterialParameters* GetSubmeshMaterialOverrides(size_t slot) const;

    void SetSubmeshIndex(uint32_t index);
    uint32_t GetSubmeshIndex() const;
    void SetSubmeshIndex(size_t slot, uint32_t index);

    /** Enables or disables shadow casting for the default or selected slot. */
    void SetCastsShadow(bool casts_shadow);
    bool GetCastsShadow() const;
    void SetSubmeshCastsShadow(size_t slot, bool casts_shadow);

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

    /** Controls frustum culling for every draw extracted from this component. */
    void SetFrustumCullingEnabled(bool enabled) {
        frustum_culling_enabled_ = enabled;
    }
    bool IsFrustumCullingEnabled() const {
        return frustum_culling_enabled_;
    }

private:
    SubmeshSlot& EnsureSubmeshSlot(size_t index);
    const SubmeshSlot& DefaultSlot() const;

    MeshHandle mesh_ = INVALID_MESH;
    std::vector<SubmeshSlot> slots_;
    bool frustum_culling_enabled_ = true;
};

}  // namespace leisure
