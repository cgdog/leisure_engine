#include "leisure/scene/node.h"

#include "leisure/scene/mesh_renderer.h"
#include "leisure/scene/camera_component.h"
#include "leisure/scene/light_component.h"
#include "leisure/scene/scene.h"

#include <algorithm>

namespace leisure {
    SceneNode::SceneNode(const std::string& name)
        : name_(name) {
    }

    SceneNode::~SceneNode() {
        for (auto& script : scripts_) {
            if (script && script->started_) {
                if (script->enabled_) {
                    script->OnDisable(*this);
                }
                script->OnDestroy(*this);
                script->started_ = false;
                script->node_ = nullptr;
            }
        }
        for (auto& component : components_) {
            if (!component) {
                continue;
            }
            if (component->started_) {
                if (component->enabled_) {
                    component->OnDisable(*this);
                }
                component->OnDestroy(*this);
                component->started_ = false;
            }
            component->OnDetach(*this);
            component->node_ = nullptr;
        }
    }

    void SceneNode::SetMesh(MeshHandle mesh) {
        GetOrCreateMeshRenderer().SetMesh(mesh);
    }

    MeshHandle SceneNode::GetMesh() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetMesh() : INVALID_MESH;
    }

    void SceneNode::SetMaterialHandle(MaterialHandle material) {
        GetOrCreateMeshRenderer().SetMaterialHandle(material);
    }

    MaterialHandle SceneNode::GetMaterialHandle() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetMaterialHandle() : INVALID_MATERIAL;
    }

    void SceneNode::SetTexture(TextureHandle texture) {
        GetOrCreateMeshRenderer().SetTexture(texture);
    }

    TextureHandle SceneNode::GetTexture() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetTexture() : INVALID_TEXTURE;
    }

    MaterialParameters* SceneNode::GetMaterialOverrides() {
        MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetSubmeshMaterialOverrides(0) : nullptr;
    }

    const MaterialParameters* SceneNode::GetMaterialOverrides() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetSubmeshMaterialOverrides(0) : nullptr;
    }

    void SceneNode::SetLighting(const LightingParams& lighting) {
        GetOrCreateMeshRenderer().SetLighting(lighting);
    }

    const LightingParams& SceneNode::GetLighting() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        static const LightingParams kDefaultLighting;
        return renderer ? renderer->GetLighting() : kDefaultLighting;
    }

    void SceneNode::SetViewProjection(const Mat4& view_projection,
                                      const Vec3& camera_position,
                                      float time) {
        GetOrCreateMeshRenderer().SetViewProjection(
            view_projection, camera_position, time);
    }

    // TODO: 这个 函数是不是可以去掉？
    Component* SceneNode::AddComponent(std::unique_ptr<Component> component) {
        if (!component) {
            return nullptr;
        }

        Component* raw_component = component.get();
        ComponentTypeId type_id = raw_component->GetComponentTypeId();
        for (const auto& existing_component : components_) {
            if (existing_component &&
                existing_component->GetComponentTypeId() == type_id) {
                return static_cast<Component*>(existing_component.get());
            }
        }

        if (type_id == GetComponentTypeId<CameraComponent>()) {
            camera_component_ = static_cast<CameraComponent*>(raw_component);
        } else if (type_id == GetComponentTypeId<LightComponent>()) {
            light_component_ = static_cast<LightComponent*>(raw_component);
        } else if (type_id == GetComponentTypeId<MeshRenderer>()) {
            mesh_renderer_ = static_cast<MeshRenderer*>(raw_component);
        }
        raw_component->node_ = this;
        components_.push_back(std::move(component));
        raw_component->OnAttach(*this);
        return raw_component;
    }

    MeshRenderer* SceneNode::GetMeshRenderer() {
        if (mesh_renderer_) {
            return mesh_renderer_;
        }
        for (const auto& comp : components_) {
            if (comp && comp->GetComponentTypeId() == GetComponentTypeId<MeshRenderer>()) {
                mesh_renderer_ = static_cast<MeshRenderer*>(comp.get());
                return mesh_renderer_;
            }
        }
        return nullptr;
    }

    const MeshRenderer* SceneNode::GetMeshRenderer() const {
        if (mesh_renderer_) {
            return mesh_renderer_;
        }
        for (const auto& comp : components_) {
            if (comp && comp->GetComponentTypeId() == GetComponentTypeId<MeshRenderer>()) {
                return static_cast<const MeshRenderer*>(comp.get());
            }
        }
        return nullptr;
    }

    SceneScript* SceneNode::AddScript(std::unique_ptr<SceneScript> script) {
        if (!script) {
            return nullptr;
        }

        SceneScript* raw_script = script.get();
        raw_script->node_ = this;
        scripts_.push_back(std::move(script));
        return raw_script;
    }

    void SceneNode::Update(float delta_time) {
        transform_.Update();

        for (auto& component : components_) {
            if (!component || !component->IsEnabled()) {
                continue;
            }
            if (!component->started_) {
                // TODO: 组件的 OnStart 有啥用？
                component->OnStart(*this);
                component->started_ = true;
                // TODO: 应该在 OnStart 之后调用 OnEnable 吗？还是应该在 OnStart 之前调用 OnEnable？
                if (component->enabled_) {
                    component->OnEnable(*this);
                }
            }
        }

        for (auto& script : scripts_) {
            if (!script || !script->IsEnabled()) {
                continue;
            }
            if (!script->started_) {
                script->OnStart(*this);
                script->started_ = true;
                // TODO: 应该在 OnStart 之后调用 OnEnable 吗？还是应该在 OnStart 之前调用 OnEnable？
                if (script->enabled_) {
                    script->OnEnable(*this);
                }
            }
        }
        
        if (update_callback_) {
            update_callback_(delta_time);
        }

        for (auto& component : components_) {
            if (component && component->IsEnabled()) {
                component->OnUpdate(*this, delta_time);
            }
        }

        for (auto& script : scripts_) {
            if (script && script->IsEnabled()) {
                script->OnUpdate(*this, delta_time);
            }
        }

        transform_.Update();
    }

    DrawCall SceneNode::CreateDrawCall() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        if (!renderer) {
            return {};
        }
        return renderer->CreateDrawCall(
            transform_, layer_mask_, frustum_culling_enabled_);
    }

    void SceneNode::AppendDrawCalls(std::vector<DrawCall>* draws) const {
        const MeshRenderer* renderer = GetMeshRenderer();
        if (!renderer) {
            return;
        }
        renderer->AppendDrawCalls(
            transform_, layer_mask_, frustum_culling_enabled_, draws);
    }

    void SceneNode::SetSubmeshIndex(uint32_t index) {
        GetOrCreateMeshRenderer().SetSubmeshIndex(index);
    }

    uint32_t SceneNode::GetSubmeshIndex() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetSubmeshIndex() : 0;
    }

    void SceneNode::SetInstanceBuffer(InstanceBufferHandle buffer,
                                      uint32_t instance_count) {
        GetOrCreateMeshRenderer().SetInstanceBuffer(buffer, instance_count);
    }

    InstanceBufferHandle SceneNode::GetInstanceBuffer() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetInstanceBuffer() : INVALID_INSTANCE_BUFFER;
    }

    uint32_t SceneNode::GetInstanceCount() const {
        const MeshRenderer* renderer = GetMeshRenderer();
        return renderer ? renderer->GetInstanceCount() : 1;
    }

    void SceneNode::ClearInstances() {
        if (MeshRenderer* renderer = GetMeshRenderer()) {
            renderer->ClearInstances();
        }
    }

    void SceneNode::AddChild(SceneNode* child) {
        if (!child) {
            return;
        }
        if (child == this) {
            return;
        }
        // TODO: 这里是为了防止节点循环？性能会有问题吗？有没有优化方法？
        for (SceneNode* current = this; current; current = current->parent_) {
            if (current == child) {
                return;
            }
        }
        if (scene_ && child->scene_ && child->scene_ != scene_) {
            return;
        }
        if (scene_ && !child->scene_) {
            return;
        }
        if (!scene_ && child->scene_) {
            return;
        }

        if (child->parent_ == this) {
            const auto existing = std::find(
                children_.begin(), children_.end(), child);
            if (existing != children_.end()) {
                return;
            }
        }

        if (child->parent_) {
            child->parent_->DetachChild(child);
        } else if (child->scene_) {
            child->scene_->DetachRootNode(child);
        }

        child->parent_ = this;
        child->transform_.SetParent(&transform_);
        child->scene_ = scene_;
        children_.push_back(child);
    }

    void SceneNode::RemoveChild(SceneNode* child) {
        if (!child) {
            return;
        }

        DetachChild(child);
    }

    SceneNode* SceneNode::DetachChild(SceneNode* child) {
        if (!child) {
            return nullptr;
        }

        auto it = std::find(children_.begin(), children_.end(), child);

        if (it == children_.end()) {
            return nullptr;
        }

        SceneNode* detached = *it;
        detached->parent_ = nullptr;
        detached->transform_.SetParent(nullptr);
        children_.erase(it);
        return detached;
    }

    MeshRenderer& SceneNode::GetOrCreateMeshRenderer() {
        return *AddComponent<MeshRenderer>();
    }
}
