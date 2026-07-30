#pragma once

#include <algorithm>
#include <cstdint>

#include "leisure/core/camera.h"
#include "leisure/core/transform.h"
#include "leisure/scene/component.h"

namespace leisure {

/**
 * @brief Scene-node camera component that derives view state from Transform.
 */
class CameraComponent : public Component {
public:
    /** Creates a component with default or caller-provided camera settings. */
    CameraComponent() = default;
    explicit CameraComponent(const Camera::Config& config)
        : config_(config) {}

    ComponentTypeId GetComponentTypeId() const noexcept override {
        return ::leisure::GetComponentTypeId<CameraComponent>();
    }

    /** Returns mutable/read-only camera settings. */
    Camera::Config& GetConfig() { return config_; }
    const Camera::Config& GetConfig() const { return config_; }
    void SetConfig(const Camera::Config& config) { config_ = config; }

    /** Controls automatic aspect ratio from render-target dimensions. */
    void SetAutoAspectRatio(bool enabled) { auto_aspect_ratio_ = enabled; }
    bool IsAutoAspectRatioEnabled() const { return auto_aspect_ratio_; }

    /** Configures a perspective projection. */
    void SetPerspective(float fov, float aspect_ratio,
                        float near_plane, float far_plane) {
        config_.type = CameraType::Perspective;
        config_.fov = fov;
        config_.aspect_ratio = aspect_ratio;
        config_.near_plane = near_plane;
        config_.far_plane = far_plane;
    }

    /** Configures an orthographic projection. */
    void SetOrthographic(float ortho_size, float aspect_ratio,
                         float near_plane, float far_plane) {
        config_.type = CameraType::Orthographic;
        config_.ortho_size = ortho_size;
        config_.aspect_ratio = aspect_ratio;
        config_.near_plane = near_plane;
        config_.far_plane = far_plane;
    }

    /** Sets or returns the normalized render viewport. */
    void SetViewport(const RenderViewport& viewport) {
        config_.viewport = viewport;
    }
    const RenderViewport& GetViewport() const { return config_.viewport; }

    /** Sets or returns the rendered scene-layer mask. */
    void SetLayerMask(LayerMask layer_mask) {
        config_.layer_mask = layer_mask;
    }
    LayerMask GetLayerMask() const { return config_.layer_mask; }
    void SetCullingMask(LayerMask layer_mask) { SetLayerMask(layer_mask); }
    LayerMask GetCullingMask() const { return GetLayerMask(); }

    /** Builds a RenderView from node world transform and target dimensions. */
    RenderView CreateRenderView(const Transform& transform,
                                uint32_t render_width,
                                uint32_t render_height,
                                float time = 0.0f) const {
        Camera::Config config = config_;
        if (auto_aspect_ratio_) {
            const uint32_t safe_width = std::max(1u, render_width);
            const uint32_t safe_height = std::max(1u, render_height);
            config.aspect_ratio =
                static_cast<float>(safe_width) /
                static_cast<float>(safe_height);
        }

        const Vec3 position = transform.GetWorldPosition();
        const Quat rotation = transform.GetWorldRotation();
        const Vec3 forward = Normalize(
            rotation * Vec3(0.0f, 0.0f, -1.0f));
        const Vec3 up = Normalize(rotation * Vec3(0.0f, 1.0f, 0.0f));
        const Mat4 view_matrix =
            LookAt(position, position + forward, up);

        Mat4 projection_matrix(1.0f);
        if (config.type == CameraType::Perspective) {
            projection_matrix = Perspective(
                config.fov, config.aspect_ratio,
                config.near_plane, config.far_plane);
        } else {
            const float half_size = config.ortho_size * 0.5f;
            projection_matrix = Ortho(
                -half_size * config.aspect_ratio,
                half_size * config.aspect_ratio,
                -half_size, half_size,
                config.near_plane, config.far_plane);
        }

        RenderView view;
        view.frame.view = view_matrix;
        view.frame.projection = projection_matrix;
        view.frame.view_proj = projection_matrix * view_matrix;
        view.frame.camera_pos = position;
        view.frame.time = time;
        view.viewport = config.viewport;
        view.layer_mask = config.layer_mask;
        return view;
    }

private:
    Camera::Config config_;
    bool auto_aspect_ratio_ = true;
};

}  // namespace leisure
