#pragma once

#include <leisure/core/camera.h>
#include <leisure/editor/editor_bounds.h>
#include <leisure/editor/editor_document.h>
#include <leisure/math/math.h>

namespace leisure::editor {

Mat4 BuildEditorLocalMatrix(const EditorTransformData& transform);

Mat4 BuildEditorWorldMatrix(const EditorDocument& document,
                            const EditorEntity& entity);

Vec3 GetEditorWorldPosition(const EditorDocument& document,
                            const EditorEntity& entity);

Vec3 ConvertEditorWorldPositionToLocal(const EditorDocument& document,
                                       const EditorEntity& entity,
                                       const Vec3& world_position);

EditorTransformData CameraToEditorLocalTransform(
    const EditorDocument& document, const EditorEntity& entity,
    const Camera& camera);

EditorRay BuildEditorPickingRay(const Camera& camera,
                                const Vec2& viewport_uv);

}  // namespace leisure::editor
