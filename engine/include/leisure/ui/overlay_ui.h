#pragma once

#include <cstdint>
#include <span>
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

enum class OverlayEdge : uint8_t {
    Left,
    Top,
    Right,
    Bottom,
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

struct OverlayPanelStyle {
    UIColor background = {0.02f, 0.025f, 0.03f, 0.78f};
    UIColor border = {1.0f, 1.0f, 1.0f, 0.18f};
    float border_thickness = 1.0f;
    float radius = 0.0f;
};

struct OverlayProgressBarStyle {
    UIColor background = {0.03f, 0.035f, 0.04f, 0.86f};
    UIColor fill = {0.18f, 0.72f, 0.95f, 1.0f};
    UIColor border = {0.0f, 0.0f, 0.0f, 0.75f};
    float border_thickness = 1.0f;
    float radius = 0.0f;
    float segment_gap = 2.0f;
};

struct OverlayLabelStyle {
    OverlayTextStyle text = {};
    UIColor background = {0.02f, 0.025f, 0.03f, 0.78f};
    UIColor border = {1.0f, 1.0f, 1.0f, 0.16f};
    Vec2 padding = Vec2(8.0f, 4.0f);
    float border_thickness = 1.0f;
    float radius = 0.0f;
};

enum class OverlayLayoutDirection : uint8_t {
    Horizontal,
    Vertical,
};

enum class OverlayLayoutAlignment : uint8_t {
    Start,
    Center,
    End,
    Stretch,
};

struct OverlayLayoutItem {
    Vec2 size = Vec2(0.0f);
};

struct OverlayLinearLayoutStyle {
    OverlayLayoutDirection direction = OverlayLayoutDirection::Horizontal;
    Vec2 padding = Vec2(0.0f);
    float gap = 0.0f;
    OverlayLayoutAlignment alignment = OverlayLayoutAlignment::Start;
};

struct OverlayFlowLayoutStyle {
    OverlayLayoutDirection direction = OverlayLayoutDirection::Horizontal;
    Vec2 padding = Vec2(0.0f);
    Vec2 gap = Vec2(0.0f);
    OverlayLayoutAlignment main_alignment = OverlayLayoutAlignment::Start;
    OverlayLayoutAlignment cross_alignment = OverlayLayoutAlignment::Start;
    bool wrap = true;
};

struct OverlayLayoutResult {
    UIRect used_rect = {};
    Vec2 required_size = Vec2(0.0f);
    uint32_t item_count = 0;
    uint32_t line_count = 0;
    bool overflow = false;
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
    UIRect GetDisplayRect() const;
    UIRect GetSafeArea(Vec2 margin) const;
    UIRect InsetRect(const UIRect& rect, Vec2 inset) const;
    UIRect AnchorRect(
        const UIRect& bounds, Vec2 size, UIAnchor anchor) const;
    UIRect ClampRectToBounds(
        const UIRect& rect, const UIRect& bounds) const;
    UIRect ReserveArea(
        UIRect* available, OverlayEdge edge, float size,
        float gap = 0.0f) const;

    virtual WorldToScreenResult WorldToScreen(
        const Vec3& world_position,
        const FrameParams& frame,
        const RenderViewport& viewport = {}) const = 0;
    WorldToScreenResult WorldToScreen(
        const Vec3& world_position,
        const RenderFrameData& frame_data) const;

    virtual void RectFilled(
        const UIRect& rect, const UIColor& color,
        float radius = 0.0f) = 0;
    virtual void RectOutline(
        const UIRect& rect, const UIColor& color,
        float thickness = 1.0f,
        float radius = 0.0f) = 0;
    virtual void Line(
        Vec2 start, Vec2 end, const UIColor& color,
        float thickness = 1.0f) = 0;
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
    virtual float MeasureLineHeight(
        const OverlayTextStyle& style = {}) const = 0;
    OverlayTextStyle FitTextToWidth(
        std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        float min_size = 10.0f) const;
    Vec2 MeasureTextWrapped(
        std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        float line_gap = 0.0f) const;
    void TextFitted(
        Vec2 position, std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft,
        float min_size = 10.0f);
    void TextWrapped(
        Vec2 position, std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft,
        float line_gap = 0.0f);

    void Polyline(
        std::span<const Vec2> points, const UIColor& color,
        float thickness = 1.0f);
    bool WorldLine(
        const Vec3& start, const Vec3& end, const FrameParams& frame,
        const UIColor& color, float thickness = 1.0f,
        const RenderViewport& viewport = {});
    bool WorldLine(
        const Vec3& start, const Vec3& end,
        const RenderFrameData& frame_data,
        const UIColor& color, float thickness = 1.0f);
    bool WorldPolyline(
        std::span<const Vec3> points, const FrameParams& frame,
        const UIColor& color, float thickness = 1.0f,
        const RenderViewport& viewport = {});
    bool WorldPolyline(
        std::span<const Vec3> points, const RenderFrameData& frame_data,
        const UIColor& color, float thickness = 1.0f);

    void Panel(
        const UIRect& rect, const OverlayPanelStyle& style = {});
    void ProgressBar(
        const UIRect& rect, float value,
        const OverlayProgressBarStyle& style = {});
    void SegmentedProgressBar(
        const UIRect& rect, float value, uint32_t segment_count,
        const OverlayProgressBarStyle& style = {});
    Vec2 MeasureLabel(
        std::string_view text,
        const OverlayLabelStyle& style = {}) const;
    Vec2 MeasureLabelWrapped(
        std::string_view text, float max_text_width,
        const OverlayLabelStyle& style = {},
        float line_gap = 0.0f) const;
    void Label(
        Vec2 position, std::string_view text,
        const OverlayLabelStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft);
    void Label(
        const UIRect& rect, std::string_view text,
        const OverlayLabelStyle& style = {},
        UIAnchor text_anchor = UIAnchor::Center);
    void LabelWrapped(
        const UIRect& rect, std::string_view text,
        const OverlayLabelStyle& style = {},
        UIAnchor text_anchor = UIAnchor::TopLeft,
        float line_gap = 0.0f);
    OverlayLayoutResult MeasureLinearLayout(
        std::span<const OverlayLayoutItem> items,
        const OverlayLinearLayoutStyle& style = {}) const;
    OverlayLayoutResult LinearLayout(
        const UIRect& rect,
        std::span<const OverlayLayoutItem> items,
        std::span<UIRect> output_rects,
        const OverlayLinearLayoutStyle& style = {}) const;
    OverlayLayoutResult MeasureFlowLayout(
        Vec2 max_size,
        std::span<const OverlayLayoutItem> items,
        const OverlayFlowLayoutStyle& style = {}) const;
    OverlayLayoutResult FlowLayout(
        const UIRect& rect,
        std::span<const OverlayLayoutItem> items,
        std::span<UIRect> output_rects,
        const OverlayFlowLayoutStyle& style = {}) const;
    bool WorldLabel(
        const Vec3& world_position, const FrameParams& frame,
        std::string_view text, const OverlayLabelStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::BottomCenter,
        const RenderViewport& viewport = {});
    bool WorldLabel(
        const Vec3& world_position, const RenderFrameData& frame_data,
        std::string_view text, const OverlayLabelStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::BottomCenter);
    bool WorldProgressBar(
        const Vec3& world_position, const FrameParams& frame,
        Vec2 size, float value,
        const OverlayProgressBarStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::Center,
        const RenderViewport& viewport = {});
    bool WorldProgressBar(
        const Vec3& world_position, const RenderFrameData& frame_data,
        Vec2 size, float value,
        const OverlayProgressBarStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::Center);
};

}  // namespace leisure
