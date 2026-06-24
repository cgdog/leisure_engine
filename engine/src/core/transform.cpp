#include "leisure/core/transform.h"
#include <spdlog/spdlog.h>

namespace leisure {

Transform::Transform() {
    UpdateLocalMatrix();
    world_matrix_ = local_matrix_;
}

Transform::~Transform() {
    // Remove from parent if exists
    if (parent_) {
        parent_->RemoveChild(this);
    }
}

void Transform::SetPosition(const glm::vec3& position) {
    local_position_ = position;
    MarkDirty();
}

void Transform::SetRotation(const glm::vec3& rotation) {
    local_rotation_ = rotation;
    const glm::quat rot_x =
        glm::angleAxis(rotation.x, glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::quat rot_y =
        glm::angleAxis(rotation.y, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::quat rot_z =
        glm::angleAxis(rotation.z, glm::vec3(0.0f, 0.0f, 1.0f));
    local_rotation_quat_ = glm::normalize(rot_z * rot_y * rot_x);
    MarkDirty();
}

void Transform::SetRotation(const glm::quat& rotation) {
    local_rotation_quat_ = glm::normalize(rotation);
    local_rotation_ = glm::eulerAngles(local_rotation_quat_);
    MarkDirty();
}

void Transform::SetScale(const glm::vec3& scale) {
    local_scale_ = scale;
    MarkDirty();
}

void Transform::SetParent(Transform* parent) {
    // Remove from old parent
    if (parent_) {
        parent_->RemoveChild(this);
    }
    
    // Set new parent
    parent_ = parent;
    if (parent_) {
        parent_->AddChild(std::shared_ptr<Transform>(this, [](Transform*) {}));
    }
    
    MarkDirty();
}

void Transform::AddChild(std::shared_ptr<Transform> child) {
    children_.push_back(child);
    child->parent_ = this;
    child->MarkDirty();
}

void Transform::RemoveChild(Transform* child) {
    auto it = std::remove_if(children_.begin(), children_.end(),
                            [child](const std::shared_ptr<Transform>& c) {
                                return c.get() == child;
                            });
    children_.erase(it, children_.end());
}

glm::vec3 Transform::GetWorldPosition() const {
    return glm::vec3(world_matrix_[3]);
}

glm::quat Transform::GetWorldRotation() const {
    // Extract rotation from world matrix
    glm::mat3 rotation_matrix(world_matrix_);
    return glm::quat_cast(rotation_matrix);
}

glm::vec3 Transform::GetWorldScale() const {
    // Extract scale from world matrix
    glm::vec3 scale(
        glm::length(glm::vec3(world_matrix_[0])),
        glm::length(glm::vec3(world_matrix_[1])),
        glm::length(glm::vec3(world_matrix_[2]))
    );
    return scale;
}

void Transform::Update() {
    if (dirty_) {
        UpdateLocalMatrix();
        UpdateWorldMatrix();
        
        // Update all children
        for (auto& child : children_) {
            child->Update();
        }
        
        dirty_ = false;
    }
}

void Transform::UpdateLocalMatrix() {
    // Create translation matrix
    glm::mat4 translation = glm::translate(glm::mat4(1.0f), local_position_);
    
    glm::mat4 rotation_matrix = glm::mat4_cast(local_rotation_quat_);
    
    // Create scale matrix
    glm::mat4 scale = glm::scale(glm::mat4(1.0f), local_scale_);
    
    // Combine: T * R * S
    local_matrix_ = translation * rotation_matrix * scale;
}

void Transform::UpdateWorldMatrix() {
    if (parent_) {
        world_matrix_ = parent_->GetWorldMatrix() * local_matrix_;
    } else {
        world_matrix_ = local_matrix_;
    }
}

void Transform::MarkDirty() {
    dirty_ = true;
    
    // Mark all children as dirty too
    for (auto& child : children_) {
        child->MarkDirty();
    }
}

} // namespace leisure
