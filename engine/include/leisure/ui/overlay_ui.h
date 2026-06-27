#pragma once

#include <cstdint>
#include <string_view>

#include <leisure/math/math.h>
#include <leisure/render/frame_data.h>
#include <leisure/render/handles.h>

namespace leisure {

struct UIRect {
    Vec2 min = Vec2(0.0f);
    Vec2 max = Vec2(0.0f);
};

struct UIColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    Vec4 ToVec4() const { return Vec4(r, g, b, a); }
};

enum class UIAnchor : uint8_t {
    TopLeft,
    TopCenter,
    TopRight,
    Center,
    BottomLeft,
    BottomCenter,
    BottomRight,
};

using OverlayFontHandle = uint32_t;
inline constexpr OverlayFontHandle INVALID_OVERLAY_FONT = 0;

struct OverlayTextStyle {
    OverlayFontHandle font = INVALID_OVERLAY_FONT;
    float size = 16.0f;
    UIColor color = {};
    UIColor outline_color = {0.0f, 0.0f, 0.0f, 1.0f};
    float outline_width = 0.0f;
};

struct WorldToScreenResult {
    Vec2 position = Vec2(0.0f);
    float depth = 0.0f;
    bool visible = false;
};

class OverlayUI {
public:
    virtual ~OverlayUI() = default;

    virtual Vec2 GetDisplaySize() const = 0;
    virtual float GetDPIScale() const = 0;

    virtual WorldToScreenResult WorldToScreen(
        const Vec3& world_position,
        const FrameParams& frame,
        const RenderViewport& viewport = {}) const = 0;

    virtual void RectFilled(
        const UIRect& rect, const UIColor& color,
        float radius = 0.0f) = 0;
    virtual void RectOutline(
        const UIRect& rect, const UIColor& color,
        float thickness = 1.0f,
        float radius = 0.0f) = 0;
    virtual void Image(
        TextureHandle texture, const UIRect& rect,
        const UIColor& tint = {}) = 0;
    virtual void Text(
        Vec2 position, std::string_view text,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft) = 0;
    virtual Vec2 MeasureText(
        std::string_view text,
        const OverlayTextStyle& style = {}) const = 0;
};

}  // namespace leisure
