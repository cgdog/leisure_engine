#include <algorithm>

#include "geometry.h"
#include "scrollbar.h"

namespace leisure {

using retained::MakeScrollbarGeometry;
using retained::RectContains;
using retained::RectHeight;
using retained::RectSizeRetained;
using retained::RectWidth;
using retained::SameVec2;
using retained::ScrollbarAxis;
using retained::ScrollbarGeometry;

constexpr float kScrollbarThickness = 4.0f;
constexpr float kScrollbarInset = 2.0f;
constexpr float kScrollbarMinThumbLength = 18.0f;

ScrollbarGeometry retained::MakeScrollbarGeometry(
    const UiNode& node, const ScrollViewData& scroll, ScrollbarAxis axis) {
    ScrollbarGeometry result;
    const UIRect viewport = node.layout.content_box;
    const Vec2 viewport_size = RectSizeRetained(viewport);
    const Vec2 max_offset = Max(scroll.content_size - viewport_size, Vec2(0.0f));

    if (axis == ScrollbarAxis::Vertical) {
        if (!scroll.allow_vertical || max_offset.y <= 0.0f ||
            viewport_size.y <= kScrollbarThickness * 2.0f) {
            return result;
        }
        result.visible = true;
        result.max_offset = max_offset.y;
        result.track = {
            Vec2(viewport.max.x - kScrollbarThickness - kScrollbarInset,
                 viewport.min.y + kScrollbarInset),
            Vec2(viewport.max.x - kScrollbarInset,
                 viewport.max.y - kScrollbarInset),
        };
        const float track_height = RectHeight(result.track);
        const float thumb_height = std::clamp(
            viewport_size.y / std::max(scroll.content_size.y, 1.0f) *
                track_height,
            kScrollbarMinThumbLength, track_height);
        result.movable_length = std::max(0.0f, track_height - thumb_height);
        const float t = result.max_offset <= 0.0f ?
            0.0f : scroll.scroll_offset.y / result.max_offset;
        const float y = result.track.min.y +
            result.movable_length * std::clamp(t, 0.0f, 1.0f);
        result.thumb = {
            Vec2(result.track.min.x, y),
            Vec2(result.track.max.x, y + thumb_height),
        };
        return result;
    }

    if (!scroll.allow_horizontal || max_offset.x <= 0.0f ||
        viewport_size.x <= kScrollbarThickness * 2.0f) {
        return result;
    }
    result.visible = true;
    result.max_offset = max_offset.x;
    result.track = {
        Vec2(viewport.min.x + kScrollbarInset,
             viewport.max.y - kScrollbarThickness - kScrollbarInset),
        Vec2(viewport.max.x - kScrollbarInset,
             viewport.max.y - kScrollbarInset),
    };
    const float track_width = RectWidth(result.track);
    const float thumb_width = std::clamp(
        viewport_size.x / std::max(scroll.content_size.x, 1.0f) *
            track_width,
        kScrollbarMinThumbLength, track_width);
    result.movable_length = std::max(0.0f, track_width - thumb_width);
    const float t = result.max_offset <= 0.0f ?
        0.0f : scroll.scroll_offset.x / result.max_offset;
    const float x = result.track.min.x +
        result.movable_length * std::clamp(t, 0.0f, 1.0f);
    result.thumb = {
        Vec2(x, result.track.min.y),
        Vec2(x + thumb_width, result.track.max.y),
    };
    return result;
}

void UiContext::PaintScrollbars(const UiNode& node, UiDrawList& out) {
    const auto* scroll = std::get_if<ScrollViewData>(&node.data);
    if (!scroll) {
        return;
    }
    const UIColor track = {0.0f, 0.0f, 0.0f, 0.28f};
    const UIColor thumb = {1.0f, 1.0f, 1.0f, 0.38f};

    const ScrollbarGeometry vertical =
        MakeScrollbarGeometry(node, *scroll, ScrollbarAxis::Vertical);
    if (vertical.visible) {
        out.AddRect(vertical.track, track, 2.0f, node.id);
        out.AddRect(vertical.thumb, thumb, 2.0f, node.id);
    }

    const ScrollbarGeometry horizontal =
        MakeScrollbarGeometry(node, *scroll, ScrollbarAxis::Horizontal);
    if (horizontal.visible) {
        out.AddRect(horizontal.track, track, 2.0f, node.id);
        out.AddRect(horizontal.thumb, thumb, 2.0f, node.id);
    }
}

bool UiContext::BeginScrollbarDrag(NodeId id, Vec2 position) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* scroll = std::get_if<ScrollViewData>(&node->data);
    if (!scroll) {
        return false;
    }

    auto begin_axis = [&](ScrollbarAxis axis,
                          const ScrollbarGeometry& geometry) {
        if (!geometry.visible || !RectContains(geometry.track, position)) {
            return false;
        }
        scroll->dragging = true;
        scroll->dragging_vertical = axis == ScrollbarAxis::Vertical;
        scroll->dragging_horizontal = axis == ScrollbarAxis::Horizontal;
        if (axis == ScrollbarAxis::Vertical) {
            const float anchor = RectContains(geometry.thumb, position) ?
                position.y - geometry.thumb.min.y :
                RectHeight(geometry.thumb) * 0.5f;
            scroll->drag_thumb_anchor = Vec2(0.0f, anchor);
        } else {
            const float anchor = RectContains(geometry.thumb, position) ?
                position.x - geometry.thumb.min.x :
                RectWidth(geometry.thumb) * 0.5f;
            scroll->drag_thumb_anchor = Vec2(anchor, 0.0f);
        }
        UpdateScrollbarDrag(id, position);
        return true;
    };

    const ScrollbarGeometry vertical =
        MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Vertical);
    if (begin_axis(ScrollbarAxis::Vertical, vertical)) {
        return true;
    }
    const ScrollbarGeometry horizontal =
        MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Horizontal);
    return begin_axis(ScrollbarAxis::Horizontal, horizontal);
}

bool UiContext::UpdateScrollbarDrag(NodeId id, Vec2 position) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* scroll = std::get_if<ScrollViewData>(&node->data);
    if (!scroll || !scroll->dragging) {
        return false;
    }

    Vec2 offset = scroll->scroll_offset;
    if (scroll->dragging_vertical) {
        const ScrollbarGeometry geometry =
            MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Vertical);
        if (geometry.visible && geometry.movable_length > 0.0f) {
            const float thumb_min =
                position.y - scroll->drag_thumb_anchor.y;
            const float t = std::clamp(
                (thumb_min - geometry.track.min.y) /
                    geometry.movable_length,
                0.0f, 1.0f);
            offset.y = geometry.max_offset * t;
        }
    }
    if (scroll->dragging_horizontal) {
        const ScrollbarGeometry geometry =
            MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Horizontal);
        if (geometry.visible && geometry.movable_length > 0.0f) {
            const float thumb_min =
                position.x - scroll->drag_thumb_anchor.x;
            const float t = std::clamp(
                (thumb_min - geometry.track.min.x) /
                    geometry.movable_length,
                0.0f, 1.0f);
            offset.x = geometry.max_offset * t;
        }
    }

    const Vec2 before = scroll->scroll_offset;
    SetScrollOffset(id, offset);
    return !SameVec2(before, scroll->scroll_offset);
}

void UiContext::EndScrollbarDrag(NodeId id) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    if (auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        scroll->dragging = false;
        scroll->dragging_vertical = false;
        scroll->dragging_horizontal = false;
        scroll->drag_thumb_anchor = Vec2(0.0f);
    }
}

}  // namespace leisure
