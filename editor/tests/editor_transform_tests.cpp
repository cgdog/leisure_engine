#include <leisure/editor/editor_transform.h>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(EditorTransformTest, BuildsLocalMatrixFromPositionAndScale) {
    EditorTransformData transform;
    transform.position = Vec3(2.0f, 3.0f, 4.0f);
    transform.scale = Vec3(2.0f, 3.0f, 4.0f);

    const Mat4 local = BuildEditorLocalMatrix(transform);

    ExpectVec3Near(Vec3(local[3]), transform.position);
    ExpectVec3Near(Vec3(local * Vec4(1.0f, 1.0f, 1.0f, 1.0f)),
                   Vec3(4.0f, 6.0f, 8.0f));
}

TEST(EditorTransformTest, BuildsWorldMatrixThroughParentChain) {
    EditorDocument document;
    EditorEntity& root = document.CreateEntity("Root");
    root.transform.position = Vec3(10.0f, 0.0f, 0.0f);
    root.transform.scale = Vec3(2.0f, 2.0f, 2.0f);

    EditorEntity& child = document.CreateEntity("Child", root.id);
    child.transform.position = Vec3(1.0f, 2.0f, 3.0f);

    const Mat4 world = BuildEditorWorldMatrix(document, child);

    ExpectVec3Near(Vec3(world[3]), Vec3(12.0f, 4.0f, 6.0f));
    ExpectVec3Near(GetEditorWorldPosition(document, child),
                   Vec3(12.0f, 4.0f, 6.0f));
}

TEST(EditorTransformTest, ConvertsWorldPositionIntoParentLocalSpace) {
    EditorDocument document;
    EditorEntity& parent = document.CreateEntity("Parent");
    parent.transform.position = Vec3(10.0f, 0.0f, -2.0f);
    parent.transform.scale = Vec3(2.0f, 4.0f, 0.5f);

    EditorEntity& child = document.CreateEntity("Child", parent.id);

    ExpectVec3Near(ConvertEditorWorldPositionToLocal(
                       document, child, Vec3(16.0f, 8.0f, -1.0f)),
                   Vec3(3.0f, 2.0f, 2.0f));
}

TEST(EditorTransformTest, ConvertsCameraToLocalTransformWithoutParent) {
    EditorDocument document;
    EditorEntity& camera_entity = document.CreateEntity("Camera");

    Camera camera;
    camera.SetPosition(Vec3(4.0f, 5.0f, 6.0f));
    camera.SetRotation(Vec3(0.1f, 0.2f, 0.3f));

    const EditorTransformData transform =
        CameraToEditorLocalTransform(document, camera_entity, camera);

    ExpectVec3Near(transform.position, Vec3(4.0f, 5.0f, 6.0f));
    ExpectVec3Near(transform.rotation, Vec3(0.1f, 0.2f, 0.3f));
}

TEST(EditorTransformTest, ConvertsCameraPositionIntoParentLocalSpace) {
    EditorDocument document;
    EditorEntity& parent = document.CreateEntity("Parent");
    parent.transform.position = Vec3(10.0f, 0.0f, 0.0f);
    parent.transform.scale = Vec3(2.0f, 1.0f, 1.0f);

    EditorEntity& camera_entity = document.CreateEntity("Camera", parent.id);

    Camera camera;
    camera.SetPosition(Vec3(14.0f, 3.0f, -2.0f));
    camera.SetRotation(Vec3(0.0f, 0.3f, 0.0f));

    const EditorTransformData transform =
        CameraToEditorLocalTransform(document, camera_entity, camera);

    ExpectVec3Near(transform.position, Vec3(2.0f, 3.0f, -2.0f));
    ExpectVec3Near(transform.rotation, Vec3(0.0f, 0.3f, 0.0f));
}

TEST(EditorTransformTest, BuildsCenterPickingRayAlongCameraForward) {
    Camera camera;
    camera.SetPosition(Vec3(0.0f, 0.0f, 5.0f));
    camera.SetRotation(Vec3(0.0f, 0.0f, 0.0f));

    const EditorRay ray = BuildEditorPickingRay(camera, Vec2(0.5f, 0.5f));

    ExpectVec3Near(ray.origin, camera.GetPosition());
    ExpectVec3Near(ray.direction, Normalize(camera.GetForward()));
}

TEST(EditorTransformTest, BuildsOffCenterPickingRayWithExpectedHorizontalBias) {
    Camera camera;
    camera.SetPosition(Vec3(0.0f, 0.0f, 5.0f));
    camera.SetRotation(Vec3(0.0f, 0.0f, 0.0f));

    const EditorRay center =
        BuildEditorPickingRay(camera, Vec2(0.5f, 0.5f));
    const EditorRay right =
        BuildEditorPickingRay(camera, Vec2(1.0f, 0.5f));

    EXPECT_GT(Dot(right.direction, camera.GetRight()),
              Dot(center.direction, camera.GetRight()));
    EXPECT_GT(Dot(right.direction, camera.GetForward()), 0.0f);
}

}  // namespace leisure::editor
