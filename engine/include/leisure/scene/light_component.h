#pragma once

#include "leisure/core/transform.h"
#include "leisure/render/frame_data.h"
#include "leisure/scene/component.h"

namespace leisure {

/** Light representation extracted by LightComponent. */
enum class LightComponentType {
    Ambient,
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
    /** Creates a light component of the requested type. */
    explicit LightComponent(
        LightComponentType type = LightComponentType::Point)
        : type_(type) {}

    ComponentTypeId GetComponentTypeId() const noexcept override {
        return ::leisure::GetComponentTypeId<LightComponent>();
    }

    /** Changes or returns the active light type. */
    void SetType(LightComponentType type) { type_ = type; }
    LightComponentType GetType() const { return type_; }

    /** Controls whether node position/orientation overrides stored values. */
    void SetUseNodeTransform(bool use_node_transform) {
        use_node_transform_ = use_node_transform;
    }
    bool UsesNodeTransform() const { return use_node_transform_; }

    /** Returns typed mutable/read-only light parameter storage. */
    AmbientLight& Ambient() { return ambient_; }
    const AmbientLight& Ambient() const { return ambient_; }

    DirectionalLight& Directional() { return directional_; }
    const DirectionalLight& Directional() const { return directional_; }

    PointLight& Point() { return point_; }
    const PointLight& Point() const { return point_; }

    SpotLight& Spot() { return spot_; }
    const SpotLight& Spot() const { return spot_; }

    AreaLight& Area() { return area_; }
    const AreaLight& Area() const { return area_; }

    /** Applies one color to all typed light representations. */
    void SetColor(const Vec3& color) {
        ambient_.color = color;
        directional_.color = color;
        point_.color = color;
        spot_.color = color;
        area_.color = color;
    }

    /** Applies one intensity to all typed light representations. */
    void SetIntensity(float intensity) {
        ambient_.intensity = intensity;
        directional_.intensity = intensity;
        point_.intensity = intensity;
        spot_.intensity = intensity;
        area_.intensity = intensity;
    }

    /** Sets explicit direction and disables transform-derived direction. */
    void SetDirection(const Vec3& direction) {
        Vec3 normalized_direction = direction;
        if (Length(normalized_direction) > 0.0001f) {
            normalized_direction = Normalize(normalized_direction);
        }
        directional_.direction = normalized_direction;
        spot_.direction = normalized_direction;
        area_.direction = normalized_direction;
        use_node_transform_ = false;
    }

    /** Sets explicit position and disables transform-derived position. */
    void SetPosition(const Vec3& position) {
        point_.position = position;
        spot_.position = position;
        area_.position = position;
        use_node_transform_ = false;
    }

    /** Applies attenuation range to point, spot, and area lights. */
    void SetRange(float range) {
        point_.range = range;
        spot_.range = range;
        area_.range = range;
    }

    /** Sets spot inner and outer cone angles in radians. */
    void SetSpotConeAngles(float inner_angle, float outer_angle) {
        spot_.inner_cone_angle = inner_angle;
        spot_.outer_cone_angle = outer_angle;
    }

    void SetAreaShape(AreaLightShape shape) { area_.shape = shape; }

    void SetAreaSize(float width, float height) {
        area_.width = width;
        area_.height = height;
    }

    void SetAreaUp(const Vec3& up) {
        if (Length(up) > 0.0001f) {
            area_.up = Normalize(up);
        }
        use_node_transform_ = false;
    }

    /** Enables local shadows for point, spot, and area lights. */
    void SetCastsShadow(bool casts_shadow) {
        point_.casts_shadow = casts_shadow;
        spot_.casts_shadow = casts_shadow;
        area_.casts_shadow = casts_shadow;
    }

    void SetShadowBias(float bias) {
        point_.shadow_bias = bias;
        spot_.shadow_bias = bias;
        area_.shadow_bias = bias;
    }

    /** Appends the active typed light to extracted RenderFrameData. */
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
        case LightComponentType::Ambient:
            frame_data->ambient = ambient_;
            break;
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
    AmbientLight ambient_;
    DirectionalLight directional_;
    PointLight point_;
    SpotLight spot_;
    AreaLight area_;
};

}  // namespace leisure
