#pragma once

#include <leisure/ui/overlay_ui.h>

#include <algorithm>

namespace leisure::retained {

inline float HorizontalEdges(const UiEdges& edges) {
    return edges.left + edges.right;
}

inline float VerticalEdges(const UiEdges& edges) {
    return edges.top + edges.bottom;
}

inline float ResolveLength(const UiLength& length, float available, float auto_value) {
    switch (length.unit) {
        case LengthUnit::Px:
            return std::max(0.0f, length.value);
        case LengthUnit::Percent:
            return std::max(0.0f, available * length.value);
        case LengthUnit::Stretch:
            return std::max(0.0f, available);
        case LengthUnit::Auto:
        default:
            return std::max(0.0f, auto_value);
    }
}

inline float ResolveLengthOr(
    const UiLength& length, float available, float fallback) {
    if (length.unit == LengthUnit::Auto) {
        return fallback;
    }
    return ResolveLength(length, available, fallback);
}

inline Vec2 ApplyExplicitSize(
    const LayoutStyle& layout, Vec2 content_size, Vec2 available) {
    Vec2 result = content_size;
    result.x = ResolveLength(layout.width, available.x, result.x);
    result.y = ResolveLength(layout.height, available.y, result.y);
    if (layout.min_width.unit != LengthUnit::Auto) {
        result.x = std::max(
            result.x, ResolveLength(layout.min_width, available.x, 0.0f));
    }
    if (layout.min_height.unit != LengthUnit::Auto) {
        result.y = std::max(
            result.y, ResolveLength(layout.min_height, available.y, 0.0f));
    }
    if (layout.max_width.unit != LengthUnit::Auto) {
        result.x = std::min(
            result.x,
            ResolveLength(layout.max_width, available.x, result.x));
    }
    if (layout.max_height.unit != LengthUnit::Auto) {
        result.y = std::min(
            result.y,
            ResolveLength(layout.max_height, available.y, result.y));
    }
    return Max(result, Vec2(0.0f));
}

inline bool IsStack(LayoutMode mode) {
    return mode == LayoutMode::Horizontal || mode == LayoutMode::Vertical;
}

inline bool IsStackOrFlex(LayoutMode mode) {
    return IsStack(mode) || mode == LayoutMode::Flex;
}

}  // namespace leisure::retained
