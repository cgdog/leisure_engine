#pragma once

#include "leisure/core/transform.h"
#include "leisure/render/frame_data.h"
#include "leisure/scene/component.h"

namespace leisure {

enum class LightComponentType {
    Directional,
    Point,
    Spot,
    Area,
};

/**
 * @brief Scene-node light component extracted into RenderFrameData.
 */
class LightComponent : public Component {
public:
    explicit LightComponent(
        LightComponentType type = LightComponentType::Point)
        : type_(type) {}

    void SetType(LightComponentType type) { type_ = type; }
    LightComponentType GetType() const { return type_; }

    void SetUseNodeTransform(bool use_node_transform) {
        use_node_transform_ = use_node_transform;
    }
    bool UsesNodeTransform() const { return use_node_transform_; }

    DirectionalLight& Directional() { return directional_; }
    const DirectionalLight& Directional() const { return directional_; }

    PointLight& Point() { return point_; }
    const PointLight& Point() const { return point_; }

    SpotLight& Spot() { return spot_; }
    const SpotLight& Spot() const { return spot_; }

    AreaLight& Area() { return area_; }
    const AreaLight& Area() const { return area_; }

    void SetColor(const Vec3& color) {
        directional_.color = color;
        point_.color = color;
        spot_.color = color;
        area_.color = color;
    }

    void SetIntensity(float intensity) {
        directional_.intensity = intensity;
        point_.intensity = intensity;
        spot_.intensity = intensity;
        area_.intensity = intensity;
    }

    void AppendToFrameData(
        const Transform& transform, RenderFrameData* frame_data) const {
        if (!frame_data || !IsEnabled()) {
            return;
        }

        const Vec3 position = transform.GetWorldPosition();
        const Quat rotation = transform.GetWorldRotation();
        const Vec3 forward = Normalize(
            rotation * Vec3(0.0f, 0.0f, -1.0f));
        const Vec3 up = Normalize(rotation * Vec3(0.0f, 1.0f, 0.0f));

        switch (type_) {
        case LightComponentType::Directional: {
            DirectionalLight light = directional_;
            if (use_node_transform_) {
                light.direction = forward;
            }
            frame_data->directional_lights.push_back(light);
            break;
        }
        case LightComponentType::Point: {
            PointLight light = point_;
            if (use_node_transform_) {
                light.position = position;
            }
            frame_data->point_lights.push_back(light);
            break;
        }
        case LightComponentType::Spot: {
            SpotLight light = spot_;
            if (use_node_transform_) {
                light.position = position;
                light.direction = forward;
            }
            frame_data->spot_lights.push_back(light);
            break;
        }
        case LightComponentType::Area: {
            AreaLight light = area_;
            if (use_node_transform_) {
                light.position = position;
                light.direction = forward;
                light.up = up;
            }
            frame_data->area_lights.push_back(light);
            break;
        }
        }
    }

private:
    LightComponentType type_ = LightComponentType::Point;
    bool use_node_transform_ = true;
    DirectionalLight directional_;
    PointLight point_;
    SpotLight spot_;
    AreaLight area_;
};

}  // namespace leisure
