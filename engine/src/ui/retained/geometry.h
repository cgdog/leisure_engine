#pragma once

#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <cmath>

namespace leisure::retained {

inline float RectWidth(const UIRect& rect) {
    return std::max(0.0f, rect.max.x - rect.min.x);
}

inline float RectHeight(const UIRect& rect) {
    return std::max(0.0f, rect.max.y - rect.min.y);
}

inline Vec2 RectSizeRetained(const UIRect& rect) {
    return Vec2(RectWidth(rect), RectHeight(rect));
}

inline bool RectContains(const UIRect& rect, Vec2 point) {
    return point.x >= rect.min.x && point.y >= rect.min.y &&
        point.x <= rect.max.x && point.y <= rect.max.y;
}

inline UIRect MakeRect(Vec2 min, Vec2 size) {
    size = Max(size, Vec2(0.0f));
    return {min, min + size};
}

inline bool NearlyEqual(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.0001f;
}

inline bool SameVec2(Vec2 lhs, Vec2 rhs) {
    return NearlyEqual(lhs.x, rhs.x) && NearlyEqual(lhs.y, rhs.y);
}

inline bool SameColor(const UIColor& lhs, const UIColor& rhs) {
    return NearlyEqual(lhs.r, rhs.r) && NearlyEqual(lhs.g, rhs.g) &&
        NearlyEqual(lhs.b, rhs.b) && NearlyEqual(lhs.a, rhs.a);
}

}  // namespace leisure::retained
