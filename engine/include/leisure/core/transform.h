#pragma once

#include <leisure/math/math.h>
#include <vector>

namespace leisure {

/**
 * @brief Transform component for scene hierarchy.
 */
class Transform {
public:
    /** Creates an identity transform with no parent. */
    Transform();
    /** Detaches the transform from its hierarchy. */
    ~Transform();
    
    /**
     * @brief Set local position.
     */
    void SetPosition(const Vec3& position);
    
    /**
     * @brief Set local rotation (Euler angles in radians).
     */
    void SetRotation(const Vec3& rotation);
    /** Sets local rotation from a normalized quaternion. */
    void SetRotation(const Quat& rotation);
    
    /**
     * @brief Set local scale.
     */
    void SetScale(const Vec3& scale);

    /** Decomposes and assigns a local TRS matrix. Returns false for invalid matrices. */
    bool SetLocalMatrix(const Mat4& matrix);
    
    /**
     * @brief Set parent transform.
     */
    void SetParent(Transform* parent);
    
    /**
     * @brief Add child transform.
     */
    void AddChild(Transform* child);
    
    /**
     * @brief Remove child transform.
     */
    void RemoveChild(Transform* child);
    
    /**
     * @brief Get world space position.
     */
    Vec3 GetWorldPosition() const;
    
    /**
     * @brief Get world space rotation.
     */
    Quat GetWorldRotation() const;
    
    /**
     * @brief Get world space scale.
     */
    Vec3 GetWorldScale() const;
    
    /**
     * @brief Get local transformation matrix.
     */
    const Mat4& GetLocalMatrix() const { return local_matrix_; }
    
    /**
     * @brief Get world transformation matrix.
     */
    const Mat4& GetWorldMatrix() const { return world_matrix_; }
    
    /**
     * @brief Update transforms (call after changes).
     */
    void Update();
    
    /** Returns local position relative to the parent. */
    const Vec3& GetLocalPosition() const { return local_position_; }
    /** Returns local Euler rotation in radians. */
    const Vec3& GetLocalRotation() const { return local_rotation_; }
    /** Returns local quaternion rotation. */
    const Quat& GetLocalQuaternion() const { return local_rotation_quat_; }
    /** Returns local scale relative to the parent. */
    const Vec3& GetLocalScale() const { return local_scale_; }
    /** Returns the non-owning parent transform, or nullptr. */
    Transform* GetParent() const { return parent_; }
    /** Returns non-owning child transform pointers in hierarchy order. */
    const std::vector<Transform*>& GetChildren() const { return children_; }
    
private:
    // Local transform
    Vec3 local_position_ = Vec3(0.0f);
    Vec3 local_rotation_ = Vec3(0.0f); // Euler angles
    Quat local_rotation_quat_ =
        Quat(1.0f, 0.0f, 0.0f, 0.0f);
    Vec3 local_scale_ = Vec3(1.0f);
    
    // Matrices
    Mat4 local_matrix_;
    Mat4 world_matrix_;
    
    // Hierarchy
    Transform* parent_ = nullptr;
    std::vector<Transform*> children_;
    
    // Dirty flag
    bool dirty_ = true;
    
    // Helper methods
    void UpdateLocalMatrix();
    void UpdateWorldMatrix();
    void MarkDirty();
};

} // namespace leisure
