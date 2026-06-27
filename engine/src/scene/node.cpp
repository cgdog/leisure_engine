#include "leisure/scene/node.h"

#include <algorithm>

namespace leisure {
    SceneNode::SceneNode(const std::string& name)
        : name_(name) {
    }

    SceneNode::~SceneNode() {
        for (auto& script : scripts_) {
            if (script && script->started_) {
                script->OnDestroy(*this);
                script->started_ = false;
            }
        }
    }

    void SceneNode::SetMaterial(std::shared_ptr<Material> material) {
        material_ = std::move(material);
        material_parameters_ = {};
    }

    void SceneNode::SetMaterial(const Material& material) {
        material_ = std::make_shared<Material>(material);
        material_parameters_ = {};
    }

    PipelineHandle SceneNode::GetResolvedPipeline() const {
        if (material_ && material_->GetPipelineHandle() != INVALID_PIPELINE) {
            return material_->GetPipelineHandle();
        }
        return pipeline_;
    }

    void SceneNode::SetTexture(TextureHandle texture) {
        texture_ = texture;
        material_parameters_.SetTexture("gTexture", texture);
    }

    void SceneNode::SetLighting(const LightingParams& lighting) {
        lighting_ = lighting;
        material_parameters_.SetVector3("lightDir", lighting.light_dir);
        material_parameters_.SetVector3("lightColor", lighting.light_color);
        material_parameters_.SetVector3("ambientColor", lighting.ambient_color);
        material_parameters_.SetVector3("cameraPos", lighting.camera_pos);
        material_parameters_.SetFloat("shininess", lighting.shininess);
        material_parameters_.SetInt("useTexture", lighting.use_texture);
    }

    void SceneNode::SetViewProjection(const Mat4& view_projection,
                                      const Vec3& camera_position,
                                      float time) {
        frame_.view_proj = view_projection;
        frame_.camera_pos = camera_position;
        frame_.time = time;
    }

    SceneScript* SceneNode::AddScript(std::unique_ptr<SceneScript> script) {
        if (!script) {
            return nullptr;
        }

        SceneScript* raw_script = script.get();
        scripts_.push_back(std::move(script));
        return raw_script;
    }

    void SceneNode::Update(float delta_time) {
        transform_.Update();

        for (auto& script : scripts_) {
            if (!script) {
                continue;
            }
            if (!script->started_) {
                script->OnStart(*this);
                script->started_ = true;
            }
        }
        
        if (update_callback_) {
            update_callback_(delta_time);
        }

        for (auto& script : scripts_) {
            if (script) {
                script->OnUpdate(*this, delta_time);
            }
        }

        transform_.Update();
    }

    DrawCall SceneNode::CreateDrawCall() const {
        DrawCall draw_call;
        draw_call.pipeline = GetResolvedPipeline();
        draw_call.mesh = mesh_;
        draw_call.transform = transform_;
        if (material_) {
            draw_call.material = material_->GetParameters();
            draw_call.material.MergeFrom(material_parameters_);
        } else {
            draw_call.material = material_parameters_;
        }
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
