#pragma once

#include "leisure/core/layer.h"
#include "leisure/render/frame_data.h"

#include <leisure/math/math.h>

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
        float min_pitch = Radians(-89.0f);
        float max_pitch = Radians(89.0f);
        Vec3 third_person_target_offset = Vec3(0.0f, 1.0f, 0.0f);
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

    void SetTarget(const Vec3& target);
    const Vec3& GetTarget() const { return target_; }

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
    Vec3 target_ = Vec3(0.0f);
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
        Vec3 position;
        Vec3 rotation; // Euler angles (pitch, yaw, roll)

        RenderViewport viewport;
        LayerMask layer_mask;
        
        Config()
            : type(CameraType::Perspective)
            , fov(Radians(60.0f))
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
    void SetPosition(const Vec3& position);
    
    /**
     * @brief Set camera rotation (Euler angles in radians).
     */
    void SetRotation(const Vec3& rotation);
    
    /**
     * @brief Look at a target position.
     */
    void LookAt(const Vec3& target, const Vec3& up = Vec3(0.0f, 1.0f, 0.0f));
    
    /**
     * @brief Move camera relative to current orientation.
     */
    void Move(const Vec3& offset);
    
    /**
     * @brief Rotate camera by offset.
     */
    void Rotate(const Vec3& offset);
    
    // Getters
    const Mat4& GetViewMatrix() const { return view_matrix_; }
    const Mat4& GetProjectionMatrix() const { return projection_matrix_; }
    const Mat4& GetViewProjectionMatrix() const { return view_projection_matrix_; }
    const Vec3& GetPosition() const { return position_; }
    const Vec3& GetRotation() const { return rotation_; }
    const Vec3& GetForward() const { return forward_; }
    const Vec3& GetRight() const { return right_; }
    const Vec3& GetUp() const { return up_; }

    RenderView CreateRenderView() const;
    
    const Config& GetConfig() const { return config_; }
    void SetConfig(const Config& config);
    
    /**
     * @brief Update aspect ratio.
     *
     * Engine updates this automatically for a Scene active camera. Call it
     * directly only for custom camera/view routing.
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
    Vec3 position_;
    Vec3 rotation_; // Euler angles
    
    // Basis vectors
    Vec3 forward_;
    Vec3 right_;
    Vec3 up_;
    
    // Matrices
    Mat4 view_matrix_;
    Mat4 projection_matrix_;
    Mat4 view_projection_matrix_;
    
    // Helper methods
    void UpdateVectors();
    void UpdateViewMatrix();
    void UpdateProjectionMatrix();
};

} // namespace leisure
