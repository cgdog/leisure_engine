#pragma once

#include <array>
#include <cstddef>
#include <span>

#include <leisure/editor/editor_document.h>
#include <leisure/math/math.h>

namespace leisure::editor {

inline constexpr size_t kEditorLightOverlayLineCount = 2;

struct EditorLightOverlayDesc {
    EditorLightType type = EditorLightType::Point;
    Vec3 origin = Vec3(0.0f);
    Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);
    float range = 1.0f;
    float visual_length = 1.0f;
};

struct EditorLightOverlayLine {
    Vec3 from = Vec3(0.0f);
    Vec3 to = Vec3(0.0f);
    bool visible = false;
};

struct EditorLightOverlay {
    Vec3 origin = Vec3(0.0f);
    bool origin_visible = true;
    std::array<EditorLightOverlayLine, kEditorLightOverlayLineCount> lines;
};

struct EditorLightOverlayScreenLine {
    Vec2 from = Vec2(0.0f);
    Vec2 to = Vec2(0.0f);
    bool visible = false;
};

struct EditorLightOverlayScreenHit {
    float distance_pixels = 0.0f;
    bool origin = false;
};

float ComputeEditorLightVisualLength(float range, float reference_length);

EditorLightOverlay BuildEditorLightOverlay(
    const EditorLightOverlayDesc& desc);

bool PickEditorLightOverlayScreen(
    const Vec2& mouse_position,
    const Vec2& origin_position,
    bool origin_visible,
    std::span<const EditorLightOverlayScreenLine> lines,
    float line_pick_radius,
    float origin_pick_radius,
    EditorLightOverlayScreenHit* hit);

bool PickEditorLightOverlayOriginScreen(
    const Vec2& mouse_position,
    const Vec2& origin_position,
    bool origin_visible,
    std::span<const EditorLightOverlayScreenLine> lines,
    float line_pick_radius,
    float origin_pick_radius,
    EditorLightOverlayScreenHit* hit);

bool PickEditorLightOverlayDirectionHandleScreen(
    const Vec2& mouse_position,
    std::span<const EditorLightOverlayScreenLine> lines,
    float handle_pick_radius,
    EditorLightOverlayScreenHit* hit);

}  // namespace leisure::editor
