#pragma once

#include "leisure/core/type_token.h"

namespace leisure {

class SceneNode;

struct ComponentTypeDomain;
using ComponentTypeId = TypeToken;

/**
 * @brief Runtime type identifier for component subclasses.
 *
 * This is intentionally a pointer-based ID: each concrete component type
 * gets a unique static address, so comparisons are fast and no RTTI is used.
 */
template <typename T>
ComponentTypeId GetComponentTypeId() noexcept {
    return GetTypeToken<ComponentTypeDomain, T>();
}

/**
 * @brief Base class for attachable scene-node components.
 */
class Component {
public:
    /** Detaches and destroys the component through its derived type. */
    virtual ~Component() = default;

    /** Returns the runtime type token for this component instance. */
    virtual ComponentTypeId GetComponentTypeId() const noexcept {
        return ::leisure::GetComponentTypeId<Component>();
    }

    /** Returns the non-owning SceneNode this component is attached to. */
    SceneNode* GetNode() { return node_; }
    const SceneNode* GetNode() const { return node_; }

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
    /** Returns whether this component receives enabled lifecycle updates. */
    bool IsEnabled() const { return enabled_; }

protected:
    /** Lifecycle hooks invoked exclusively by the owning SceneNode. */
    virtual void OnAttach(SceneNode&) {}
    virtual void OnDetach(SceneNode&) {}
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

}  // namespace leisure
