#include <leisure/ui/overlay_ui.h>

#include <algorithm>

namespace leisure {
namespace {

UIRect MakeAnchoredRect(Vec2 position, Vec2 size, UIAnchor anchor) {
    Vec2 min = position;
    switch (anchor) {
        case UIAnchor::TopCenter:
            min.x -= size.x * 0.5f;
            break;
        case UIAnchor::TopRight:
            min.x -= size.x;
            break;
        case UIAnchor::Center:
            min -= size * 0.5f;
            break;
        case UIAnchor::BottomLeft:
            min.y -= size.y;
            break;
        case UIAnchor::BottomCenter:
            min.x -= size.x * 0.5f;
            min.y -= size.y;
            break;
        case UIAnchor::BottomRight:
            min.x -= size.x;
            min.y -= size.y;
            break;
        case UIAnchor::TopLeft:
        default:
            break;
    }
    return {min, min + size};
}

Vec2 AnchorMinInRect(const UIRect& rect, Vec2 size, UIAnchor anchor) {
    Vec2 min = rect.min;
    const Vec2 available = rect.max - rect.min;
    switch (anchor) {
        case UIAnchor::TopCenter:
            min.x += (available.x - size.x) * 0.5f;
            break;
        case UIAnchor::TopRight:
            min.x += available.x - size.x;
            break;
        case UIAnchor::Center:
            min += (available - size) * 0.5f;
            break;
        case UIAnchor::BottomLeft:
            min.y += available.y - size.y;
            break;
        case UIAnchor::BottomCenter:
            min.x += (available.x - size.x) * 0.5f;
            min.y += available.y - size.y;
            break;
        case UIAnchor::BottomRight:
            min += available - size;
            break;
        case UIAnchor::TopLeft:
        default:
            break;
    }
    return min;
}

float Saturate(float value) {
    return std::clamp(value, 0.0f, 1.0f);
}

float MainAxisSize(Vec2 size, OverlayLayoutDirection direction) {
    return direction == OverlayLayoutDirection::Horizontal ? size.x : size.y;
}

float CrossAxisSize(Vec2 size, OverlayLayoutDirection direction) {
    return direction == OverlayLayoutDirection::Horizontal ? size.y : size.x;
}

Vec2 MakeLayoutSize(
    float main_size, float cross_size, OverlayLayoutDirection direction) {
    return direction == OverlayLayoutDirection::Horizontal ?
        Vec2(main_size, cross_size) : Vec2(cross_size, main_size);
}

const FrameParams& SelectOverlayFrame(
    const RenderFrameData& frame_data, RenderViewport* viewport) {
    if (!frame_data.views.empty()) {
        if (viewport) {
            *viewport = frame_data.views.front().viewport;
        }
        return frame_data.views.front().frame;
    }
    if (viewport) {
        *viewport = {};
    }
    return frame_data.frame;
}

}  // namespace

WorldToScreenResult OverlayUI::WorldToScreen(
    const Vec3& world_position, const RenderFrameData& frame_data) const {
    RenderViewport viewport;
    const FrameParams& frame = SelectOverlayFrame(frame_data, &viewport);
    return WorldToScreen(world_position, frame, viewport);
}

void OverlayUI::Polyline(
    std::span<const Vec2> points, const UIColor& color, float thickness) {
    if (points.size() < 2) {
        return;
    }
    for (size_t i = 1; i < points.size(); ++i) {
        Line(points[i - 1], points[i], color, thickness);
    }
}

bool OverlayUI::WorldLine(
    const Vec3& start, const Vec3& end, const FrameParams& frame,
    const UIColor& color, float thickness, const RenderViewport& viewport) {
    const WorldToScreenResult screen_start =
        WorldToScreen(start, frame, viewport);
    const WorldToScreenResult screen_end =
        WorldToScreen(end, frame, viewport);
    if (!screen_start.visible || !screen_end.visible) {
        return false;
    }

    Line(screen_start.position, screen_end.position, color, thickness);
    return true;
}

bool OverlayUI::WorldLine(
    const Vec3& start, const Vec3& end,
    const RenderFrameData& frame_data,
    const UIColor& color, float thickness) {
    RenderViewport viewport;
    const FrameParams& frame = SelectOverlayFrame(frame_data, &viewport);
    return WorldLine(start, end, frame, color, thickness, viewport);
}

bool OverlayUI::WorldPolyline(
    std::span<const Vec3> points, const FrameParams& frame,
    const UIColor& color, float thickness, const RenderViewport& viewport) {
    if (points.size() < 2) {
        return false;
    }

    bool drew_any = false;
    for (size_t i = 1; i < points.size(); ++i) {
        drew_any |= WorldLine(
            points[i - 1], points[i], frame, color, thickness, viewport);
    }
    return drew_any;
}

bool OverlayUI::WorldPolyline(
    std::span<const Vec3> points, const RenderFrameData& frame_data,
    const UIColor& color, float thickness) {
    RenderViewport viewport;
    const FrameParams& frame = SelectOverlayFrame(frame_data, &viewport);
    return WorldPolyline(points, frame, color, thickness, viewport);
}

void OverlayUI::Panel(
    const UIRect& rect, const OverlayPanelStyle& style) {
    RectFilled(rect, style.background, style.radius);
    if (style.border.a > 0.0f && style.border_thickness > 0.0f) {
        RectOutline(
            rect, style.border, style.border_thickness, style.radius);
    }
}

void OverlayUI::ProgressBar(
    const UIRect& rect, float value,
    const OverlayProgressBarStyle& style) {
    const float fill_value = Saturate(value);
    RectFilled(rect, style.background, style.radius);

    if (fill_value > 0.0f) {
        UIRect fill_rect = rect;
        fill_rect.max.x =
            rect.min.x + (rect.max.x - rect.min.x) * fill_value;
        RectFilled(fill_rect, style.fill, style.radius);
    }

    if (style.border.a > 0.0f && style.border_thickness > 0.0f) {
        RectOutline(
            rect, style.border, style.border_thickness, style.radius);
    }
}

void OverlayUI::SegmentedProgressBar(
    const UIRect& rect, float value, uint32_t segment_count,
    const OverlayProgressBarStyle& style) {
    if (segment_count == 0) {
        return;
    }
    if (segment_count == 1) {
        ProgressBar(rect, value, style);
        return;
    }

    const float width = rect.max.x - rect.min.x;
    const float height = rect.max.y - rect.min.y;
    if (width <= 0.0f || height <= 0.0f) {
        return;
    }

    const float fill_value = Saturate(value);
    const float requested_gap = std::max(0.0f, style.segment_gap);
    const float max_gap =
        width / static_cast<float>(segment_count - 1) * 0.5f;
    const float gap = std::min(requested_gap, max_gap);
    const float segment_width =
        (width - gap * static_cast<float>(segment_count - 1)) /
        static_cast<float>(segment_count);

    for (uint32_t segment = 0; segment < segment_count; ++segment) {
        const float x0 =
            rect.min.x + static_cast<float>(segment) *
                (segment_width + gap);
        const UIRect segment_rect = {
            Vec2(x0, rect.min.y),
            Vec2(x0 + segment_width, rect.max.y),
        };
        const float segment_start =
            static_cast<float>(segment) /
            static_cast<float>(segment_count);
        const float segment_end =
            static_cast<float>(segment + 1) /
            static_cast<float>(segment_count);
        const float segment_value =
            Saturate((fill_value - segment_start) /
                     (segment_end - segment_start));

        RectFilled(segment_rect, style.background, style.radius);
        if (segment_value > 0.0f) {
            UIRect fill_rect = segment_rect;
            fill_rect.max.x =
                fill_rect.min.x +
                (fill_rect.max.x - fill_rect.min.x) * segment_value;
            RectFilled(fill_rect, style.fill, style.radius);
        }
    }

    if (style.border.a > 0.0f && style.border_thickness > 0.0f) {
        RectOutline(
            rect, style.border, style.border_thickness, style.radius);
    }
}

Vec2 OverlayUI::MeasureLabel(
    std::string_view text, const OverlayLabelStyle& style) const {
    if (text.empty()) {
        return Vec2(0.0f);
    }
    return MeasureText(text, style.text) + style.padding * 2.0f;
}

void OverlayUI::Label(
    Vec2 position, std::string_view text,
    const OverlayLabelStyle& style, UIAnchor anchor) {
    if (text.empty()) {
        return;
    }

    const Vec2 size = MeasureLabel(text, style);
    const UIRect rect = MakeAnchoredRect(position, size, anchor);
    Label(rect, text, style, UIAnchor::TopLeft);
}

void OverlayUI::Label(
    const UIRect& rect, std::string_view text,
    const OverlayLabelStyle& style, UIAnchor text_anchor) {
    if (text.empty() || rect.max.x <= rect.min.x ||
        rect.max.y <= rect.min.y) {
        return;
    }

    RectFilled(rect, style.background, style.radius);
    if (style.border.a > 0.0f && style.border_thickness > 0.0f) {
        RectOutline(
            rect, style.border, style.border_thickness, style.radius);
    }

    UIRect text_rect = {
        rect.min + style.padding,
        rect.max - style.padding,
    };
    if (text_rect.max.x <= text_rect.min.x ||
        text_rect.max.y <= text_rect.min.y) {
        return;
    }

    const Vec2 text_size = MeasureText(text, style.text);
    const Vec2 position =
        AnchorMinInRect(text_rect, text_size, text_anchor);
    Text(position, text, style.text);
}

OverlayLayoutResult OverlayUI::MeasureLinearLayout(
    std::span<const OverlayLayoutItem> items,
    const OverlayLinearLayoutStyle& style) const {
    OverlayLayoutResult result;
    result.item_count = static_cast<uint32_t>(items.size());

    const OverlayLayoutDirection direction = style.direction;
    float main_size = 0.0f;
    float cross_size = 0.0f;
    for (size_t i = 0; i < items.size(); ++i) {
        const Vec2 item_size = Max(items[i].size, Vec2(0.0f));
        if (i > 0) {
            main_size += std::max(0.0f, style.gap);
        }
        main_size += MainAxisSize(item_size, direction);
        cross_size =
            std::max(cross_size, CrossAxisSize(item_size, direction));
    }

    const float padding_main =
        style.direction == OverlayLayoutDirection::Horizontal ?
            style.padding.x * 2.0f : style.padding.y * 2.0f;
    const float padding_cross =
        style.direction == OverlayLayoutDirection::Horizontal ?
            style.padding.y * 2.0f : style.padding.x * 2.0f;
    result.required_size = MakeLayoutSize(
        main_size + padding_main, cross_size + padding_cross, direction);
    result.used_rect = {Vec2(0.0f), result.required_size};
    return result;
}

OverlayLayoutResult OverlayUI::LinearLayout(
    const UIRect& rect, std::span<const OverlayLayoutItem> items,
    std::span<UIRect> output_rects,
    const OverlayLinearLayoutStyle& style) const {
    OverlayLayoutResult result = MeasureLinearLayout(items, style);
    const size_t count = std::min(items.size(), output_rects.size());
    result.item_count = static_cast<uint32_t>(count);
    result.used_rect = {};
    if (count == 0 || rect.max.x <= rect.min.x ||
        rect.max.y <= rect.min.y) {
        return result;
    }

    const OverlayLayoutDirection direction = style.direction;
    const Vec2 padding = Max(style.padding, Vec2(0.0f));
    const float gap = std::max(0.0f, style.gap);
    const UIRect content_rect = {
        rect.min + padding,
        rect.max - padding,
    };
    const Vec2 content_size =
        Max(content_rect.max - content_rect.min, Vec2(0.0f));
    const float content_main = MainAxisSize(content_size, direction);
    const float content_cross = CrossAxisSize(content_size, direction);

    float cursor = direction == OverlayLayoutDirection::Horizontal ?
        content_rect.min.x : content_rect.min.y;
    bool has_used_rect = false;
    float used_main = 0.0f;
    float max_cross = 0.0f;

    for (size_t i = 0; i < count; ++i) {
        Vec2 item_size = Max(items[i].size, Vec2(0.0f));
        float item_main = MainAxisSize(item_size, direction);
        float item_cross = CrossAxisSize(item_size, direction);
        if (style.alignment == OverlayLayoutAlignment::Stretch) {
            item_cross = content_cross;
            item_size = MakeLayoutSize(item_main, item_cross, direction);
        }

        float cross_offset = 0.0f;
        switch (style.alignment) {
            case OverlayLayoutAlignment::Center:
                cross_offset = (content_cross - item_cross) * 0.5f;
                break;
            case OverlayLayoutAlignment::End:
                cross_offset = content_cross - item_cross;
                break;
            case OverlayLayoutAlignment::Stretch:
            case OverlayLayoutAlignment::Start:
            default:
                break;
        }

        UIRect item_rect;
        if (direction == OverlayLayoutDirection::Horizontal) {
            item_rect.min = Vec2(cursor, content_rect.min.y + cross_offset);
            item_rect.max = item_rect.min + item_size;
        } else {
            item_rect.min = Vec2(content_rect.min.x + cross_offset, cursor);
            item_rect.max = item_rect.min + item_size;
        }

        output_rects[i] = item_rect;
        if (!has_used_rect) {
            result.used_rect = item_rect;
            has_used_rect = true;
        } else {
            result.used_rect.min = Min(result.used_rect.min, item_rect.min);
            result.used_rect.max = Max(result.used_rect.max, item_rect.max);
        }

        cursor += item_main + gap;
        used_main += item_main + (i > 0 ? gap : 0.0f);
        max_cross = std::max(max_cross, item_cross);
    }

    result.overflow =
        used_main > content_main + 0.001f ||
        max_cross > content_cross + 0.001f ||
        items.size() > output_rects.size();
    return result;
}

bool OverlayUI::WorldLabel(
    const Vec3& world_position, const FrameParams& frame,
    std::string_view text, const OverlayLabelStyle& style,
    Vec2 screen_offset, UIAnchor anchor,
    const RenderViewport& viewport) {
    const WorldToScreenResult screen =
        WorldToScreen(world_position, frame, viewport);
    if (!screen.visible) {
        return false;
    }

    Label(screen.position + screen_offset, text, style, anchor);
    return true;
}

bool OverlayUI::WorldLabel(
    const Vec3& world_position, const RenderFrameData& frame_data,
    std::string_view text, const OverlayLabelStyle& style,
    Vec2 screen_offset, UIAnchor anchor) {
    RenderViewport viewport;
    const FrameParams& frame = SelectOverlayFrame(frame_data, &viewport);
    return WorldLabel(
        world_position, frame, text, style, screen_offset, anchor, viewport);
}

bool OverlayUI::WorldProgressBar(
    const Vec3& world_position, const FrameParams& frame,
    Vec2 size, float value, const OverlayProgressBarStyle& style,
    Vec2 screen_offset, UIAnchor anchor,
    const RenderViewport& viewport) {
    const WorldToScreenResult screen =
        WorldToScreen(world_position, frame, viewport);
    if (!screen.visible) {
        return false;
    }

    const UIRect rect =
        MakeAnchoredRect(screen.position + screen_offset, size, anchor);
    ProgressBar(rect, value, style);
    return true;
}

bool OverlayUI::WorldProgressBar(
    const Vec3& world_position, const RenderFrameData& frame_data,
    Vec2 size, float value, const OverlayProgressBarStyle& style,
    Vec2 screen_offset, UIAnchor anchor) {
    RenderViewport viewport;
    const FrameParams& frame = SelectOverlayFrame(frame_data, &viewport);
    return WorldProgressBar(
        world_position, frame, size, value, style, screen_offset, anchor,
        viewport);
}

}  // namespace leisure
