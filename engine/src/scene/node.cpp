#include "leisure/scene/node.h"

namespace leisure {
    SceneNode::SceneNode(const std::string& name)
        : name_(name) {
    }

    SceneNode::~SceneNode() {
    }

    void SceneNode::SetTexture(TextureHandle texture) {
        texture_ = texture;
        material_.SetTexture("gTexture", texture);
    }

    void SceneNode::SetLighting(const LightingParams& lighting) {
        lighting_ = lighting;
        material_.SetVector3("lightDir", lighting.light_dir);
        material_.SetVector3("lightColor", lighting.light_color);
        material_.SetVector3("ambientColor", lighting.ambient_color);
        material_.SetVector3("cameraPos", lighting.camera_pos);
        material_.SetFloat("shininess", lighting.shininess);
        material_.SetInt("useTexture", lighting.use_texture);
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
        draw_call.material = material_;
        draw_call.frame = frame_;
        draw_call.layer_mask = layer_mask_;
        draw_call.frustum_culling = frustum_culling_enabled_;
        draw_call.submesh_index = submesh_index_;
        draw_call.instance_buffer = instance_buffer_;
        draw_call.instance_count = instance_count_;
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
