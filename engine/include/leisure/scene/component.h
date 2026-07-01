#pragma once

namespace leisure {

class SceneNode;

/**
 * @brief Base class for attachable scene-node components.
 */
class Component {
public:
    virtual ~Component() = default;

    SceneNode* GetNode() { return node_; }
    const SceneNode* GetNode() const { return node_; }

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

protected:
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
