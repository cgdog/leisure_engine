#include <leisure/editor/editor_transform.h>

#include <cmath>
#include <vector>

namespace leisure::editor {
namespace {

Quat RotationEulerToQuat(const Vec3& rotation) {
    const Quat rot_x =
        AngleAxis(rotation.x, Vec3(1.0f, 0.0f, 0.0f));
    const Quat rot_y =
        AngleAxis(rotation.y, Vec3(0.0f, 1.0f, 0.0f));
    const Quat rot_z =
        AngleAxis(rotation.z, Vec3(0.0f, 0.0f, 1.0f));
    return Normalize(rot_z * rot_y * rot_x);
}

Quat ExtractRotation(const Mat4& matrix) {
    Vec3 x_axis = Vec3(matrix[0]);
    Vec3 y_axis = Vec3(matrix[1]);
    Vec3 z_axis = Vec3(matrix[2]);
    x_axis = Length(x_axis) > 0.0001f ?
        Normalize(x_axis) : Vec3(1.0f, 0.0f, 0.0f);
    y_axis = Length(y_axis) > 0.0001f ?
        Normalize(y_axis) : Vec3(0.0f, 1.0f, 0.0f);
    z_axis = Length(z_axis) > 0.0001f ?
        Normalize(z_axis) : Vec3(0.0f, 0.0f, 1.0f);
    return Normalize(QuatCast(Mat3(x_axis, y_axis, z_axis)));
}

}  // namespace

Mat4 BuildEditorLocalMatrix(const EditorTransformData& transform) {
    const Mat4 translation =
        Translate(Mat4(1.0f), transform.position);
    const Mat4 rotation = Mat4Cast(RotationEulerToQuat(transform.rotation));
    const Mat4 scale =
        Scale(Mat4(1.0f), transform.scale);
    return translation * rotation * scale;
}

Mat4 BuildEditorWorldMatrix(
    const EditorDocument& document, const EditorEntity& entity) {
    std::vector<const EditorEntity*> chain;
    const EditorEntity* current = &entity;
    while (current) {
        chain.push_back(current);
        current = current->parent_id.empty() ?
            nullptr : document.FindEntity(current->parent_id);
    }

    Mat4 world(1.0f);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        world *= BuildEditorLocalMatrix((*it)->transform);
    }
    return world;
}

Vec3 GetEditorWorldPosition(
    const EditorDocument& document, const EditorEntity& entity) {
    const Mat4 world = BuildEditorWorldMatrix(document, entity);
    return Vec3(world[3]);
}

Vec3 ConvertEditorWorldPositionToLocal(
    const EditorDocument& document, const EditorEntity& entity,
    const Vec3& world_position) {
    const EditorEntity* parent = entity.parent_id.empty() ?
        nullptr : document.FindEntity(entity.parent_id);
    if (!parent) {
        return world_position;
    }
    const Mat4 parent_world = BuildEditorWorldMatrix(document, *parent);
    return Vec3(Inverse(parent_world) * Vec4(world_position, 1.0f));
}

EditorTransformData CameraToEditorLocalTransform(
    const EditorDocument& document, const EditorEntity& entity,
    const Camera& camera) {
    EditorTransformData transform = entity.transform;
    const Vec3 world_position = camera.GetPosition();
    const Quat world_rotation = RotationEulerToQuat(camera.GetRotation());

    const EditorEntity* parent = entity.parent_id.empty() ?
        nullptr : document.FindEntity(entity.parent_id);
    if (!parent) {
        transform.position = world_position;
        transform.rotation = camera.GetRotation();
        return transform;
    }

    const Mat4 parent_world = BuildEditorWorldMatrix(document, *parent);
    transform.position =
        Vec3(Inverse(parent_world) * Vec4(world_position, 1.0f));

    const Quat parent_rotation = ExtractRotation(parent_world);
    transform.rotation =
        EulerAngles(Normalize(Inverse(parent_rotation) * world_rotation));
    return transform;
}

EditorRay BuildEditorPickingRay(
    const Camera& camera, const Vec2& viewport_uv) {
    const float ndc_x = viewport_uv.x * 2.0f - 1.0f;
    const float ndc_y = 1.0f - viewport_uv.y * 2.0f;
    const Mat4 inverse_view_projection =
        Inverse(camera.GetViewProjectionMatrix());
    Vec4 far_point =
        inverse_view_projection * Vec4(ndc_x, ndc_y, 1.0f, 1.0f);
    if (std::abs(far_point.w) > 0.000001f) {
        far_point /= far_point.w;
    }

    EditorRay ray;
    ray.origin = camera.GetPosition();
    ray.direction = Normalize(Vec3(far_point) - ray.origin);
    return ray;
}

}  // namespace leisure::editor
