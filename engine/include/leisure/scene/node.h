#pragma once

#include "leisure/core/layer.h"
#include "leisure/core/material.h"
#include "leisure/core/transform.h"
#include "leisure/render/renderer.h"
#include "leisure/scene/component.h"
#include "leisure/scene/scene_node_handle.h"
#include <string>
#include <vector>
#include <memory>
#include <span>
#include <functional>
#include <type_traits>
#include <utility>

namespace leisure {
    class Scene;
    class SceneNode;
    class MeshRenderer;

    /**
     * @brief Attach per-node game behavior with a small lifecycle.
     */
    class SceneScript {
    public:
        virtual ~SceneScript() = default;

        void SetEnabled(bool enabled) {
            if (enabled_ == enabled) {
                return;
            }
            enabled_ = enabled;
            if (!started_ || !node_) {
                return;
            }
            if (enabled_) {
                OnEnable(*node_);
            } else {
                OnDisable(*node_);
            }
        }
        bool IsEnabled() const { return enabled_; }

        virtual void OnStart(SceneNode&) {}
        virtual void OnEnable(SceneNode&) {}
        virtual void OnDisable(SceneNode&) {}
        virtual void OnUpdate(SceneNode&, float) {}
        virtual void OnDestroy(SceneNode&) {}

    private:
        friend class SceneNode;
        SceneNode* node_ = nullptr;
        bool enabled_ = true;
        bool started_ = false;
    };

    /**
     * @brief Small adapter for examples and simple gameplay controllers.
     */
    class SceneUpdateScript final : public SceneScript {
    public:
        using Callback = std::function<void(SceneNode&, float delta_time)>;

        explicit SceneUpdateScript(Callback callback)
            : callback_(std::move(callback)) {}

        void OnUpdate(SceneNode& node, float delta_time) override {
            if (callback_) {
                callback_(node, delta_time);
            }
        }

    private:
        Callback callback_;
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

        void SetMesh(MeshHandle mesh);
        MeshHandle GetMesh() const;

        void SetPipeline(PipelineHandle pipeline);
        PipelineHandle GetPipeline() const;
        PipelineHandle GetResolvedPipeline() const;

        void SetTexture(TextureHandle texture);
        TextureHandle GetTexture() const;

        void SetMaterial(Material material);
        Material* GetMaterial();
        const Material* GetMaterial() const;

        void SetLighting(const LightingParams& lighting);
        const LightingParams& GetLighting() const;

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

        Component* AddComponent(std::unique_ptr<Component> component);

        template <typename T, typename... Args>
        T* AddComponent(Args&&... args) {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            if (auto* existing = GetComponent<T>()) {
                return existing;
            }
            auto component = std::make_unique<T>(std::forward<Args>(args)...);
            T* raw_component = component.get();
            AddComponent(std::move(component));
            return raw_component;
        }

        template <typename T>
        T* GetComponent() {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            for (auto& component : components_) {
                if (auto* typed = dynamic_cast<T*>(component.get())) {
                    return typed;
                }
            }
            return nullptr;
        }

        template <typename T>
        const T* GetComponent() const {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            for (const auto& component : components_) {
                if (auto* typed = dynamic_cast<const T*>(component.get())) {
                    return typed;
                }
            }
            return nullptr;
        }

        MeshRenderer* GetMeshRenderer();
        const MeshRenderer* GetMeshRenderer() const;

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

        void SetSubmeshIndex(uint32_t index);
        uint32_t GetSubmeshIndex() const;

        void SetInstanceBuffer(InstanceBufferHandle buffer,
                               uint32_t instance_count);
        InstanceBufferHandle GetInstanceBuffer() const;
        uint32_t GetInstanceCount() const;
        void ClearInstances();

        void Update(float delta_time);
        DrawCall CreateDrawCall() const;
        void AppendDrawCalls(std::vector<DrawCall>* draws) const;

        void AddChild(SceneNode* child);
        void RemoveChild(SceneNode* child);
        SceneNode* DetachChild(SceneNode* child);
        std::span<SceneNode* const> GetChildren() const {
            return std::span<SceneNode* const>(
                children_.data(), children_.size());
        }
        template <typename Visitor>
        void ForEachChild(Visitor&& visitor) {
            for (SceneNode* child : children_) {
                if (child) {
                    visitor(*child);
                }
            }
        }

        template <typename Visitor>
        void ForEachChild(Visitor&& visitor) const {
            for (const SceneNode* child : children_) {
                if (child) {
                    visitor(*child);
                }
            }
        }
        SceneNode* GetParent() const { return parent_; }
        Scene* GetScene() const { return scene_; }
        SceneNodeHandle GetHandle() const { return handle_; }
        bool IsRoot() const { return parent_ == nullptr; }

    private:
        MeshRenderer& GetOrCreateMeshRenderer();

        std::string name_;
        Transform transform_;
        bool visible_ = true;
        bool frustum_culling_enabled_ = true;
        LayerMask layer_mask_ = kDefaultLayer;

        // Update logic
        std::function<void(float delta_time)> update_callback_;
        std::vector<std::unique_ptr<Component>> components_;
        std::vector<std::unique_ptr<SceneScript>> scripts_;
        
        // Hierarchy
        friend class Scene;
        Scene* scene_ = nullptr;
        SceneNodeHandle handle_;
        SceneNode* parent_ = nullptr;
        std::vector<SceneNode*> children_;
    };
}
