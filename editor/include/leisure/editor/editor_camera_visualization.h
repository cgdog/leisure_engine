#pragma once

#include <array>
#include <cstddef>
#include <span>

#include <leisure/math/math.h>

namespace leisure::editor {

inline constexpr size_t kEditorCameraFrustumLineCount = 12;

struct EditorCameraFrustumDesc {
    Vec3 origin = Vec3(0.0f);
    Vec3 forward = Vec3(0.0f, 0.0f, -1.0f);
    Vec3 right = Vec3(1.0f, 0.0f, 0.0f);
    Vec3 up = Vec3(0.0f, 1.0f, 0.0f);
    bool orthographic = false;
    float vertical_fov = Radians(60.0f);
    float orthographic_size = 10.0f;
    float aspect_ratio = 16.0f / 9.0f;
    float near_plane = 0.05f;
    float far_plane = 500.0f;
    float visual_far_plane = 2.0f;
};

struct EditorCameraFrustumLine {
    Vec3 from = Vec3(0.0f);
    Vec3 to = Vec3(0.0f);
};

struct EditorCameraFrustumScreenLine {
    Vec2 from = Vec2(0.0f);
    Vec2 to = Vec2(0.0f);
    bool visible = false;
};

struct EditorCameraFrustumScreenHit {
    float distance_pixels = 0.0f;
    bool origin = false;
};

float ComputeEditorCameraFrustumVisualFarPlane(
    float near_plane, float far_plane, float reference_length);

std::array<EditorCameraFrustumLine, kEditorCameraFrustumLineCount>
BuildEditorCameraFrustumLines(const EditorCameraFrustumDesc& desc);

Vec3 BuildEditorCameraFrustumAimHandle(
    const EditorCameraFrustumDesc& desc);

bool PickEditorCameraFrustumScreen(
    const Vec2& mouse_position,
    const Vec2& origin_position,
    bool origin_visible,
    std::span<const EditorCameraFrustumScreenLine> lines,
    float line_pick_radius,
    float origin_pick_radius,
    EditorCameraFrustumScreenHit* hit);

bool PickEditorCameraFrustumAimHandleScreen(
    const Vec2& mouse_position,
    const Vec2& handle_position,
    bool handle_visible,
    float handle_pick_radius,
    EditorCameraFrustumScreenHit* hit);

}  // namespace leisure::editor
