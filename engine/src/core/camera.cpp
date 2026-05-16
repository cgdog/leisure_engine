#include "leisure/core/camera.h"
#include <spdlog/spdlog.h>
#include <algorithm>

namespace leisure {

// CameraController implementation

CameraController::CameraController(const Config& config)
    : config_(config) {
}

void CameraController::Update(float delta_time) {
    // This method would be called to process accumulated input
    // Actual movement is handled by the Camera class
}

void CameraController::ProcessKeyboard(bool forward, bool backward, bool left, bool right) {
    keys_[0] = forward;
    keys_[1] = backward;
    keys_[2] = left;
    keys_[3] = right;
}

void CameraController::ProcessMouseMovement(float xoffset, float yoffset) {
    // Mouse look processing would be handled by updating camera rotation
    // This is a placeholder for future integration with window input system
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
    position_ = target - forward_ * glm::length(target - position_);
    view_matrix_ = glm::lookAt(position_, target, up);
    view_projection_matrix_ = projection_matrix_ * view_matrix_;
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
