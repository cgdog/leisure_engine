#pragma once

#include "leisure/core/layer.h"
#include "leisure/render/frame_data.h"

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

enum class CameraControlMode {
    Orbit,
    FirstPerson,
    ThirdPerson
};

class Camera;

/**
 * @brief Input-independent camera controller supporting common control modes.
 */
class CameraController {
public:
    struct Config {
        CameraControlMode mode = CameraControlMode::Orbit;
        float move_speed = 5.0f;
        float look_sensitivity = 0.003f;
        float zoom_sensitivity = 0.75f;
        float min_distance = 0.5f;
        float max_distance = 100.0f;
        float min_pitch = glm::radians(-89.0f);
        float max_pitch = glm::radians(89.0f);
        glm::vec3 third_person_target_offset = glm::vec3(0.0f, 1.0f, 0.0f);
        bool enable_mouse_look = true;
    };

    CameraController();
    explicit CameraController(const Config& config);
    explicit CameraController(Camera* camera);
    CameraController(Camera* camera, const Config& config);

    void SetCamera(Camera* camera);
    Camera* GetCamera() const { return camera_; }

    void SetMode(CameraControlMode mode);
    CameraControlMode GetMode() const { return config_.mode; }

    void SetTarget(const glm::vec3& target);
    const glm::vec3& GetTarget() const { return target_; }

    void SetDistance(float distance);
    float GetDistance() const { return distance_; }
    
    /**
     * @brief Applies accumulated keyboard state and updates the camera.
     * @param delta_time Time since last frame in seconds.
     */
    void Update(float delta_time);
    
    /**
     * @brief Handle keyboard input.
     */
    void ProcessKeyboard(bool forward, bool backward, bool left, bool right,
                         bool up = false, bool down = false);
    
    /**
     * @brief Handle mouse movement for look control.
     *
     * Positive x rotates right. Positive y rotates up.
     */
    void ProcessMouseMovement(float xoffset, float yoffset);

    /**
     * @brief Handle wheel or equivalent zoom input.
     */
    void ProcessScroll(float offset);
    
    const Config& GetConfig() const { return config_; }
    void SetConfig(const Config& config);
    
private:
    void SyncFromCamera();
    void UpdateOrbitCamera();

    Config config_;
    Camera* camera_ = nullptr;
    glm::vec3 target_ = glm::vec3(0.0f);
    float distance_ = 5.0f;
    float pitch_ = 0.0f;
    float yaw_ = 0.0f;
    bool keys_[6] = {false, false, false, false, false, false};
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

        RenderViewport viewport;
        LayerMask layer_mask;
        
        Config()
            : type(CameraType::Perspective)
            , fov(glm::radians(60.0f))
            , aspect_ratio(16.0f / 9.0f)
            , near_plane(0.1f)
            , far_plane(1000.0f)
            , ortho_size(10.0f)
            , position(0.0f, 0.0f, 5.0f)
            , rotation(0.0f, 0.0f, 0.0f)
            , layer_mask(kAllLayers) {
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

    FrameParams GetFrameParams() const;
    RenderView CreateRenderView() const;
    
    const Config& GetConfig() const { return config_; }
    void SetConfig(const Config& config);
    
    /**
     * @brief Update aspect ratio (call on window resize).
     */
    void SetAspectRatio(float aspect_ratio);
    void SetPerspective(float fov, float aspect_ratio,
                        float near_plane, float far_plane);

    void SetViewport(const RenderViewport& viewport) { config_.viewport = viewport; }
    const RenderViewport& GetViewport() const { return config_.viewport; }

    void SetLayerMask(LayerMask layer_mask) { config_.layer_mask = layer_mask; }
    LayerMask GetLayerMask() const { return config_.layer_mask; }
    void SetCullingMask(LayerMask layer_mask) { SetLayerMask(layer_mask); }
    LayerMask GetCullingMask() const { return GetLayerMask(); }
    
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
