#pragma once

#include "leisure/core/layer.h"
#include "leisure/core/transform.h"
#include "leisure/render/renderer.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace leisure {
    /**
     * @brief Scene node representing an entity in the scene hierarchy.
     */
    class SceneNode {
    public:
        explicit SceneNode(const std::string& name = "");
        ~SceneNode();

        const std::string& GetName() const { return name_; }
        void SetName(const std::string& name) { name_ = name; }

        Transform& GetTransform() { return transform_; }
        const Transform& GetTransform() const { return transform_; }

        void SetMesh(MeshHandle mesh) { mesh_ = mesh; }
        MeshHandle GetMesh() const { return mesh_; }

        void SetPipeline(PipelineHandle pipeline) { pipeline_ = pipeline; }
        PipelineHandle GetPipeline() const { return pipeline_; }

        void SetTexture(TextureHandle texture);
        TextureHandle GetTexture() const { return texture_; }

        void SetMaterial(const MaterialParameters& material) { material_ = material; }
        MaterialParameters& GetMaterial() { return material_; }
        const MaterialParameters& GetMaterial() const { return material_; }

        void SetLighting(const LightingParams& lighting);
        const LightingParams& GetLighting() const { return lighting_; }

        void SetFrameParams(const FrameParams& frame) { frame_ = frame; }
        const FrameParams& GetFrameParams() const { return frame_; }

        void SetVisible(bool visible) { visible_ = visible; }
        bool IsVisible() const { return visible_; }

        void SetFrustumCullingEnabled(bool enabled) {
            frustum_culling_enabled_ = enabled;
        }
        bool IsFrustumCullingEnabled() const {
            return frustum_culling_enabled_;
        }

        void SetLayer(uint32_t layer) { layer_mask_ = LayerBit(layer); }
        void SetLayerMask(LayerMask layer_mask) { layer_mask_ = layer_mask; }
        LayerMask GetLayerMask() const { return layer_mask_; }

        void SetUpdateCallback(std::function<void(float delta_time)> callback) {
            update_callback_ = std::move(callback);
        }

        void SetSubmeshIndex(uint32_t index) { submesh_index_ = index; }
        uint32_t GetSubmeshIndex() const { return submesh_index_; }

        void SetInstanceBuffer(InstanceBufferHandle buffer,
                               uint32_t instance_count) {
            instance_buffer_ = buffer;
            instance_count_ = instance_count;
        }
        InstanceBufferHandle GetInstanceBuffer() const {
            return instance_buffer_;
        }
        uint32_t GetInstanceCount() const { return instance_count_; }
        void ClearInstances() {
            instance_buffer_ = INVALID_INSTANCE_BUFFER;
            instance_count_ = 1;
        }

        void Update(float delta_time);
        DrawCall CreateDrawCall() const;

        void AddChild(std::shared_ptr<SceneNode> child);
        void RemoveChild(SceneNode* child);
        const std::vector<std::shared_ptr<SceneNode>>& GetChildren() const { return children_; }
        SceneNode* GetParent() const { return parent_; }
        bool IsRoot() const { return parent_ == nullptr; }

    private:
        std::string name_;
        Transform transform_;
        
        // Rendering data
        MeshHandle mesh_ = INVALID_MESH;
        PipelineHandle pipeline_ = INVALID_PIPELINE;
        TextureHandle texture_ = INVALID_TEXTURE;
        MaterialParameters material_;
        LightingParams lighting_;
        FrameParams frame_;
        bool visible_ = true;
        bool frustum_culling_enabled_ = true;
        LayerMask layer_mask_ = kDefaultLayer;
        uint32_t submesh_index_ = 0;
        InstanceBufferHandle instance_buffer_ = INVALID_INSTANCE_BUFFER;
        uint32_t instance_count_ = 1;

        // Update logic
        std::function<void(float delta_time)> update_callback_;
        
        // Hierarchy
        SceneNode* parent_ = nullptr;
        std::vector<std::shared_ptr<SceneNode>> children_;
    };
}
