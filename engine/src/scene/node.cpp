#include "leisure/scene/node.h"

namespace leisure {
    SceneNode::SceneNode(const std::string& name)
        : name_(name) {
    }

    SceneNode::~SceneNode() {
        // Children are automatically destroyed via shared_ptr
    }

    void SceneNode::Update(float delta_time) {
        // Automatically update transform matrix
        transform_.Update();
        
        // Call custom update callback if set
        if (update_callback_) {
            update_callback_(delta_time);
        }
    }

    DrawCall SceneNode::CreateDrawCall() const {
        DrawCall draw_call;
        draw_call.pipeline = pipeline_;
        draw_call.mesh = mesh_;
        draw_call.transform = transform_;
        draw_call.material = material_;
        return draw_call;
    }

    void SceneNode::AddChild(std::shared_ptr<SceneNode> child) {
        if (!child) {
            return;
        }
        
        // Remove from old parent if exists
        if (child->parent_) {
            child->parent_->RemoveChild(child.get());
        }
        
        // Set new parent
        child->parent_ = this;
        children_.push_back(std::move(child));
    }

    void SceneNode::RemoveChild(SceneNode* child) {
        if (!child) {
            return;
        }
        
        auto it = std::find_if(children_.begin(), children_.end(),
            [child](const std::shared_ptr<SceneNode>& node) {
                return node.get() == child;
            });
        
        if (it != children_.end()) {
            (*it)->parent_ = nullptr;
            children_.erase(it);
        }
    }
}
