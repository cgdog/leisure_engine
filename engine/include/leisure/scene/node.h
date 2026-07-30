#pragma once

#include "leisure/core/layer.h"
#include "leisure/core/transform.h"
#include "leisure/render/material.h"
#include "leisure/render/renderer.h"
#include "leisure/scene/component.h"
#include "leisure/scene/scene_node_handle.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <type_traits>
#include <utility>

namespace leisure {
    class Scene;
    class SceneNode;
    class CameraComponent;
    class LightComponent;
    class MeshRenderer;

    /**
     * @brief Attach per-node game behavior with a small lifecycle.
     */
    class SceneScript {
    public:
        /** Allows destruction through a SceneScript pointer. */
        virtual ~SceneScript() = default;

        /** Enables/disables updates and dispatches lifecycle callbacks. */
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

        /** Lifecycle hooks invoked by the owning SceneNode. */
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
        /** Per-frame callback signature. */
        using Callback = std::function<void(SceneNode&, float delta_time)>;

        /** Creates a script forwarding OnUpdate to callback. */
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
        /** Creates a detached node with the requested diagnostic name. */
        explicit SceneNode(const std::string& name = "");
        /** Destroys components, scripts, and remaining hierarchy links. */
        ~SceneNode();

        /** Gets/sets the diagnostic node name. */
        const std::string& GetName() const { return name_; }
        void SetName(const std::string& name) { name_ = name; }

        /** Returns local/world transform state. */
        Transform& GetTransform() { return transform_; }
        const Transform& GetTransform() const { return transform_; }

        /** Configures default MeshRenderer mesh, texture, and material. */
        void SetMesh(MeshHandle mesh);
        MeshHandle GetMesh() const;

        void SetTexture(TextureHandle texture);
        TextureHandle GetTexture() const;

        void SetMaterialHandle(MaterialHandle material);
        MaterialHandle GetMaterialHandle() const;
        MaterialParameters* GetMaterialOverrides();
        const MaterialParameters* GetMaterialOverrides() const;

        /** Configures legacy per-draw lighting and camera parameters. */
        void SetLighting(const LightingParams& lighting);
        const LightingParams& GetLighting() const;

        void SetViewProjection(const Mat4& view_projection,
                               const Vec3& camera_position = Vec3(0.0f),
                               float time = 0.0f);

        /** Controls and queries node visibility. */
        void SetVisible(bool visible) { visible_ = visible; }
        bool IsVisible() const { return visible_; }

        /** Controls per-node frustum culling. */
        void SetFrustumCullingEnabled(bool enabled) {
            frustum_culling_enabled_ = enabled;
        }
        bool IsFrustumCullingEnabled() const {
            return frustum_culling_enabled_;
        }

        /** Assigns a single layer or complete layer mask. */
        void SetLayer(uint32_t layer) { layer_mask_ = LayerBit(layer); }
        void SetLayerMask(LayerMask layer_mask) { layer_mask_ = layer_mask; }
        LayerMask GetLayerMask() const { return layer_mask_; }

        /** Sets a local-space sphere used by CPU scene picking. */
        void SetPickingBounds(const BoundingSphere& bounds) {
            picking_bounds_ = bounds;
        }
        const BoundingSphere& GetPickingBounds() const { return picking_bounds_; }

        /** Sets the legacy per-frame node callback. */
        void SetUpdateCallback(std::function<void(float delta_time)> callback) {
            update_callback_ = std::move(callback);
        }

        /** Attaches an owned component, or returns nullptr on invalid input. */
        Component* AddComponent(std::unique_ptr<Component> component);

        template <typename T>
        T* AddComponent(std::unique_ptr<T> component) {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            if (!component) {
                return nullptr;
            }
            if (auto* existing = GetComponent<T>()) {
                return existing;
            }
            T* raw_component = component.get();
            // Cache built-in component pointers at compile time when possible.
            if constexpr (std::is_base_of_v<CameraComponent, T>) {
                camera_component_ = raw_component;
            } else if constexpr (std::is_base_of_v<LightComponent, T>) {
                light_component_ = raw_component;
            } else if constexpr (std::is_base_of_v<MeshRenderer, T>) {
                mesh_renderer_ = raw_component;
            }
            raw_component->node_ = this;
            components_.push_back(std::move(component));
            raw_component->OnAttach(*this);
            return raw_component;
        }

        template <typename T, typename... Args>
        T* AddComponent(Args&&... args) {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            if (auto* existing = GetComponent<T>()) {
                return existing;
            }
            auto component = std::make_unique<T>(std::forward<Args>(args)...);
            return AddComponent(std::move(component));
        }

        template <typename T>
        T* GetComponent() {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            ComponentTypeId desired_type = GetComponentTypeId<T>();
            for (auto& component : components_) {
                if (component->GetComponentTypeId() == desired_type) {
                    return static_cast<T*>(component.get());
                }
            }
            return nullptr;
        }

        template <typename T>
        const T* GetComponent() const {
            static_assert(std::is_base_of_v<Component, T>,
                          "T must derive from Component");
            ComponentTypeId desired_type = GetComponentTypeId<T>();
            for (const auto& component : components_) {
                if (component->GetComponentTypeId() == desired_type) {
                    return static_cast<const T*>(component.get());
                }
            }
            return nullptr;
        }

        /** Returns the attached MeshRenderer, or nullptr. */
        MeshRenderer* GetMeshRenderer();
        const MeshRenderer* GetMeshRenderer() const;

        /** Attaches an owned SceneScript. */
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

        /** Configures default submesh and instancing state. */
        void SetSubmeshIndex(uint32_t index);
        uint32_t GetSubmeshIndex() const;

        void SetInstanceBuffer(InstanceBufferHandle buffer,
                               uint32_t instance_count);
        InstanceBufferHandle GetInstanceBuffer() const;
        uint32_t GetInstanceCount() const;
        void ClearInstances();

        /** Updates transform, component, script, and legacy callback state. */
        void Update(float delta_time);
        /** Creates/appends draw calls for attached renderable components. */
        DrawCall CreateDrawCall() const;
        void AppendDrawCalls(std::vector<DrawCall>* draws) const;

        /** Reparents, removes, or detaches a child node. */
        void AddChild(SceneNode* child);
        void RemoveChild(SceneNode* child);
        SceneNode* DetachChild(SceneNode* child);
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
        /** Returns hierarchy, owner Scene, and stable handle information. */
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
        BoundingSphere picking_bounds_{};

        // Update logic
        std::function<void(float delta_time)> update_callback_;
        std::vector<std::unique_ptr<Component>> components_;
        // Built-in render components are queried on every frame extraction.
        // Cache their stable object addresses instead of repeating RTTI scans.
        CameraComponent* camera_component_ = nullptr;
        LightComponent* light_component_ = nullptr;
        MeshRenderer* mesh_renderer_ = nullptr;
        std::vector<std::unique_ptr<SceneScript>> scripts_;
        
        // Hierarchy
        friend class Scene;
        Scene* scene_ = nullptr;
        SceneNodeHandle handle_;
        SceneNode* parent_ = nullptr;
        std::vector<SceneNode*> children_;
    };
}
