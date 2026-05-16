#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace leisure {

/**
 * @brief Camera types.
 */
enum class CameraType {
    Perspective,
    Orthographic
};

/**
 * @brief Camera controller for first-person movement.
 */
class CameraController {
public:
    struct Config {
        float move_speed;
        float look_sensitivity;
        bool enable_mouse_look;
        
        Config() 
            : move_speed(5.0f)
            , look_sensitivity(0.1f)
            , enable_mouse_look(true) {
        }
    };
    
    CameraController(const Config& config = Config());
    
    /**
     * @brief Update camera based on input.
     * @param delta_time Time since last frame in seconds.
     */
    void Update(float delta_time);
    
    /**
     * @brief Handle keyboard input.
     */
    void ProcessKeyboard(bool forward, bool backward, bool left, bool right);
    
    /**
     * @brief Handle mouse movement for look control.
     */
    void ProcessMouseMovement(float xoffset, float yoffset);
    
    const Config& GetConfig() const { return config_; }
    void SetConfig(const Config& config) { config_ = config; }
    
private:
    Config config_;
    bool keys_[4] = {false, false, false, false}; // forward, backward, left, right
};

/**
 * @brief Camera component for view and projection matrices.
 */
class Camera {
public:
    struct Config {
        CameraType type;
        
        // Perspective settings
        float fov;
        float aspect_ratio;
        float near_plane;
        float far_plane;
        
        // Orthographic settings
        float ortho_size;
        
        // Initial transform
        glm::vec3 position;
        glm::vec3 rotation; // Euler angles (pitch, yaw, roll)
        
        Config()
            : type(CameraType::Perspective)
            , fov(glm::radians(60.0f))
            , aspect_ratio(16.0f / 9.0f)
            , near_plane(0.1f)
            , far_plane(1000.0f)
            , ortho_size(10.0f)
            , position(0.0f, 0.0f, 5.0f)
            , rotation(0.0f, 0.0f, 0.0f) {
        }
    };
    
    Camera(const Config& config = Config());
    
    /**
     * @brief Update camera matrices.
     */
    void Update();
    
    /**
     * @brief Set camera position.
     */
    void SetPosition(const glm::vec3& position);
    
    /**
     * @brief Set camera rotation (Euler angles in radians).
     */
    void SetRotation(const glm::vec3& rotation);
    
    /**
     * @brief Look at a target position.
     */
    void LookAt(const glm::vec3& target, const glm::vec3& up = glm::vec3(0.0f, 1.0f, 0.0f));
    
    /**
     * @brief Move camera relative to current orientation.
     */
    void Move(const glm::vec3& offset);
    
    /**
     * @brief Rotate camera by offset.
     */
    void Rotate(const glm::vec3& offset);
    
    // Getters
    const glm::mat4& GetViewMatrix() const { return view_matrix_; }
    const glm::mat4& GetProjectionMatrix() const { return projection_matrix_; }
    const glm::mat4& GetViewProjectionMatrix() const { return view_projection_matrix_; }
    const glm::vec3& GetPosition() const { return position_; }
    const glm::vec3& GetRotation() const { return rotation_; }
    const glm::vec3& GetForward() const { return forward_; }
    const glm::vec3& GetRight() const { return right_; }
    const glm::vec3& GetUp() const { return up_; }
    
    const Config& GetConfig() const { return config_; }
    void SetConfig(const Config& config);
    
    /**
     * @brief Update aspect ratio (call on window resize).
     */
    void SetAspectRatio(float aspect_ratio);
    
private:
    Config config_;
    
    // Transform
    glm::vec3 position_;
    glm::vec3 rotation_; // Euler angles
    
    // Basis vectors
    glm::vec3 forward_;
    glm::vec3 right_;
    glm::vec3 up_;
    
    // Matrices
    glm::mat4 view_matrix_;
    glm::mat4 projection_matrix_;
    glm::mat4 view_projection_matrix_;
    
    // Helper methods
    void UpdateVectors();
    void UpdateViewMatrix();
    void UpdateProjectionMatrix();
};

} // namespace leisure
