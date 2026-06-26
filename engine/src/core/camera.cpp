#include "leisure/core/camera.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cmath>

namespace leisure {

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

void CameraController::SetCamera(Camera* camera) {
    camera_ = camera;
    SyncFromCamera();
}

void CameraController::SetMode(CameraControlMode mode) {
    config_.mode = mode;
    SyncFromCamera();
}

void CameraController::SetTarget(const glm::vec3& target) {
    target_ = target;
    if (config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::SetDistance(float distance) {
    distance_ = glm::clamp(distance, config_.min_distance, config_.max_distance);
    if (config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::Update(float delta_time) {
    if (!camera_) {
        return;
    }

    glm::vec3 movement(0.0f);
    if (keys_[0]) movement.z += 1.0f;
    if (keys_[1]) movement.z -= 1.0f;
    if (keys_[2]) movement.x -= 1.0f;
    if (keys_[3]) movement.x += 1.0f;
    if (keys_[4]) movement.y += 1.0f;
    if (keys_[5]) movement.y -= 1.0f;

    if (glm::dot(movement, movement) > 0.0f) {
        movement = glm::normalize(movement) * config_.move_speed * delta_time;
    }

    if (config_.mode == CameraControlMode::FirstPerson) {
        camera_->Move(camera_->GetForward() * movement.z +
                      camera_->GetRight() * movement.x +
                      glm::vec3(0.0f, 1.0f, 0.0f) * movement.y);
        return;
    }

    glm::vec3 planar_forward = camera_->GetForward();
    planar_forward.y = 0.0f;
    if (glm::dot(planar_forward, planar_forward) > 0.0f) {
        planar_forward = glm::normalize(planar_forward);
    }
    glm::vec3 planar_right = camera_->GetRight();
    planar_right.y = 0.0f;
    if (glm::dot(planar_right, planar_right) > 0.0f) {
        planar_right = glm::normalize(planar_right);
    }
    target_ += planar_forward * movement.z +
               planar_right * movement.x +
               glm::vec3(0.0f, 1.0f, 0.0f) * movement.y;
    UpdateOrbitCamera();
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
    if (!camera_ || !config_.enable_mouse_look) {
        return;
    }

    yaw_ += xoffset * config_.look_sensitivity;
    pitch_ = glm::clamp(
        pitch_ + yoffset * config_.look_sensitivity,
        config_.min_pitch, config_.max_pitch);

    if (config_.mode == CameraControlMode::FirstPerson) {
        camera_->SetRotation(glm::vec3(pitch_, yaw_, 0.0f));
    } else {
        UpdateOrbitCamera();
    }
}

void CameraController::ProcessScroll(float offset) {
    if (config_.mode == CameraControlMode::FirstPerson) {
        return;
    }
    SetDistance(distance_ - offset * config_.zoom_sensitivity);
}

void CameraController::SetConfig(const Config& config) {
    config_ = config;
    distance_ = glm::clamp(distance_, config_.min_distance, config_.max_distance);
    pitch_ = glm::clamp(pitch_, config_.min_pitch, config_.max_pitch);
    if (camera_ && config_.mode != CameraControlMode::FirstPerson) {
        UpdateOrbitCamera();
    }
}

void CameraController::SyncFromCamera() {
    if (!camera_) {
        return;
    }
    pitch_ = camera_->GetRotation().x;
    yaw_ = camera_->GetRotation().y;

    if (config_.mode != CameraControlMode::FirstPerson) {
        const glm::vec3 focus =
            config_.mode == CameraControlMode::ThirdPerson ?
            target_ + config_.third_person_target_offset : target_;
        const glm::vec3 to_target = focus - camera_->GetPosition();
        if (glm::dot(to_target, to_target) > 0.0f) {
            distance_ = glm::clamp(
                glm::length(to_target), config_.min_distance, config_.max_distance);
            const glm::vec3 direction = glm::normalize(to_target);
            pitch_ = std::asin(glm::clamp(direction.y, -1.0f, 1.0f));
            yaw_ = std::atan2(-direction.x, -direction.z);
        }
        UpdateOrbitCamera();
    }
}

void CameraController::UpdateOrbitCamera() {
    if (!camera_) {
        return;
    }
    const glm::vec3 focus =
        config_.mode == CameraControlMode::ThirdPerson ?
        target_ + config_.third_person_target_offset : target_;
    camera_->SetRotation(glm::vec3(pitch_, yaw_, 0.0f));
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
    
    SPDLOG_DEBUG("Camera created: type={}, position=({}, {}, {})", 
                config.type == CameraType::Perspective ? "Perspective" : "Orthographic",
                position_.x, position_.y, position_.z);
}

void Camera::Update() {
    UpdateViewMatrix();
    UpdateProjectionMatrix();
}

void Camera::SetPosition(const glm::vec3& position) {
    position_ = position;
    UpdateViewMatrix();
}

void Camera::SetRotation(const glm::vec3& rotation) {
    rotation_ = rotation;
    UpdateVectors();
    UpdateViewMatrix();
}

void Camera::LookAt(const glm::vec3& target, const glm::vec3& up) {
    const glm::vec3 direction = target - position_;
    if (glm::dot(direction, direction) <= 0.0f) {
        return;
    }
    const glm::vec3 normalized_direction = glm::normalize(direction);
    rotation_.x = std::asin(glm::clamp(normalized_direction.y, -1.0f, 1.0f));
    rotation_.y = std::atan2(-normalized_direction.x, -normalized_direction.z);
    rotation_.z = 0.0f;
    forward_ = normalized_direction;
    right_ = glm::normalize(glm::cross(forward_, up));
    up_ = glm::normalize(glm::cross(right_, forward_));
    UpdateViewMatrix();
}

void Camera::Move(const glm::vec3& offset) {
    position_ += offset;
    UpdateViewMatrix();
}

void Camera::Rotate(const glm::vec3& offset) {
    rotation_ += offset;
    
    // Clamp pitch to avoid gimbal lock
    rotation_.x = glm::clamp(rotation_.x, -glm::half_pi<float>() + 0.01f, 
                             glm::half_pi<float>() - 0.01f);
    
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

FrameParams Camera::GetFrameParams() const {
    FrameParams frame;
    frame.view_proj = view_projection_matrix_;
    frame.view = view_matrix_;
    frame.projection = projection_matrix_;
    frame.camera_pos = position_;
    return frame;
}

RenderView Camera::CreateRenderView() const {
    RenderView view;
    view.frame = GetFrameParams();
    view.viewport = config_.viewport;
    view.layer_mask = config_.layer_mask;
    return view;
}

void Camera::UpdateVectors() {
    // Calculate forward vector from Euler angles
    glm::quat pitch_quat = glm::angleAxis(rotation_.x, glm::vec3(1.0f, 0.0f, 0.0f));
    glm::quat yaw_quat = glm::angleAxis(rotation_.y, glm::vec3(0.0f, 1.0f, 0.0f));
    glm::quat orientation = yaw_quat * pitch_quat;
    
    forward_ = glm::normalize(orientation * glm::vec3(0.0f, 0.0f, -1.0f));
    right_ = glm::normalize(glm::cross(forward_, glm::vec3(0.0f, 1.0f, 0.0f)));
    up_ = glm::normalize(glm::cross(right_, forward_));
}

void Camera::UpdateViewMatrix() {
    // Create view matrix using lookAt
    glm::vec3 target = position_ + forward_;
    view_matrix_ = glm::lookAt(position_, target, up_);
    view_projection_matrix_ = projection_matrix_ * view_matrix_;
}

void Camera::UpdateProjectionMatrix() {
    if (config_.type == CameraType::Perspective) {
        projection_matrix_ = glm::perspective(
            config_.fov,
            config_.aspect_ratio,
            config_.near_plane,
            config_.far_plane
        );
    } else {
        // Orthographic projection
        float half_size = config_.ortho_size / 2.0f;
        projection_matrix_ = glm::ortho(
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
