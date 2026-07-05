#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <cctype>
#include <limits>
#include <vector>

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
        case UIAnchor::CenterLeft:
            min.y -= size.y * 0.5f;
            break;
        case UIAnchor::Center:
            min -= size * 0.5f;
            break;
        case UIAnchor::CenterRight:
            min.x -= size.x;
            min.y -= size.y * 0.5f;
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
        case UIAnchor::CenterLeft:
            min.y += (available.y - size.y) * 0.5f;
            break;
        case UIAnchor::Center:
            min += (available - size) * 0.5f;
            break;
        case UIAnchor::CenterRight:
            min.x += available.x - size.x;
            min.y += (available.y - size.y) * 0.5f;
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

Vec2 AnchorPositionInRect(const UIRect& rect, UIAnchor anchor) {
    switch (anchor) {
        case UIAnchor::TopCenter:
            return Vec2((rect.min.x + rect.max.x) * 0.5f, rect.min.y);
        case UIAnchor::TopRight:
            return Vec2(rect.max.x, rect.min.y);
        case UIAnchor::CenterLeft:
            return Vec2(rect.min.x, (rect.min.y + rect.max.y) * 0.5f);
        case UIAnchor::Center:
            return (rect.min + rect.max) * 0.5f;
        case UIAnchor::CenterRight:
            return Vec2(rect.max.x, (rect.min.y + rect.max.y) * 0.5f);
        case UIAnchor::BottomLeft:
            return Vec2(rect.min.x, rect.max.y);
        case UIAnchor::BottomCenter:
            return Vec2((rect.min.x + rect.max.x) * 0.5f, rect.max.y);
        case UIAnchor::BottomRight:
            return rect.max;
        case UIAnchor::TopLeft:
        default:
            return rect.min;
    }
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

Vec2 MakeLayoutOffset(
    float main_offset, float cross_offset,
    OverlayLayoutDirection direction) {
    return direction == OverlayLayoutDirection::Horizontal ?
        Vec2(main_offset, cross_offset) :
        Vec2(cross_offset, main_offset);
}

float AlignmentOffset(
    float available, float used, OverlayLayoutAlignment alignment) {
    switch (alignment) {
        case OverlayLayoutAlignment::Center:
            return (available - used) * 0.5f;
        case OverlayLayoutAlignment::End:
            return available - used;
        case OverlayLayoutAlignment::Stretch:
        case OverlayLayoutAlignment::Start:
        default:
            return 0.0f;
    }
}

Vec2 RectSize(const UIRect& rect) {
    return Max(rect.max - rect.min, Vec2(0.0f));
}

UIRect UnionRect(const UIRect& a, const UIRect& b) {
    return {Min(a.min, b.min), Max(a.max, b.max)};
}

bool IsAsciiBreakSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

size_t NextUtf8Boundary(std::string_view text, size_t index) {
    if (index >= text.size()) {
        return text.size();
    }

    const unsigned char first =
        static_cast<unsigned char>(text[index]);
    size_t length = 1;
    if ((first & 0x80) == 0x00) {
        length = 1;
    } else if ((first & 0xE0) == 0xC0) {
        length = 2;
    } else if ((first & 0xF0) == 0xE0) {
        length = 3;
    } else if ((first & 0xF8) == 0xF0) {
        length = 4;
    }

    return std::min(text.size(), index + length);
}

size_t SkipLeadingBreakSpaces(std::string_view text, size_t index) {
    while (index < text.size() && IsAsciiBreakSpace(text[index])) {
        ++index;
    }
    return index;
}

size_t TrimTrailingBreakSpaces(
    std::string_view text, size_t start, size_t end) {
    end = std::min(end, text.size());
    while (end > start && IsAsciiBreakSpace(text[end - 1])) {
        --end;
    }
    return end;
}

float MeasuredLineHeight(
    const OverlayUI& ui, const OverlayTextStyle& style) {
    return std::max(1.0f, ui.MeasureLineHeight(style));
}

Vec2 MeasureTextLineLayout(
    const OverlayUI& ui, std::string_view text,
    const OverlayTextStyle& style) {
    if (text.empty()) {
        return Vec2(0.0f);
    }
    return Vec2(
        ui.MeasureText(text, style).x,
        MeasuredLineHeight(ui, style));
}

OverlayTextStyle FitTextToRect(
    const OverlayUI& ui, std::string_view text, Vec2 max_size,
    const OverlayTextStyle& style) {
    OverlayTextStyle fitted = style;
    if (text.empty() || max_size.x <= 0.0f || max_size.y <= 0.0f) {
        return fitted;
    }

    const Vec2 measured = MeasureTextLineLayout(ui, text, style);
    if (measured.x <= max_size.x && measured.y <= max_size.y) {
        return fitted;
    }

    float low = 1.0f;
    float high = std::max(1.0f, style.size);
    for (uint32_t i = 0; i < 12; ++i) {
        const float mid = (low + high) * 0.5f;
        fitted.size = mid;
        const Vec2 size = MeasureTextLineLayout(ui, text, fitted);
        if (size.x <= max_size.x && size.y <= max_size.y) {
            low = mid;
        } else {
            high = mid;
        }
    }
    fitted.size = low;
    return fitted;
}

std::vector<std::string_view> WrapTextLines(
    const OverlayUI& ui, std::string_view text, float max_width,
    const OverlayTextStyle& style) {
    std::vector<std::string_view> lines;
    if (text.empty()) {
        return lines;
    }
    if (max_width <= 0.0f) {
        lines.push_back(text);
        return lines;
    }

    constexpr size_t kNoBreak = std::numeric_limits<size_t>::max();
    size_t line_start = 0;
    size_t index = 0;
    size_t last_break = kNoBreak;
    size_t last_break_next = kNoBreak;

    auto push_line = [&](size_t start, size_t end) {
        end = TrimTrailingBreakSpaces(text, start, end);
        lines.push_back(text.substr(start, end - start));
    };

    auto reset_breaks = [&]() {
        last_break = kNoBreak;
        last_break_next = kNoBreak;
    };

    while (index < text.size()) {
        if (text[index] == '\n') {
            push_line(line_start, index);
            index += 1;
            line_start = index;
            reset_breaks();
            continue;
        }

        const size_t next = NextUtf8Boundary(text, index);
        if (IsAsciiBreakSpace(text[index])) {
            last_break = index;
            last_break_next = next;
        }

        const std::string_view candidate =
            text.substr(line_start, next - line_start);
        if (next > line_start &&
            ui.MeasureText(candidate, style).x > max_width) {
            if (last_break != kNoBreak && last_break > line_start) {
                push_line(line_start, last_break);
                line_start = SkipLeadingBreakSpaces(text, last_break_next);
                index = line_start;
                reset_breaks();
                continue;
            }

            if (index == line_start) {
                lines.push_back(text.substr(line_start, next - line_start));
                line_start = next;
                index = next;
            } else {
                push_line(line_start, index);
                line_start = index;
            }
            reset_breaks();
            continue;
        }

        index = next;
    }

    if (line_start < text.size() || text.back() == '\n') {
        push_line(line_start, text.size());
    }
    return lines;
}

Vec2 MeasureTextLinesLayout(
    const OverlayUI& ui, std::span<const std::string_view> lines,
    const OverlayTextStyle& style, float line_gap) {
    if (lines.empty()) {
        return Vec2(0.0f);
    }

    line_gap = std::max(0.0f, line_gap);
    const float line_height = MeasuredLineHeight(ui, style);
    float width = 0.0f;
    for (std::string_view line : lines) {
        width = std::max(width, ui.MeasureText(line, style).x);
    }
    const float height =
        static_cast<float>(lines.size()) * line_height +
        static_cast<float>(lines.size() - 1) * line_gap;
    return Vec2(width, height);
}

Vec2 MeasureWrappedTextLayout(
    const OverlayUI& ui, std::string_view text, float max_width,
    const OverlayTextStyle& style, float line_gap) {
    const std::vector<std::string_view> lines =
        WrapTextLines(ui, text, max_width, style);
    return MeasureTextLinesLayout(ui, lines, style, line_gap);
}

UIAnchor TopAlignedTextAnchor(UIAnchor anchor) {
    switch (anchor) {
        case UIAnchor::TopCenter:
        case UIAnchor::Center:
        case UIAnchor::BottomCenter:
            return UIAnchor::TopCenter;
        case UIAnchor::TopRight:
        case UIAnchor::CenterRight:
        case UIAnchor::BottomRight:
            return UIAnchor::TopRight;
        case UIAnchor::TopLeft:
        case UIAnchor::CenterLeft:
        case UIAnchor::BottomLeft:
        default:
            return UIAnchor::TopLeft;
    }
}

float HorizontalAnchorX(const UIRect& rect, UIAnchor anchor) {
    switch (anchor) {
        case UIAnchor::TopCenter:
        case UIAnchor::Center:
        case UIAnchor::BottomCenter:
            return (rect.min.x + rect.max.x) * 0.5f;
        case UIAnchor::TopRight:
        case UIAnchor::CenterRight:
        case UIAnchor::BottomRight:
            return rect.max.x;
        case UIAnchor::TopLeft:
        case UIAnchor::CenterLeft:
        case UIAnchor::BottomLeft:
        default:
            return rect.min.x;
    }
}

void DrawTextLineInLayoutBox(
    OverlayUI& ui, const UIRect& line_rect, std::string_view text,
    const OverlayTextStyle& style, UIAnchor anchor) {
    if (text.empty()) {
        return;
    }

    const float visible_height = ui.MeasureText(text, style).y;
    const float line_height = RectSize(line_rect).y;
    const float text_top =
        line_rect.min.y + (line_height - visible_height) * 0.5f;
    ui.Text(
        Vec2(HorizontalAnchorX(line_rect, anchor), text_top),
        text, style, TopAlignedTextAnchor(anchor));
}

void DrawWrappedTextInLayoutBox(
    OverlayUI& ui, const UIRect& layout_rect,
    std::span<const std::string_view> lines,
    const OverlayTextStyle& style, UIAnchor anchor, float line_gap) {
    if (lines.empty()) {
        return;
    }

    line_gap = std::max(0.0f, line_gap);
    const float line_height = MeasuredLineHeight(ui, style);
    float cursor_y = layout_rect.min.y;
    for (std::string_view line : lines) {
        const UIRect line_rect = {
            Vec2(layout_rect.min.x, cursor_y),
            Vec2(layout_rect.max.x, cursor_y + line_height),
        };
        DrawTextLineInLayoutBox(ui, line_rect, line, style, anchor);
        cursor_y += line_height + line_gap;
    }
}

OverlayTextStyle FitWrappedTextToRect(
    const OverlayUI& ui, std::string_view text, Vec2 max_size,
    const OverlayTextStyle& style, float line_gap) {
    OverlayTextStyle fitted = style;
    if (text.empty() || max_size.x <= 0.0f || max_size.y <= 0.0f) {
        return fitted;
    }

    const Vec2 measured =
        MeasureWrappedTextLayout(ui, text, max_size.x, style, line_gap);
    if (measured.x <= max_size.x && measured.y <= max_size.y) {
        return fitted;
    }

    float low = 1.0f;
    float high = std::max(1.0f, style.size);
    for (uint32_t i = 0; i < 12; ++i) {
        const float mid = (low + high) * 0.5f;
        fitted.size = mid;
        const Vec2 size =
            MeasureWrappedTextLayout(ui, text, max_size.x, fitted, line_gap);
        if (size.x <= max_size.x && size.y <= max_size.y) {
            low = mid;
        } else {
            high = mid;
        }
    }
    fitted.size = low;
    return fitted;
}

struct FlowLine {
    size_t first = 0;
    size_t count = 0;
    float main_size = 0.0f;
    float cross_size = 0.0f;
};

std::vector<FlowLine> BuildFlowLines(
    std::span<const OverlayLayoutItem> items,
    OverlayLayoutDirection direction, float max_main, float main_gap,
    bool wrap, bool* overflow) {
    std::vector<FlowLine> lines;
    FlowLine current;
    current.first = 0;

    auto finish_line = [&]() {
        if (current.count == 0) {
            return;
        }
        lines.push_back(current);
        current = {};
        current.first = lines.back().first + lines.back().count;
    };

    for (size_t i = 0; i < items.size(); ++i) {
        const Vec2 item_size = Max(items[i].size, Vec2(0.0f));
        const float item_main = MainAxisSize(item_size, direction);
        const float item_cross = CrossAxisSize(item_size, direction);
        const float next_main =
            current.main_size +
            (current.count > 0 ? main_gap : 0.0f) + item_main;
        if (wrap && current.count > 0 &&
            next_main > max_main + 0.001f) {
            finish_line();
        }

        if (current.count == 0) {
            current.first = i;
        } else {
            current.main_size += main_gap;
        }
        current.main_size += item_main;
        current.cross_size = std::max(current.cross_size, item_cross);
        ++current.count;
        if (item_main > max_main + 0.001f && overflow) {
            *overflow = true;
        }
    }
    finish_line();
    return lines;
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

UIRect OverlayUI::GetDisplayRect() const {
    return {Vec2(0.0f), GetDisplaySize()};
}

UIRect OverlayUI::GetSafeArea(Vec2 margin) const {
    return InsetRect(GetDisplayRect(), margin);
}

UIRect OverlayUI::InsetRect(const UIRect& rect, Vec2 inset) const {
    inset = Max(inset, Vec2(0.0f));
    const Vec2 size = RectSize(rect);
    inset = Min(inset, size * 0.5f);
    return {rect.min + inset, rect.max - inset};
}

UIRect OverlayUI::AnchorRect(
    const UIRect& bounds, Vec2 size, UIAnchor anchor) const {
    size = Max(size, Vec2(0.0f));
    const Vec2 min = AnchorMinInRect(bounds, size, anchor);
    return {min, min + size};
}

UIRect OverlayUI::ClampRectToBounds(
    const UIRect& rect, const UIRect& bounds) const {
    const Vec2 bounds_size = RectSize(bounds);
    const Vec2 size = Min(RectSize(rect), bounds_size);
    Vec2 min = rect.min;
    min.x = std::clamp(min.x, bounds.min.x, bounds.max.x - size.x);
    min.y = std::clamp(min.y, bounds.min.y, bounds.max.y - size.y);
    return {min, min + size};
}

UIRect OverlayUI::ReserveArea(
    UIRect* available, OverlayEdge edge, float size, float gap) const {
    if (!available) {
        return {};
    }

    UIRect area = *available;
    const Vec2 available_size = RectSize(area);
    size = std::max(0.0f, size);
    gap = std::max(0.0f, gap);

    UIRect reserved = area;
    switch (edge) {
        case OverlayEdge::Left: {
            const float reserved_width = std::min(size, available_size.x);
            reserved.max.x = reserved.min.x + reserved_width;
            available->min.x =
                std::min(area.max.x, reserved.max.x + gap);
            break;
        }
        case OverlayEdge::Right: {
            const float reserved_width = std::min(size, available_size.x);
            reserved.min.x = reserved.max.x - reserved_width;
            available->max.x =
                std::max(area.min.x, reserved.min.x - gap);
            break;
        }
        case OverlayEdge::Bottom: {
            const float reserved_height = std::min(size, available_size.y);
            reserved.min.y = reserved.max.y - reserved_height;
            available->max.y =
                std::max(area.min.y, reserved.min.y - gap);
            break;
        }
        case OverlayEdge::Top:
        default: {
            const float reserved_height = std::min(size, available_size.y);
            reserved.max.y = reserved.min.y + reserved_height;
            available->min.y =
                std::min(area.max.y, reserved.max.y + gap);
            break;
        }
    }
    return reserved;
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

OverlayTextStyle OverlayUI::FitTextToWidth(
    std::string_view text, float max_width,
    const OverlayTextStyle& style, float min_size) const {
    OverlayTextStyle fitted = style;
    if (text.empty() || max_width <= 0.0f ||
        MeasureText(text, style).x <= max_width) {
        return fitted;
    }

    min_size = std::max(1.0f, std::min(min_size, style.size));
    float low = min_size;
    float high = style.size;
    for (uint32_t i = 0; i < 10; ++i) {
        const float mid = (low + high) * 0.5f;
        fitted.size = mid;
        if (MeasureText(text, fitted).x <= max_width) {
            low = mid;
        } else {
            high = mid;
        }
    }
    fitted.size = low;
    return fitted;
}

Vec2 OverlayUI::MeasureTextWrapped(
    std::string_view text, float max_width,
    const OverlayTextStyle& style, float line_gap) const {
    const std::vector<std::string_view> lines =
        WrapTextLines(*this, text, max_width, style);
    if (lines.empty()) {
        return Vec2(0.0f);
    }

    return MeasureTextLinesLayout(*this, lines, style, line_gap);
}

void OverlayUI::TextFitted(
    Vec2 position, std::string_view text, float max_width,
    const OverlayTextStyle& style, UIAnchor anchor, float min_size) {
    Text(position, text, FitTextToWidth(text, max_width, style, min_size),
         anchor);
}

void OverlayUI::TextWrapped(
    Vec2 position, std::string_view text, float max_width,
    const OverlayTextStyle& style, UIAnchor anchor, float line_gap) {
    if (text.empty()) {
        return;
    }

    const std::vector<std::string_view> lines =
        WrapTextLines(*this, text, max_width, style);
    if (lines.empty()) {
        return;
    }

    const Vec2 block_size =
        MeasureTextWrapped(text, max_width, style, line_gap);
    const UIRect block_rect = MakeAnchoredRect(position, block_size, anchor);
    const float line_height = MeasuredLineHeight(*this, style);
    line_gap = std::max(0.0f, line_gap);

    Vec2 cursor = block_rect.min;
    for (std::string_view line : lines) {
        if (!line.empty()) {
            Text(cursor, line, style);
        }
        cursor.y += line_height + line_gap;
    }
}

Vec2 OverlayUI::MeasureLabel(
    std::string_view text, const OverlayLabelStyle& style) const {
    if (text.empty()) {
        return Vec2(0.0f);
    }
    const Vec2 text_inset =
        style.padding + Vec2(std::max(0.0f, style.text.outline_width));
    return MeasureTextLineLayout(*this, text, style.text) +
        text_inset * 2.0f;
}

Vec2 OverlayUI::MeasureLabelWrapped(
    std::string_view text, float max_text_width,
    const OverlayLabelStyle& style, float line_gap) const {
    if (text.empty()) {
        return Vec2(0.0f);
    }
    const Vec2 text_inset =
        style.padding + Vec2(std::max(0.0f, style.text.outline_width));
    return MeasureWrappedTextLayout(
        *this, text, max_text_width, style.text, line_gap) +
        text_inset * 2.0f;
}

void OverlayUI::Label(
    Vec2 position, std::string_view text,
    const OverlayLabelStyle& style, UIAnchor anchor) {
    if (text.empty()) {
        return;
    }

    const Vec2 size = MeasureLabel(text, style);
    const UIRect rect = MakeAnchoredRect(position, size, anchor);
    Label(rect, text, style, UIAnchor::Center);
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

    const Vec2 text_inset =
        style.padding + Vec2(std::max(0.0f, style.text.outline_width));
    UIRect text_rect = {
        rect.min + text_inset,
        rect.max - text_inset,
    };
    if (text_rect.max.x <= text_rect.min.x ||
        text_rect.max.y <= text_rect.min.y) {
        return;
    }

    const Vec2 available_size = RectSize(text_rect);
    const OverlayTextStyle text_style =
        FitTextToRect(*this, text, available_size, style.text);
    const Vec2 layout_size = MeasureTextLineLayout(*this, text, text_style);
    const UIRect layout_rect = MakeAnchoredRect(
        AnchorPositionInRect(text_rect, text_anchor),
        Min(layout_size, available_size), text_anchor);
    DrawTextLineInLayoutBox(
        *this, layout_rect, text, text_style, text_anchor);
}

void OverlayUI::LabelWrapped(
    const UIRect& rect, std::string_view text,
    const OverlayLabelStyle& style, UIAnchor text_anchor,
    float line_gap) {
    if (text.empty() || rect.max.x <= rect.min.x ||
        rect.max.y <= rect.min.y) {
        return;
    }

    RectFilled(rect, style.background, style.radius);
    if (style.border.a > 0.0f && style.border_thickness > 0.0f) {
        RectOutline(
            rect, style.border, style.border_thickness, style.radius);
    }

    const Vec2 text_inset =
        style.padding + Vec2(std::max(0.0f, style.text.outline_width));
    const UIRect text_rect = {
        rect.min + text_inset,
        rect.max - text_inset,
    };
    if (text_rect.max.x <= text_rect.min.x ||
        text_rect.max.y <= text_rect.min.y) {
        return;
    }

    const Vec2 available_size = RectSize(text_rect);
    const float max_text_width = available_size.x;
    const OverlayTextStyle text_style =
        FitWrappedTextToRect(
            *this, text, available_size, style.text, line_gap);
    const std::vector<std::string_view> lines =
        WrapTextLines(*this, text, max_text_width, text_style);
    const Vec2 layout_size =
        MeasureTextLinesLayout(*this, lines, text_style, line_gap);
    const UIRect layout_rect = MakeAnchoredRect(
        AnchorPositionInRect(text_rect, text_anchor),
        Min(layout_size, available_size), text_anchor);
    DrawWrappedTextInLayoutBox(
        *this, layout_rect, lines, text_style, text_anchor, line_gap);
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
    result.line_count = items.empty() ? 0u : 1u;
    return result;
}

OverlayLayoutResult OverlayUI::LinearLayout(
    const UIRect& rect, std::span<const OverlayLayoutItem> items,
    std::span<UIRect> output_rects,
    const OverlayLinearLayoutStyle& style) const {
    OverlayLayoutResult result = MeasureLinearLayout(items, style);
    const size_t count = std::min(items.size(), output_rects.size());
    result.item_count = static_cast<uint32_t>(count);
    result.line_count = count == 0 ? 0u : 1u;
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

OverlayLayoutResult OverlayUI::MeasureFlowLayout(
    Vec2 max_size, std::span<const OverlayLayoutItem> items,
    const OverlayFlowLayoutStyle& style) const {
    OverlayLayoutResult result;
    result.item_count = static_cast<uint32_t>(items.size());
    max_size = Max(max_size, Vec2(0.0f));

    const OverlayLayoutDirection direction = style.direction;
    const Vec2 padding = Max(style.padding, Vec2(0.0f));
    const Vec2 gap = Max(style.gap, Vec2(0.0f));
    const float main_gap = MainAxisSize(gap, direction);
    const float cross_gap = CrossAxisSize(gap, direction);
    const Vec2 content_size = Max(max_size - padding * 2.0f, Vec2(0.0f));
    const float content_main = MainAxisSize(content_size, direction);

    bool overflow = false;
    const std::vector<FlowLine> lines = BuildFlowLines(
        items, direction, content_main, main_gap, style.wrap, &overflow);

    float required_main = 0.0f;
    float required_cross = 0.0f;
    for (size_t i = 0; i < lines.size(); ++i) {
        required_main = std::max(required_main, lines[i].main_size);
        required_cross += lines[i].cross_size;
        if (i > 0) {
            required_cross += cross_gap;
        }
    }

    const float padding_main =
        direction == OverlayLayoutDirection::Horizontal ?
            padding.x * 2.0f : padding.y * 2.0f;
    const float padding_cross =
        direction == OverlayLayoutDirection::Horizontal ?
            padding.y * 2.0f : padding.x * 2.0f;
    result.required_size = MakeLayoutSize(
        required_main + padding_main,
        required_cross + padding_cross,
        direction);
    result.used_rect = {Vec2(0.0f), result.required_size};
    result.line_count = static_cast<uint32_t>(lines.size());
    result.overflow = overflow ||
        result.required_size.x > max_size.x + 0.001f ||
        result.required_size.y > max_size.y + 0.001f;
    return result;
}

OverlayLayoutResult OverlayUI::FlowLayout(
    const UIRect& rect, std::span<const OverlayLayoutItem> items,
    std::span<UIRect> output_rects,
    const OverlayFlowLayoutStyle& style) const {
    OverlayLayoutResult result =
        MeasureFlowLayout(RectSize(rect), items, style);
    const size_t count = std::min(items.size(), output_rects.size());
    result.item_count = static_cast<uint32_t>(count);
    result.used_rect = {};
    if (count == 0 || rect.max.x <= rect.min.x ||
        rect.max.y <= rect.min.y) {
        result.line_count = 0;
        return result;
    }

    const OverlayLayoutDirection direction = style.direction;
    const Vec2 padding = Max(style.padding, Vec2(0.0f));
    const Vec2 gap = Max(style.gap, Vec2(0.0f));
    const float main_gap = MainAxisSize(gap, direction);
    const float cross_gap = CrossAxisSize(gap, direction);
    const UIRect content_rect = {
        rect.min + padding,
        rect.max - padding,
    };
    const Vec2 content_size = RectSize(content_rect);
    const float content_main = MainAxisSize(content_size, direction);
    const float content_cross = CrossAxisSize(content_size, direction);

    bool overflow = false;
    const std::vector<FlowLine> lines = BuildFlowLines(
        items.first(count), direction, content_main, main_gap,
        style.wrap, &overflow);
    result.line_count = static_cast<uint32_t>(lines.size());

    float cross_cursor = 0.0f;
    bool has_used_rect = false;
    for (const FlowLine& line : lines) {
        float line_main_offset = AlignmentOffset(
            content_main, line.main_size, style.main_alignment);
        line_main_offset = std::max(0.0f, line_main_offset);

        float line_gap = main_gap;
        if (style.main_alignment == OverlayLayoutAlignment::Stretch &&
            line.count > 1 && line.main_size < content_main) {
            const float item_main_total =
                line.main_size - main_gap * static_cast<float>(line.count - 1);
            line_gap =
                std::max(0.0f,
                    (content_main - item_main_total) /
                        static_cast<float>(line.count - 1));
            line_main_offset = 0.0f;
        }

        float main_cursor = line_main_offset;
        for (size_t item_index = 0; item_index < line.count; ++item_index) {
            const size_t index = line.first + item_index;
            Vec2 item_size = Max(items[index].size, Vec2(0.0f));
            const float item_main = MainAxisSize(item_size, direction);
            float item_cross = CrossAxisSize(item_size, direction);
            if (style.cross_alignment == OverlayLayoutAlignment::Stretch) {
                item_cross = line.cross_size;
                item_size = MakeLayoutSize(item_main, item_cross, direction);
            }

            float item_cross_offset = AlignmentOffset(
                line.cross_size, item_cross, style.cross_alignment);
            item_cross_offset = std::max(0.0f, item_cross_offset);

            const Vec2 item_min =
                content_rect.min +
                MakeLayoutOffset(
                    main_cursor, cross_cursor + item_cross_offset,
                    direction);
            const UIRect item_rect = {item_min, item_min + item_size};
            output_rects[index] = item_rect;

            if (!has_used_rect) {
                result.used_rect = item_rect;
                has_used_rect = true;
            } else {
                result.used_rect = UnionRect(result.used_rect, item_rect);
            }
            main_cursor += item_main + line_gap;
        }

        cross_cursor += line.cross_size + cross_gap;
    }

    result.overflow = result.overflow || overflow ||
        cross_cursor - cross_gap > content_cross + 0.001f ||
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
