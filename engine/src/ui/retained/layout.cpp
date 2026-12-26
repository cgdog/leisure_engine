#include <algorithm>
#include <cmath>

#include "geometry.h"
#include "layout.h"
#include "scroll_view.h"
#include "stats.h"

namespace leisure {

using retained::ApplyExplicitSize;
using retained::GetListContentHeight;
using retained::HorizontalEdges;
using retained::IsStackOrFlex;
using retained::MakeRect;
using retained::RectSizeRetained;
using retained::SameVec2;
using retained::ScopedStatsTimer;
using retained::VerticalEdges;

namespace {

Vec2 ClampLayoutSize(Vec2 size, float max_size) {
    const float clamped_max = std::max(1.0f, max_size);
    if (!std::isfinite(size.x)) {
        size.x = clamped_max;
    }
    if (!std::isfinite(size.y)) {
        size.y = clamped_max;
    }
    return Vec2(
        std::clamp(size.x, 0.0f, clamped_max),
        std::clamp(size.y, 0.0f, clamped_max));
}

UIRect ClampLayoutRect(const UIRect& rect, float max_size) {
    const Vec2 size = ClampLayoutSize(RectSizeRetained(rect), max_size);
    return {rect.min, rect.min + size};
}

UIRect InsetByEdges(const UIRect& rect, const UiEdges& edges) {
    UIRect result = {
        rect.min + Vec2(edges.left, edges.top),
        rect.max - Vec2(edges.right, edges.bottom),
    };
    if (result.max.x < result.min.x) {
        const float x = (result.min.x + result.max.x) * 0.5f;
        result.min.x = x;
        result.max.x = x;
    }
    if (result.max.y < result.min.y) {
        const float y = (result.min.y + result.max.y) * 0.5f;
        result.min.y = y;
        result.max.y = y;
    }
    return result;
}

UiEdges MaxEdges(const UiEdges& edges, float minimum) {
    return {
        std::max(minimum, edges.left),
        std::max(minimum, edges.top),
        std::max(minimum, edges.right),
        std::max(minimum, edges.bottom),
    };
}

}  // namespace

Vec2 UiContext::MeasureFreeContent(const UiNode& node,
                                   Vec2 content_available) {
    Vec2 content_size = Vec2(0.0f);
        for (NodeId child : node.children) {
            UiNode& child_node = tree_.GetChecked(child);
            if (!child_node.visible) {
                continue;
            }
            Vec2 child_size = MeasureNode(child, {content_available});
            const LayoutStyle& child_layout =
                child_node.resolved_style.layout;
            child_size += Vec2(
                HorizontalEdges(child_layout.margin),
                VerticalEdges(child_layout.margin));
            content_size = Max(content_size,
                               child_layout.absolute_position + child_size);
        }

        return content_size;
    }

    Vec2 UiContext::MeasureNode(NodeId id, LayoutConstraints constraints) {
        UiNode& node = tree_.GetChecked(id);
        if (!node.visible) {
            node.layout.measured_size = Vec2(0.0f);
            return node.layout.measured_size;
        }

        const auto constraints_it = cached_constraints_.find(id.index);
        if (!HasFlag(node.dirty, DirtyFlags::Layout) &&
            constraints_it != cached_constraints_.end() &&
            constraints_it->second == constraints) {
            return node.layout.measured_size;
        }

        const ResolvedStyle& style = node.resolved_style;
        const LayoutStyle& layout = style.layout;
        const UiEdges padding = MaxEdges(layout.padding, 0.0f);
        Vec2 content_size = Vec2(0.0f);
        Vec2 content_available =
            Max(constraints.available -
                    Vec2(HorizontalEdges(padding), VerticalEdges(padding)),
                Vec2(0.0f));
        // Propagate authored/clamped widths before measuring wrapped children;
        // otherwise a fixed narrow panel measures at the viewport's full width.
        const float resolved_width = ApplyExplicitSize(
            layout, constraints.available, constraints.available).x;
        content_available.x = std::max(
            0.0f, resolved_width - HorizontalEdges(padding));

        if (const auto* list = std::get_if<ListViewData>(&node.data)) {
            content_size = Vec2(
                content_available.x,
                GetListContentHeight(*list));
        } else if (node.type == WidgetType::Text ||
            std::holds_alternative<InputFieldData>(node.data)) {
            content_size = MeasureTextNode(node, content_available.x);
        } else if (node.type == WidgetType::Image) {
            content_size = Vec2(64.0f);
        } else if (layout.mode == LayoutMode::Grid) {
            content_size = MeasureGridContent(node, layout, content_available);
        } else if (IsStackOrFlex(layout.mode)) {
            content_size = MeasureFlexContent(node, layout, content_available);
        } else {
            content_size = MeasureFreeContent(node, content_available);
        }

        Vec2 measured = content_size +
            Vec2(HorizontalEdges(padding), VerticalEdges(padding));
        measured = ApplyExplicitSize(layout, measured, constraints.available);
        measured = ClampLayoutSize(measured, limits_.max_layout_size);
        node.layout.measured_size = measured;
        node.dirty &= ~DirtyFlags::Layout;
        cached_constraints_[id.index] = constraints;
        ++stats_.layout_measured_count;
        return measured;
    }

    void UiContext::ArrangePositionedChildren(NodeId id, const UIRect& content,
                                              Vec2 content_size) {
        UiNode& node = tree_.GetChecked(id);
    for (NodeId child : node.children) {
        UiNode& child_node = tree_.GetChecked(child);
        if (!child_node.visible) {
            continue;
        }
        const LayoutStyle& child_layout = child_node.resolved_style.layout;
        // Measurement can happen before an anchored parent has its final size.
        // Re-resolve explicit percent/stretch dimensions against the actual
        // arranged content box so nested Flex/Vertical/Grid containers do not
        // accidentally retain root-viewport dimensions.
        Vec2 child_size = ApplyExplicitSize(
            child_layout, child_node.layout.measured_size, content_size);
        Vec2 child_min = content.min + child_layout.absolute_position;
        if (child_layout.mode == LayoutMode::Anchor) {
            const Vec2 anchor_min =
                content.min + content_size * child_layout.anchor.min;
            const Vec2 anchor_max =
                content.min + content_size * child_layout.anchor.max;
            if (!SameVec2(child_layout.anchor.min,
                          child_layout.anchor.max)) {
                child_min = anchor_min + child_layout.anchor.offset_min;
                child_size =
                    Max(anchor_max + child_layout.anchor.offset_max -
                            child_min,
                        Vec2(0.0f));
            } else {
                child_min = anchor_min +
                    child_layout.absolute_position -
                    child_size * child_layout.anchor.pivot;
            }
        }
        ArrangeNode(child, MakeRect(child_min, child_size));
    }
}

void UiContext::ArrangeNode(NodeId id, const UIRect& rect) {
    UiNode& node = tree_.GetChecked(id);
    if (!node.visible) {
        return;
    }

    const UIRect clamped_rect = ClampLayoutRect(rect, limits_.max_layout_size);
    const LayoutStyle& layout = node.resolved_style.layout;
    const UiEdges margin = MaxEdges(layout.margin, 0.0f);
    const UiEdges padding = MaxEdges(layout.padding, 0.0f);
    node.layout.margin_box = clamped_rect;
    node.layout.border_box = InsetByEdges(clamped_rect, margin);
    node.layout.padding_box = node.layout.border_box;
    node.layout.content_box = InsetByEdges(node.layout.padding_box, padding);
    ++stats_.layout_arranged_count;

    const UIRect content = node.layout.content_box;
    const Vec2 content_size = RectSizeRetained(content);

    if (std::holds_alternative<ScrollViewData>(node.data)) {
        ArrangeScrollView(id);
        return;
    }
    if (std::holds_alternative<ListViewData>(node.data)) {
        ArrangeListView(id);
        return;
    }

    if (layout.mode == LayoutMode::Grid) {
        ArrangeGridChildren(id, content, content_size, layout);
        return;
    }

    if (IsStackOrFlex(layout.mode)) {
        ArrangeStackChildren(id, content, content_size, layout);
        return;
    }

    ArrangePositionedChildren(id, content, content_size);
}

void UiContext::LayoutIfNeeded() {
    ResolveStylesIfNeeded();
    if (!layout_dirty_ &&
        !HasFlag(tree_.GetChecked(tree_.GetRoot()).dirty, DirtyFlags::Layout)) {
        return;
    }
    ScopedStatsTimer timer(stats_.layout_ms);
    const Vec2 logical_viewport =
        viewport_size_ / std::max(0.01f, dpi_scale_);
    MeasureNode(tree_.GetRoot(), {logical_viewport});
    ArrangeNode(tree_.GetRoot(), {Vec2(0.0f), logical_viewport});
    layout_dirty_ = false;
    paint_dirty_ = true;
}

}  // namespace leisure
