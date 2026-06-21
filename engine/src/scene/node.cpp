#include "leisure/scene/node.h"

namespace leisure {
    SceneNode::SceneNode(const std::string& name)
        : name_(name) {
    }

    SceneNode::~SceneNode() {
    }

    void SceneNode::Update(float delta_time) {
        transform_.Update();
        
        if (update_callback_) {
            update_callback_(delta_time);
        }
    }

    DrawCall SceneNode::CreateDrawCall() const {
        DrawCall draw_call;
        draw_call.pipeline = pipeline_;
        draw_call.mesh = mesh_;
        draw_call.transform = transform_;
        draw_call.texture = texture_;
        draw_call.lighting = lighting_;
        draw_call.pbr_lighting = pbr_lighting_;
        draw_call.pbr_material = pbr_material_;
        draw_call.frame = frame_;
        draw_call.submesh_index = submesh_index_;
        draw_call.ibl_irradiance = ibl_irradiance_;
        draw_call.ibl_prefiltered = ibl_prefiltered_;
        draw_call.ibl_brdf_lut = ibl_brdf_lut_;
        return draw_call;
    }

    void SceneNode::AddChild(std::shared_ptr<SceneNode> child) {
        if (!child) {
            return;
        }
        
        if (child->parent_) {
            child->parent_->RemoveChild(child.get());
        }
        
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
