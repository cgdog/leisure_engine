#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::detail {

// Retained layout is logical; clip stacks, glyph quads and GPU geometry are
// framebuffer pixels. Convert once before any rectangle intersection.
inline UIRect ScaleOverlayRect(const UIRect& rect, float dpi_scale) {
    return {rect.min * dpi_scale, rect.max * dpi_scale};
}

inline bool IntersectOverlayRect(const UIRect& lhs, const UIRect& rhs,
                                 UIRect* out) {
    const UIRect result{Max(lhs.min, rhs.min), Min(lhs.max, rhs.max)};
    if (result.max.x <= result.min.x || result.max.y <= result.min.y) {
        return false;
    }
    if (out) *out = result;
    return true;
}

inline bool ResolveRetainedOverlayRect(const UIRect& logical_rect,
                                       float dpi_scale,
                                       const UIRect* framebuffer_clip,
                                       UIRect* out) {
    const UIRect physical_rect = ScaleOverlayRect(logical_rect, dpi_scale);
    if (framebuffer_clip) {
        return IntersectOverlayRect(physical_rect, *framebuffer_clip, out);
    }
    *out = physical_rect;
    return physical_rect.max.x > physical_rect.min.x &&
           physical_rect.max.y > physical_rect.min.y;
}

inline UIRect AdjustOverlayUvForClip(const UIRect& original_rect,
                                    const UIRect& clipped_rect,
                                    const UIRect& original_uv) {
    const Vec2 rect_size = original_rect.max - original_rect.min;
    const Vec2 uv_size = original_uv.max - original_uv.min;
    const float left = rect_size.x <= 0.0f ? 0.0f :
        (clipped_rect.min.x - original_rect.min.x) / rect_size.x;
    const float right = rect_size.x <= 0.0f ? 1.0f :
        (clipped_rect.max.x - original_rect.min.x) / rect_size.x;
    const float top = rect_size.y <= 0.0f ? 0.0f :
        (clipped_rect.min.y - original_rect.min.y) / rect_size.y;
    const float bottom = rect_size.y <= 0.0f ? 1.0f :
        (clipped_rect.max.y - original_rect.min.y) / rect_size.y;
    return {
        original_uv.min + Vec2(uv_size.x * left, uv_size.y * top),
        original_uv.min + Vec2(uv_size.x * right, uv_size.y * bottom),
    };
}

inline bool ClipOverlayQuad(const UIRect& rect, const UIRect& uv,
                            const UIRect* framebuffer_clip,
                            UIRect* clipped_rect, UIRect* clipped_uv) {
    if (!ResolveRetainedOverlayRect(rect, 1.0f, framebuffer_clip,
                                    clipped_rect)) {
        return false;
    }
    *clipped_uv = framebuffer_clip
        ? AdjustOverlayUvForClip(rect, *clipped_rect, uv) : uv;
    return true;
}

// A clip must not change text layout/alignment: partially visible text keeps
// its original anchor and advances, then each generated glyph is clipped.
inline Vec2 ResolveRetainedOverlayTextPoint(const UIRect& logical_rect,
                                           UIAnchor anchor, float dpi_scale) {
    const UIRect rect = ScaleOverlayRect(logical_rect, dpi_scale);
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

}  // namespace leisure::detail
