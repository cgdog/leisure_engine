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

}
