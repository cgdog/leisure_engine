#include "leisure/core/transform.h"
#include <leisure/core/logger.h>

#include <algorithm>
#include <cmath>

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
    for (Transform* child : children_) {
        if (child && child->parent_ == this) {
            child->parent_ = nullptr;
            child->MarkDirty();
        }
    }
    children_.clear();
}

void Transform::SetPosition(const Vec3& position) {
    local_position_ = position;
    MarkDirty();
}

void Transform::SetRotation(const Vec3& rotation) {
    local_rotation_ = rotation;
    const Quat rot_x =
        AngleAxis(rotation.x, Vec3(1.0f, 0.0f, 0.0f));
    const Quat rot_y =
        AngleAxis(rotation.y, Vec3(0.0f, 1.0f, 0.0f));
    const Quat rot_z =
        AngleAxis(rotation.z, Vec3(0.0f, 0.0f, 1.0f));
    local_rotation_quat_ = Normalize(rot_z * rot_y * rot_x);
    MarkDirty();
}

void Transform::SetRotation(const Quat& rotation) {
    local_rotation_quat_ = Normalize(rotation);
    local_rotation_ = EulerAngles(local_rotation_quat_);
    MarkDirty();
}

void Transform::SetScale(const Vec3& scale) {
    local_scale_ = scale;
    MarkDirty();
}

bool Transform::SetLocalMatrix(const Mat4& matrix) {
    Vec3 scale(
        Length(Vec3(matrix[0])),
        Length(Vec3(matrix[1])),
        Length(Vec3(matrix[2])));
    if (!std::isfinite(scale.x) || !std::isfinite(scale.y) ||
        !std::isfinite(scale.z) || scale.x <= 0.000001f ||
        scale.y <= 0.000001f || scale.z <= 0.000001f) {
        return false;
    }
    Mat3 rotation_matrix;
    rotation_matrix[0] = Vec3(matrix[0]) / scale.x;
    rotation_matrix[1] = Vec3(matrix[1]) / scale.y;
    rotation_matrix[2] = Vec3(matrix[2]) / scale.z;
    if (glm::determinant(rotation_matrix) < 0.0f) {
        scale.x = -scale.x;
        rotation_matrix[0] = -rotation_matrix[0];
    }
    local_position_ = Vec3(matrix[3]);
    local_rotation_quat_ = Normalize(QuatCast(rotation_matrix));
    local_rotation_ = EulerAngles(local_rotation_quat_);
    local_scale_ = scale;
    MarkDirty();
    return true;
}

void Transform::SetParent(Transform* parent) {
    // Remove from old parent
    if (parent_) {
        parent_->RemoveChild(this);
    }
    
    // Set new parent
    parent_ = parent;
    if (parent_) {
        parent_->AddChild(this);
    }
    
    MarkDirty();
}

void Transform::AddChild(Transform* child) {
    if (!child || child == this) {
        return;
    }

    const auto existing = std::find_if(
        children_.begin(), children_.end(),
        [child](const Transform* existing_child) {
            return existing_child == child;
        });
    if (existing != children_.end()) {
        child->parent_ = this;
        child->MarkDirty();
        return;
    }

    if (child->parent_) {
        child->parent_->RemoveChild(child);
    }

    children_.push_back(child);
    child->parent_ = this;
    child->MarkDirty();
}

void Transform::RemoveChild(Transform* child) {
    if (!child) {
        return;
    }

    auto it = std::remove_if(
        children_.begin(), children_.end(),
        [child](const Transform* c) {
            return c == child;
        });
    if (it == children_.end()) {
        return;
    }

    children_.erase(it, children_.end());
    if (child->parent_ == this) {
        child->parent_ = nullptr;
        child->MarkDirty();
    }
}

Vec3 Transform::GetWorldPosition() const {
    return Vec3(world_matrix_[3]);
}

Quat Transform::GetWorldRotation() const {
    // Extract rotation from world matrix
    Mat3 rotation_matrix(world_matrix_);
    return QuatCast(rotation_matrix);
}

Vec3 Transform::GetWorldScale() const {
    // Extract scale from world matrix
    Vec3 scale(
        Length(Vec3(world_matrix_[0])),
        Length(Vec3(world_matrix_[1])),
        Length(Vec3(world_matrix_[2]))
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
    Mat4 translation = Translate(Mat4(1.0f), local_position_);
    
    Mat4 rotation_matrix = Mat4Cast(local_rotation_quat_);
    
    // Create scale matrix
    Mat4 scale = Scale(Mat4(1.0f), local_scale_);
    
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
