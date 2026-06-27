#pragma once

#include "leisure/core/layer.h"
#include "leisure/core/material.h"
#include "leisure/core/transform.h"
#include "leisure/render/renderer.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <type_traits>
#include <utility>

namespace leisure {
    class SceneNode;

    /**
     * @brief Attach per-node game behavior with a small lifecycle.
     */
    class SceneScript {
    public:
        virtual ~SceneScript() = default;

        virtual void OnStart(SceneNode&) {}
        virtual void OnUpdate(SceneNode&, float) {}
        virtual void OnDestroy(SceneNode&) {}

    private:
        friend class SceneNode;
        bool started_ = false;
    };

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
        PipelineHandle GetResolvedPipeline() const;

        void SetTexture(TextureHandle texture);
        TextureHandle GetTexture() const { return texture_; }

        void SetMaterial(std::shared_ptr<Material> material);
        void SetMaterial(const Material& material);
        Material* GetMaterial() { return material_.get(); }
        const Material* GetMaterial() const { return material_.get(); }
        std::shared_ptr<Material> GetMaterialResource() const {
            return material_;
        }

        void SetLighting(const LightingParams& lighting);
        const LightingParams& GetLighting() const { return lighting_; }

        void SetViewProjection(const Mat4& view_projection,
                               const Vec3& camera_position = Vec3(0.0f),
                               float time = 0.0f);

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

        SceneScript* AddScript(std::unique_ptr<SceneScript> script);

        template <typename T, typename... Args>
        T* AddScript(Args&&... args) {
            static_assert(std::is_base_of_v<SceneScript, T>,
                          "T must derive from SceneScript");
            auto script = std::make_unique<T>(std::forward<Args>(args)...);
            T* raw_script = script.get();
            AddScript(std::move(script));
            return raw_script;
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
        std::shared_ptr<Material> material_;
        MaterialParameters material_parameters_;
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
        std::vector<std::unique_ptr<SceneScript>> scripts_;
        
        // Hierarchy
        SceneNode* parent_ = nullptr;
        std::vector<std::shared_ptr<SceneNode>> children_;
    };
}
