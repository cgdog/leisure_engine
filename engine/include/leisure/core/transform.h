#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>
#include <memory>

namespace leisure {

/**
 * @brief Transform component for scene hierarchy.
 */
class Transform {
public:
    Transform();
    ~Transform();
    
    /**
     * @brief Set local position.
     */
    void SetPosition(const glm::vec3& position);
    
    /**
     * @brief Set local rotation (Euler angles in radians).
     */
    void SetRotation(const glm::vec3& rotation);
    void SetRotation(const glm::quat& rotation);
    
    /**
     * @brief Set local scale.
     */
    void SetScale(const glm::vec3& scale);
    
    /**
     * @brief Set parent transform.
     */
    void SetParent(Transform* parent);
    
    /**
     * @brief Add child transform.
     */
    void AddChild(std::shared_ptr<Transform> child);
    
    /**
     * @brief Remove child transform.
     */
    void RemoveChild(Transform* child);
    
    /**
     * @brief Get world space position.
     */
    glm::vec3 GetWorldPosition() const;
    
    /**
     * @brief Get world space rotation.
     */
    glm::quat GetWorldRotation() const;
    
    /**
     * @brief Get world space scale.
     */
    glm::vec3 GetWorldScale() const;
    
    /**
     * @brief Get local transformation matrix.
     */
    const glm::mat4& GetLocalMatrix() const { return local_matrix_; }
    
    /**
     * @brief Get world transformation matrix.
     */
    const glm::mat4& GetWorldMatrix() const { return world_matrix_; }
    
    /**
     * @brief Update transforms (call after changes).
     */
    void Update();
    
    // Getters
    const glm::vec3& GetLocalPosition() const { return local_position_; }
    const glm::vec3& GetLocalRotation() const { return local_rotation_; }
    const glm::quat& GetLocalQuaternion() const { return local_rotation_quat_; }
    const glm::vec3& GetLocalScale() const { return local_scale_; }
    Transform* GetParent() const { return parent_; }
    const std::vector<std::shared_ptr<Transform>>& GetChildren() const { return children_; }
    
private:
    // Local transform
    glm::vec3 local_position_ = glm::vec3(0.0f);
    glm::vec3 local_rotation_ = glm::vec3(0.0f); // Euler angles
    glm::quat local_rotation_quat_ =
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 local_scale_ = glm::vec3(1.0f);
    
    // Matrices
    glm::mat4 local_matrix_;
    glm::mat4 world_matrix_;
    
    // Hierarchy
    Transform* parent_ = nullptr;
    std::vector<std::shared_ptr<Transform>> children_;
    
    // Dirty flag
    bool dirty_ = true;
    
    // Helper methods
    void UpdateLocalMatrix();
    void UpdateWorldMatrix();
    void MarkDirty();
};

} // namespace leisure
