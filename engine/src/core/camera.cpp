#include "leisure/core/camera.h"
#include "leisure/input/input_system.h"
#include <leisure/core/logger.h>
#include <algorithm>
#include <cmath>

namespace leisure {

namespace {

bool IsFinite(const Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
           std::isfinite(value.z);
}

constexpr float kTwoPi = 6.28318530717958647692f;

}  // namespace

// CameraController implementation

CameraController::CameraController() = default;

CameraController::CameraController(const Config& config)
    : config_(config) {
}

CameraController::CameraController(Camera* camera)
    : camera_(camera) {
    SyncFromCamera();
}

CameraController::CameraController(Camera* camera, const Config& config)
    : config_(config), camera_(camera) {
    SyncFromCamera();
}

CameraController::CameraController(
    Camera* camera, InputSystem* input)
    : camera_(camera), input_(input) {
    SyncFromCamera();
}

CameraController::CameraController(
    Camera* camera, InputSystem* input, const Config& config)
    : config_(config), camera_(camera), input_(input) {
    SyncFromCamera();
}

void CameraController::SetCamera(Camera* camera) {
    camera_ = camera;
    SyncFromCamera();
}

void CameraController::SynchronizeOrbitPose(Camera* camera,
                                            const Vec3& target) {
    if (!IsFinite(target)) {
        return;
    }
    target_transform_ = nullptr;
    target_ = target;
    camera_ = camera;
    SyncFromCamera();
}

void CameraController::SetMode(CameraControlMode mode) {
    config_.mode = mode;
    SyncFromCamera();
}

void CameraController::SetTarget(const Vec3& target) {
    if (!IsFinite(target)) {
        return;
    }
    target_transform_ = nullptr;
    target_ = target;
    if (config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::SetTarget(const Transform& target) {
    target_transform_ = &target;
    target_ = target.GetWorldPosition();
    if (config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::ClearTargetTransform() {
    if (target_transform_) {
        target_ = target_transform_->GetWorldPosition();
        target_transform_ = nullptr;
    }
}

void CameraController::SetDistance(float distance) {
    if (!std::isfinite(distance)) {
        return;
    }
    distance_ = Clamp(distance, config_.min_distance, config_.max_distance);
    if (config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::Update(float delta_time) {
    if (!camera_ || !std::isfinite(delta_time)) {
        return;
    }
    delta_time = Clamp(delta_time, 0.0f, 0.1f);

    Vec3 movement(0.0f);
    if (keys_[0]) movement.z += 1.0f;
    if (keys_[1]) movement.z -= 1.0f;
    if (keys_[2]) movement.x -= 1.0f;
    if (keys_[3]) movement.x += 1.0f;
    if (keys_[4]) movement.y += 1.0f;
    if (keys_[5]) movement.y -= 1.0f;

    if (Dot(movement, movement) > 0.0f) {
        movement = Normalize(movement) * config_.move_speed * delta_time;
    }

    if (config_.mode == CameraControlMode::FirstPerson) {
        camera_->Move(camera_->GetForward() * movement.z +
                      camera_->GetRight() * movement.x +
                      Vec3(0.0f, 1.0f, 0.0f) * movement.y);
        return;
    }

    if (target_transform_) {
        // A tracked Transform owns the target position; movement input must
        // not introduce a one-frame offset before the next tracking refresh.
        UpdateOrbitCamera();
        return;
    }

    Vec3 planar_forward = camera_->GetForward();
    planar_forward.y = 0.0f;
    if (Dot(planar_forward, planar_forward) > 0.0f) {
        planar_forward = Normalize(planar_forward);
    }
    Vec3 planar_right = camera_->GetRight();
    planar_right.y = 0.0f;
    if (Dot(planar_right, planar_right) > 0.0f) {
        planar_right = Normalize(planar_right);
    }
    target_ += planar_forward * movement.z +
               planar_right * movement.x +
               Vec3(0.0f, 1.0f, 0.0f) * movement.y;
    UpdateOrbitCamera();
}

void CameraController::OnUpdate(SceneNode&, float delta_time) {
    if (input_ && config_.use_default_input_actions) {
        InputActionMap* actions =
            input_->FindActionMap(DefaultInputActions::kMap);
        if (actions) {
            const InputAction* move =
                actions->FindAction(DefaultInputActions::kMove);
            const InputAction* elevate =
                actions->FindAction(DefaultInputActions::kElevate);
            const InputAction* look =
                actions->FindAction(DefaultInputActions::kLook);
            const InputAction* zoom =
                actions->FindAction(DefaultInputActions::kZoom);
            const InputAction* secondary =
                actions->FindAction(DefaultInputActions::kSecondary);
            if (config_.enable_movement && move) {
                const Vec2 value = move->ReadValue().AsVector2();
                const float vertical = elevate ?
                    elevate->ReadValue().AsFloat() : 0.0f;
                ProcessKeyboard(value.y > 0.0f, value.y < 0.0f,
                                value.x < 0.0f, value.x > 0.0f,
                                vertical > 0.0f, vertical < 0.0f);
            } else {
                ProcessKeyboard(false, false, false, false);
            }
            if (look && secondary && secondary->IsPressed()) {
                const Vec2 value = look->ReadValue().AsVector2();
                ProcessMouseMovement(value.x, -value.y);
            }
            if (zoom) {
                const Vec2 value = zoom->ReadValue().AsVector2();
                ProcessScroll(value.y + value.x * delta_time * 4.0f);
            }
        }
    }
    if (target_transform_) {
        target_ = target_transform_->GetWorldPosition();
    }
    Update(delta_time);
}

void CameraController::ProcessKeyboard(bool forward, bool backward, bool left,
                                       bool right, bool up, bool down) {
    keys_[0] = forward;
    keys_[1] = backward;
    keys_[2] = left;
    keys_[3] = right;
    keys_[4] = up;
    keys_[5] = down;
}

void CameraController::ProcessMouseMovement(float xoffset, float yoffset) {
    if (!camera_ || !config_.enable_mouse_look ||
        !std::isfinite(xoffset) || !std::isfinite(yoffset)) {
        return;
    }

    yaw_ = std::remainder(yaw_ + xoffset * config_.look_sensitivity,
                          kTwoPi);
    pitch_ = Clamp(
        pitch_ + yoffset * config_.look_sensitivity,
        config_.min_pitch, config_.max_pitch);

    if (config_.mode == CameraControlMode::FirstPerson) {
        camera_->SetRotation(Vec3(pitch_, yaw_, 0.0f));
    } else {
        UpdateOrbitCamera();
    }
}

void CameraController::ProcessScroll(float offset) {
    if (config_.mode == CameraControlMode::FirstPerson ||
        !std::isfinite(offset)) {
        return;
    }
    SetDistance(distance_ - offset * config_.zoom_sensitivity);
}

void CameraController::SetConfig(const Config& config) {
    config_ = config;
    distance_ = Clamp(distance_, config_.min_distance, config_.max_distance);
    pitch_ = Clamp(pitch_, config_.min_pitch, config_.max_pitch);
    if (camera_ && config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::SyncFromCamera() {
    if (!camera_) {
        return;
    }
    if (!IsFinite(camera_->GetPosition()) ||
        !IsFinite(camera_->GetRotation()) || !IsFinite(target_)) {
        return;
    }
    pitch_ = camera_->GetRotation().x;
    yaw_ = camera_->GetRotation().y;

    if (config_.mode != CameraControlMode::FirstPerson) {
        const Vec3 focus =
            config_.mode == CameraControlMode::ThirdPerson ?
            target_ + config_.third_person_target_offset : target_;
        const Vec3 to_target = focus - camera_->GetPosition();
        if (Dot(to_target, to_target) > 0.0f) {
            distance_ = Clamp(
                Length(to_target), config_.min_distance, config_.max_distance);
            const Vec3 direction = Normalize(to_target);
            pitch_ = std::asin(Clamp(direction.y, -1.0f, 1.0f));
            yaw_ = std::atan2(-direction.x, -direction.z);
        }
        UpdateOrbitCamera();
    }
}

void CameraController::UpdateOrbitCamera() {
    if (!camera_) {
        return;
    }
    const Vec3 focus =
        config_.mode == CameraControlMode::ThirdPerson ?
        target_ + config_.third_person_target_offset : target_;
    camera_->SetRotation(Vec3(pitch_, yaw_, 0.0f));
    camera_->SetPosition(focus - camera_->GetForward() * distance_);
}

// Camera implementation

Camera::Camera(const Config& config)
    : config_(config)
    , position_(config.position)
    , rotation_(config.rotation) {
    UpdateVectors();
    UpdateViewMatrix();
    UpdateProjectionMatrix();
    
    LOG_DEBUG("Camera created: type={}, position=({}, {}, {})", 
                config.type == CameraType::Perspective ? "Perspective" : "Orthographic",
                position_.x, position_.y, position_.z);
}

void Camera::Update() {
    UpdateViewMatrix();
    UpdateProjectionMatrix();
}

void Camera::SetPosition(const Vec3& position) {
    position_ = position;
    UpdateViewMatrix();
}

void Camera::SetRotation(const Vec3& rotation) {
    rotation_ = rotation;
    UpdateVectors();
    UpdateViewMatrix();
}

void Camera::LookAt(const Vec3& target, const Vec3& up) {
    const Vec3 direction = target - position_;
    if (Dot(direction, direction) <= 0.0f) {
        return;
    }
    const Vec3 normalized_direction = Normalize(direction);
    rotation_.x = std::asin(Clamp(normalized_direction.y, -1.0f, 1.0f));
    rotation_.y = std::atan2(-normalized_direction.x, -normalized_direction.z);
    rotation_.z = 0.0f;
    forward_ = normalized_direction;
    right_ = Normalize(Cross(forward_, up));
    up_ = Normalize(Cross(right_, forward_));
    UpdateViewMatrix();
}

void Camera::Move(const Vec3& offset) {
    position_ += offset;
    UpdateViewMatrix();
}

void Camera::Rotate(const Vec3& offset) {
    rotation_ += offset;
    
    // Clamp pitch to avoid gimbal lock
    rotation_.x = Clamp(rotation_.x, -HalfPi<float>() + 0.01f, 
                             HalfPi<float>() - 0.01f);
    
    UpdateVectors();
    UpdateViewMatrix();
}

void Camera::SetConfig(const Config& config) {
    config_ = config;
    position_ = config.position;
    rotation_ = config.rotation;
    UpdateVectors();
    UpdateViewMatrix();
    UpdateProjectionMatrix();
}

void Camera::SetAspectRatio(float aspect_ratio) {
    config_.aspect_ratio = aspect_ratio;
    UpdateProjectionMatrix();
}

void Camera::SetPerspective(float fov, float aspect_ratio,
                            float near_plane, float far_plane) {
    config_.type = CameraType::Perspective;
    config_.fov = fov;
    config_.aspect_ratio = aspect_ratio;
    config_.near_plane = near_plane;
    config_.far_plane = far_plane;
    UpdateProjectionMatrix();
}

RenderView Camera::CreateRenderView() const {
    RenderView view;
    view.frame.view_proj = view_projection_matrix_;
    view.frame.view = view_matrix_;
    view.frame.projection = projection_matrix_;
    view.frame.camera_pos = position_;
    view.viewport = config_.viewport;
    view.layer_mask = config_.layer_mask;
    return view;
}

void Camera::UpdateVectors() {
    // Calculate forward vector from Euler angles
    Quat pitch_quat = AngleAxis(rotation_.x, Vec3(1.0f, 0.0f, 0.0f));
    Quat yaw_quat = AngleAxis(rotation_.y, Vec3(0.0f, 1.0f, 0.0f));
    Quat orientation = yaw_quat * pitch_quat;
    
    forward_ = Normalize(orientation * Vec3(0.0f, 0.0f, -1.0f));
    right_ = Normalize(Cross(forward_, Vec3(0.0f, 1.0f, 0.0f)));
    up_ = Normalize(Cross(right_, forward_));
}

void Camera::UpdateViewMatrix() {
    // Create view matrix using lookAt
    Vec3 target = position_ + forward_;
    view_matrix_ = ::leisure::LookAt(position_, target, up_);
    view_projection_matrix_ = projection_matrix_ * view_matrix_;
}

void Camera::UpdateProjectionMatrix() {
    if (config_.type == CameraType::Perspective) {
        projection_matrix_ = Perspective(
            config_.fov,
            config_.aspect_ratio,
            config_.near_plane,
            config_.far_plane
        );
    } else {
        // Orthographic projection
        float half_size = config_.ortho_size / 2.0f;
        projection_matrix_ = Ortho(
            -half_size * config_.aspect_ratio,
            half_size * config_.aspect_ratio,
            -half_size,
            half_size,
            config_.near_plane,
            config_.far_plane
        );
    }
    
    view_projection_matrix_ = projection_matrix_ * view_matrix_;
}

} // namespace leisure
