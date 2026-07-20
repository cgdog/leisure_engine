#pragma once

#include "leisure/core/layer.h"
#include "leisure/core/transform.h"
#include "leisure/render/frame_data.h"
#include "leisure/scene/node.h"

#include <leisure/math/math.h>

namespace leisure {

/**
 * @brief Camera types.
 */
enum class CameraType {
    Perspective,
    Orthographic
};

/** Built-in camera-controller movement models. */
enum class CameraControlMode {
    Orbit,
    FirstPerson,
    ThirdPerson
};

class Camera;
class InputSystem;

/**
 * @brief Input-independent camera controller supporting common control modes.
 */
class CameraController : public SceneScript {
public:
    /** Movement and orbit behavior for CameraController. */
    struct Config {
        /** Active movement model. */
        CameraControlMode mode = CameraControlMode::Orbit;
        /** Translation speed in world units per second. */
        float move_speed = 5.0f;
        /** Radians of rotation applied per mouse-input unit. */
        float look_sensitivity = 0.003f;
        /** Distance change applied per scroll-input unit. */
        float zoom_sensitivity = 0.75f;
        /** Minimum orbit or third-person camera distance. */
        float min_distance = 0.5f;
        /** Maximum orbit or third-person camera distance. */
        float max_distance = 100.0f;
        /** Minimum vertical look angle in radians. */
        float min_pitch = Radians(-89.0f);
        /** Maximum vertical look angle in radians. */
        float max_pitch = Radians(89.0f);
        /** Offset from the tracked position to the third-person focus point. */
        Vec3 third_person_target_offset = Vec3(0.0f, 1.0f, 0.0f);
        /** Enables rotation driven by pointer look input. */
        bool enable_mouse_look = true;
        /** Enables movement from the default Move input action. */
        bool enable_movement = true;
        /** Reads built-in Move/Look/Zoom actions when InputSystem is assigned. */
        bool use_default_input_actions = true;
    };

    /** Creates a detached controller; assign a camera before use. */
    CameraController();
    explicit CameraController(const Config& config);
    explicit CameraController(Camera* camera);
    CameraController(Camera* camera, const Config& config);
    CameraController(Camera* camera, InputSystem* input);
    CameraController(Camera* camera, InputSystem* input,
                     const Config& config);

    /** Assigns the non-owning camera controlled by this script. */
    void SetCamera(Camera* camera);
    /**
     * Atomically assigns a camera and fixed orbit target, then derives the
     * controller state from the camera's current pose. This avoids an
     * intermediate orbit update when applying a complete camera preset.
     */
    void SynchronizeOrbitPose(Camera* camera, const Vec3& target);
    /** Returns the non-owning controlled camera, or nullptr when detached. */
    Camera* GetCamera() const { return camera_; }
    /** Assigns the input source used by automatic default-action handling. */
    void SetInputSystem(InputSystem* input) { input_ = input; }
    /** Returns the non-owning input source, or nullptr when none is assigned. */
    InputSystem* GetInputSystem() const { return input_; }

    /** Changes control mode while preserving the current camera pose. */
    void SetMode(CameraControlMode mode);
    /** Returns the active control mode. */
    CameraControlMode GetMode() const { return config_.mode; }

    /** Sets a fixed world-space orbit/third-person target. */
    void SetTarget(const Vec3& target);
    /**
     * @brief Tracks a Transform as the orbit/third-person target.
     *
     * Its world position is read automatically on every scene update.
     * The caller must keep the Transform alive while it is assigned.
     */
    void SetTarget(const Transform& target);
    /** Stops Transform tracking while preserving its last world position. */
    void ClearTargetTransform();
    /** Returns the current fixed or tracked target position. */
    const Vec3& GetTarget() const { return target_; }
    /** Returns the tracked transform, or nullptr when using a fixed target. */
    const Transform* GetTargetTransform() const { return target_transform_; }

    /** Sets orbit distance, clamped to Config's distance range. */
    void SetDistance(float distance);
    /** Returns the current orbit or third-person distance. */
    float GetDistance() const { return distance_; }
    
    /**
     * @brief Applies accumulated keyboard state and updates the camera.
     * @param delta_time Time since last frame in seconds.
     */
    void Update(float delta_time);

    /** SceneScript update hook; Scene calls this automatically. */
    void OnUpdate(SceneNode&, float delta_time) override;
    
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
    
    /** Returns the active controller settings. */
    const Config& GetConfig() const { return config_; }
    /** Replaces controller settings and reapplies relevant clamps. */
    void SetConfig(const Config& config);
    
private:
    void SyncFromCamera();
    void UpdateOrbitCamera();

    Config config_;
    Camera* camera_ = nullptr;
    InputSystem* input_ = nullptr;
    Vec3 target_ = Vec3(0.0f);
    const Transform* target_transform_ = nullptr;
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
    /** Projection, pose, viewport, and visibility settings for a camera. */
    struct Config {
        /** Projection model used to construct the projection matrix. */
        CameraType type;
        /** Perspective vertical field of view in radians. */
        float fov;
        /** Projection width divided by height. */
        float aspect_ratio;
        /** Positive distance to the near clipping plane. */
        float near_plane;
        /** Distance to the far clipping plane. */
        float far_plane;
        /** Vertical size of an orthographic projection in world units. */
        float ortho_size;
        /** Initial world-space camera position. */
        Vec3 position;
        /** Initial Euler rotation in radians as pitch, yaw, and roll. */
        Vec3 rotation;

        /** Normalized destination viewport. */
        RenderViewport viewport;
        /** Scene layers visible to this camera. */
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
    
    /** Creates a camera from the supplied configuration. */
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
    
    /** Returns the current world-to-view matrix. */
    const Mat4& GetViewMatrix() const { return view_matrix_; }
    /** Returns the current view-to-clip matrix. */
    const Mat4& GetProjectionMatrix() const { return projection_matrix_; }
    /** Returns projection multiplied by view. */
    const Mat4& GetViewProjectionMatrix() const { return view_projection_matrix_; }
    /** Returns the world-space position. */
    const Vec3& GetPosition() const { return position_; }
    /** Returns Euler rotation in radians. */
    const Vec3& GetRotation() const { return rotation_; }
    /** Returns the normalized world-space forward direction. */
    const Vec3& GetForward() const { return forward_; }
    /** Returns the normalized world-space right direction. */
    const Vec3& GetRight() const { return right_; }
    /** Returns the normalized world-space up direction. */
    const Vec3& GetUp() const { return up_; }

    /** Creates immutable renderer view data from the current camera state. */
    RenderView CreateRenderView() const;
    /** Returns the active camera configuration. */
    const Config& GetConfig() const { return config_; }
    /** Replaces all camera settings and rebuilds the matrices. */
    void SetConfig(const Config& config);
    
    /**
     * @brief Update aspect ratio.
     *
     * Engine updates this automatically for a Scene active camera. Call it
     * directly only for custom camera/view routing.
     */
    void SetAspectRatio(float aspect_ratio);
    /** Configures a perspective projection and rebuilds its matrix. */
    void SetPerspective(float fov, float aspect_ratio,
                        float near_plane, float far_plane);

    /** Sets the normalized destination viewport. */
    void SetViewport(const RenderViewport& viewport) { config_.viewport = viewport; }
    /** Returns the normalized destination viewport. */
    const RenderViewport& GetViewport() const { return config_.viewport; }

    /** Sets the scene-layer visibility mask. */
    void SetLayerMask(LayerMask layer_mask) { config_.layer_mask = layer_mask; }
    /** Returns the scene-layer visibility mask. */
    LayerMask GetLayerMask() const { return config_.layer_mask; }
    /** Compatibility alias for SetLayerMask(). */
    void SetCullingMask(LayerMask layer_mask) { SetLayerMask(layer_mask); }
    /** Compatibility alias for GetLayerMask(). */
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
