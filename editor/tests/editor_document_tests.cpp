#include <leisure/editor/editor_command.h>
#include <leisure/editor/editor_document.h>

#include <string>
#include <utility>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

EditorStateSnapshot Snapshot(
    const EditorDocument& document, EditorEntityId selected_entity_id = {}) {
    return {
        .document = document,
        .selected_entity_id = std::move(selected_entity_id),
    };
}

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(EditorDocumentTest, DefaultDocumentHasExpectedCleanEntities) {
    EditorDocument document = EditorDocument::CreateDefault();

    EXPECT_FALSE(document.IsDirty());
    const EditorEntity* camera = document.FindEntity("editor-camera");
    const EditorEntity* light = document.FindEntity("key-light");
    const EditorEntity* cube = document.FindEntity("preview-cube");
    ASSERT_NE(camera, nullptr);
    ASSERT_NE(light, nullptr);
    ASSERT_NE(cube, nullptr);
    EXPECT_TRUE(camera->has_camera);
    EXPECT_TRUE(light->has_light);
    EXPECT_TRUE(cube->has_mesh);
    EXPECT_EQ(document.GetActiveCameraId(), "editor-camera");
}

TEST(EditorDocumentTest, CreateEntityKeepsOnlyExistingParent) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetDirty(false);

    EditorEntity& child = document.CreateEntity("Child", "preview-cube");
    const EditorEntityId child_id = child.id;
    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(child.parent_id, "preview-cube");
    EXPECT_FALSE(child_id.empty());

    EditorEntity& orphan =
        document.CreateEntity("Orphan", "missing-parent");
    EXPECT_TRUE(orphan.parent_id.empty());
}

TEST(EditorDocumentTest, SetEntityLayerMaskTracksDirtyChanges) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetDirty(false);

    EXPECT_FALSE(document.SetEntityLayerMask("missing", 4));
    EXPECT_FALSE(document.SetEntityLayerMask("preview-cube", 1));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.SetEntityLayerMask("preview-cube", 4));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* cube = document.FindEntity("preview-cube");
    ASSERT_NE(cube, nullptr);
    EXPECT_EQ(cube->layer_mask, 4u);
}

TEST(EditorDocumentTest, EntityEditorMetadataTracksDirtyChanges) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetDirty(false);

    EXPECT_FALSE(document.SetEntityEditorMetadata(
        "missing", "editor.note", "needs review"));
    EXPECT_FALSE(document.SetEntityEditorMetadata(
        "preview-cube", "", "needs review"));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.SetEntityEditorMetadata(
        "preview-cube", "editor.note", "needs review"));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* cube = document.FindEntity("preview-cube");
    ASSERT_NE(cube, nullptr);
    ASSERT_TRUE(cube->editor_metadata.contains("editor.note"));
    EXPECT_EQ(cube->editor_metadata.at("editor.note"), "needs review");

    document.SetDirty(false);
    EXPECT_FALSE(document.SetEntityEditorMetadata(
        "preview-cube", "editor.note", "needs review"));
    EXPECT_FALSE(document.ClearEntityEditorMetadata(
        "preview-cube", "missing"));
    EXPECT_FALSE(document.ClearEntityEditorMetadata(
        "preview-cube", ""));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.SetEntityEditorMetadata(
        "preview-cube", "editor.note", "approved"));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(document.FindEntity("preview-cube")
                  ->editor_metadata.at("editor.note"),
              "approved");

    document.SetDirty(false);
    ASSERT_TRUE(document.ClearEntityEditorMetadata(
        "preview-cube", "editor.note"));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_FALSE(document.FindEntity("preview-cube")
                     ->editor_metadata.contains("editor.note"));
}

TEST(EditorDocumentTest, ReparentRejectsMissingSelfAndCycleParents) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorEntity& parent = document.CreateEntity("Parent");
    const EditorEntityId parent_id = parent.id;
    EditorEntity& child = document.CreateEntity("Child", parent_id);
    const EditorEntityId child_id = child.id;
    document.SetDirty(false);

    EXPECT_FALSE(document.SetEntityParent(parent_id, parent_id));
    EXPECT_FALSE(document.SetEntityParent(parent_id, "missing-parent"));
    EXPECT_FALSE(document.SetEntityParent(parent_id, child_id));
    EXPECT_FALSE(document.IsDirty());

    EXPECT_TRUE(document.SetEntityParent(child_id, {}));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_TRUE(document.FindEntity(child_id)->parent_id.empty());
}

TEST(EditorDocumentTest, DeleteEntityRemovesDescendantSubtree) {
    EditorDocument document = EditorDocument::CreateDefault();
    const EditorEntityId parent = document.CreateEntity("Parent").id;
    const EditorEntityId child = document.CreateEntity("Child", parent).id;
    const EditorEntityId grandchild =
        document.CreateEntity("Grandchild", child).id;
    document.SetDirty(false);

    ASSERT_TRUE(document.DeleteEntity(parent));

    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(document.FindEntity(parent), nullptr);
    EXPECT_EQ(document.FindEntity(child), nullptr);
    EXPECT_EQ(document.FindEntity(grandchild), nullptr);
}

TEST(EditorDocumentTest, ActiveCameraRequiresCameraEntityAndClearsOnDelete) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetDirty(false);

    EXPECT_FALSE(document.SetActiveCamera("preview-cube"));
    EXPECT_FALSE(document.SetActiveCamera("missing-camera"));
    EXPECT_FALSE(document.IsDirty());
    EXPECT_EQ(document.GetActiveCameraId(), "editor-camera");

    EditorEntity& camera = document.CreateEntity("Gameplay Camera");
    camera.has_camera = true;
    const EditorEntityId camera_id = camera.id;
    document.SetDirty(false);

    ASSERT_TRUE(document.SetActiveCamera(camera_id));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(document.GetActiveCameraId(), camera_id);

    document.SetDirty(false);
    ASSERT_TRUE(document.DeleteEntity(camera_id));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_TRUE(document.GetActiveCameraId().empty());
}

TEST(EditorDocumentTest, MeshComponentAddRemoveTracksDirtyChanges) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorEntity& entity = document.CreateEntity("Mesh Host");
    const EditorEntityId id = entity.id;
    document.SetDirty(false);

    EXPECT_FALSE(document.AddMeshComponent("missing"));
    ASSERT_TRUE(document.AddMeshComponent(id));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* added = document.FindEntity(id);
    ASSERT_NE(added, nullptr);
    ASSERT_TRUE(added->has_mesh);
    EXPECT_EQ(added->mesh.kind, "procedural");
    EXPECT_EQ(added->mesh.name, "cube");

    EditorMeshComponentData updated_mesh = added->mesh;
    updated_mesh.name = "sphere";
    updated_mesh.base_color = Vec4(0.1f, 0.2f, 0.3f, 1.0f);
    document.SetDirty(false);
    ASSERT_TRUE(document.SetMeshComponent(id, updated_mesh));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(document.FindEntity(id)->mesh.name, "sphere");
    ExpectVec3Near(Vec3(document.FindEntity(id)->mesh.base_color),
                   Vec3(0.1f, 0.2f, 0.3f));

    document.SetDirty(false);
    EXPECT_FALSE(document.AddMeshComponent(id));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.RemoveMeshComponent(id));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_FALSE(document.FindEntity(id)->has_mesh);

    document.SetDirty(false);
    EXPECT_FALSE(document.SetMeshComponent(id, updated_mesh));
    EXPECT_FALSE(document.IsDirty());
    EXPECT_FALSE(document.RemoveMeshComponent(id));
    EXPECT_FALSE(document.IsDirty());
}

TEST(EditorDocumentTest, CameraComponentAddRemoveTracksActiveCamera) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorEntity& entity = document.CreateEntity("Camera Host");
    const EditorEntityId id = entity.id;
    document.SetDirty(false);

    EXPECT_FALSE(document.AddCameraComponent("missing"));
    ASSERT_TRUE(document.AddCameraComponent(id));
    EXPECT_TRUE(document.IsDirty());
    ASSERT_TRUE(document.FindEntity(id)->has_camera);

    EditorCameraComponentData camera = document.FindEntity(id)->camera;
    camera.projection = EditorCameraProjection::Orthographic;
    camera.orthographic_size = 7.5f;
    document.SetDirty(false);
    ASSERT_TRUE(document.SetCameraComponent(id, camera));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(document.FindEntity(id)->camera.projection,
              EditorCameraProjection::Orthographic);
    EXPECT_FLOAT_EQ(document.FindEntity(id)->camera.orthographic_size, 7.5f);

    document.SetDirty(false);
    EXPECT_FALSE(document.AddCameraComponent(id));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.SetActiveCamera(id));
    document.SetDirty(false);
    ASSERT_TRUE(document.RemoveCameraComponent(id));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_FALSE(document.FindEntity(id)->has_camera);
    EXPECT_TRUE(document.GetActiveCameraId().empty());

    document.SetDirty(false);
    EXPECT_FALSE(document.SetCameraComponent(id, camera));
    EXPECT_FALSE(document.IsDirty());
    EXPECT_FALSE(document.RemoveCameraComponent(id));
    EXPECT_FALSE(document.IsDirty());
}

TEST(EditorDocumentTest, PhysicsBodyComponentAddRemoveTracksDirtyChanges) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorEntity& entity = document.CreateEntity("Physics Host");
    const EditorEntityId id = entity.id;
    document.SetDirty(false);

    EditorPhysicsBodyComponentData body;
    body.motion_type = PhysicsMotionType::Dynamic;
    body.shape_type = PhysicsShapeType::Capsule;
    body.radius = 0.25f;
    body.mass = 2.0f;

    EXPECT_FALSE(document.AddPhysicsBodyComponent("missing", body));
    ASSERT_TRUE(document.AddPhysicsBodyComponent(id, body));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* added = document.FindEntity(id);
    ASSERT_NE(added, nullptr);
    ASSERT_TRUE(added->has_physics_body);
    EXPECT_EQ(added->physics_body.motion_type, PhysicsMotionType::Dynamic);
    EXPECT_EQ(added->physics_body.shape_type, PhysicsShapeType::Capsule);
    EXPECT_FLOAT_EQ(added->physics_body.radius, 0.25f);
    EXPECT_FLOAT_EQ(added->physics_body.mass, 2.0f);

    body.shape_type = PhysicsShapeType::Sphere;
    body.radius = 0.75f;
    body.mass = 4.0f;
    document.SetDirty(false);
    ASSERT_TRUE(document.SetPhysicsBodyComponent(id, body));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_EQ(document.FindEntity(id)->physics_body.shape_type,
              PhysicsShapeType::Sphere);
    EXPECT_FLOAT_EQ(document.FindEntity(id)->physics_body.radius, 0.75f);
    EXPECT_FLOAT_EQ(document.FindEntity(id)->physics_body.mass, 4.0f);

    document.SetDirty(false);
    EXPECT_FALSE(document.AddPhysicsBodyComponent(id, body));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.RemovePhysicsBodyComponent(id));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* removed = document.FindEntity(id);
    ASSERT_NE(removed, nullptr);
    EXPECT_FALSE(removed->has_physics_body);
    EXPECT_EQ(removed->physics_body.motion_type, PhysicsMotionType::Static);
    EXPECT_EQ(removed->physics_body.shape_type, PhysicsShapeType::Box);

    document.SetDirty(false);
    EXPECT_FALSE(document.SetPhysicsBodyComponent(id, body));
    EXPECT_FALSE(document.IsDirty());
    EXPECT_FALSE(document.RemovePhysicsBodyComponent(id));
    EXPECT_FALSE(document.IsDirty());
}

TEST(EditorDocumentTest, LightComponentAddRemoveSyncsPosition) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorEntity& entity = document.CreateEntity("Light Host");
    const EditorEntityId id = entity.id;
    EditorTransformData transform = entity.transform;
    transform.position = Vec3(3.0f, 4.0f, 5.0f);
    ASSERT_TRUE(document.SetEntityTransform(id, transform));
    document.SetDirty(false);

    EditorLightComponentData light;
    light.type = EditorLightType::Point;
    EXPECT_FALSE(document.AddLightComponent("missing", light));
    ASSERT_TRUE(document.AddLightComponent(id, light));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* added = document.FindEntity(id);
    ASSERT_NE(added, nullptr);
    EXPECT_TRUE(added->has_light);
    ExpectVec3Near(added->light.position, transform.position);

    EditorLightComponentData updated_light = added->light;
    updated_light.type = EditorLightType::Spot;
    updated_light.color = Vec3(0.2f, 0.4f, 0.6f);
    updated_light.position = Vec3(99.0f);
    document.SetDirty(false);
    ASSERT_TRUE(document.SetLightComponent(id, updated_light));
    EXPECT_TRUE(document.IsDirty());
    const EditorEntity* updated = document.FindEntity(id);
    ASSERT_NE(updated, nullptr);
    EXPECT_EQ(updated->light.type, EditorLightType::Spot);
    ExpectVec3Near(updated->light.color, Vec3(0.2f, 0.4f, 0.6f));
    ExpectVec3Near(updated->light.position, transform.position);

    document.SetDirty(false);
    EXPECT_FALSE(document.AddLightComponent(id, light));
    EXPECT_FALSE(document.IsDirty());

    ASSERT_TRUE(document.RemoveLightComponent(id));
    EXPECT_TRUE(document.IsDirty());
    EXPECT_FALSE(document.FindEntity(id)->has_light);

    document.SetDirty(false);
    EXPECT_FALSE(document.SetLightComponent(id, updated_light));
    EXPECT_FALSE(document.IsDirty());
    EXPECT_FALSE(document.RemoveLightComponent(id));
    EXPECT_FALSE(document.IsDirty());
}

TEST(EditorDocumentTest, TransformSyncsPositionLightWorldPosition) {
    EditorDocument document = EditorDocument::CreateDefault();
    const EditorEntityId parent_id = document.CreateEntity("Parent").id;
    EditorTransformData parent_transform =
        document.FindEntity(parent_id)->transform;
    parent_transform.position = Vec3(10.0f, 0.0f, 0.0f);
    ASSERT_TRUE(document.SetEntityTransform(parent_id, parent_transform));

    EditorEntity& light = document.CreateEntity("Point Light", parent_id);
    const EditorEntityId light_id = light.id;
    light.has_light = true;
    light.light.type = EditorLightType::Point;
    document.SetDirty(false);

    EditorTransformData light_transform =
        document.FindEntity(light_id)->transform;
    light_transform.position = Vec3(1.0f, 2.0f, 3.0f);
    ASSERT_TRUE(document.SetEntityTransform(light_id, light_transform));
    const EditorEntity* synced_light = document.FindEntity(light_id);
    ASSERT_NE(synced_light, nullptr);
    ExpectVec3Near(synced_light->light.position,
                   Vec3(11.0f, 2.0f, 3.0f));

    parent_transform.position = Vec3(20.0f, 0.0f, 0.0f);
    ASSERT_TRUE(document.SetEntityTransform(parent_id, parent_transform));
    synced_light = document.FindEntity(light_id);
    ASSERT_NE(synced_light, nullptr);
    ExpectVec3Near(synced_light->light.position,
                   Vec3(21.0f, 2.0f, 3.0f));
}

TEST(EditorDocumentTest, ReparentSyncsPositionLightWorldPosition) {
    EditorDocument document = EditorDocument::CreateDefault();
    const EditorEntityId first_parent_id =
        document.CreateEntity("First Parent").id;
    EditorTransformData first_parent_transform =
        document.FindEntity(first_parent_id)->transform;
    first_parent_transform.position = Vec3(5.0f, 0.0f, 0.0f);
    ASSERT_TRUE(document.SetEntityTransform(
        first_parent_id, first_parent_transform));

    const EditorEntityId second_parent_id =
        document.CreateEntity("Second Parent").id;
    EditorTransformData second_parent_transform =
        document.FindEntity(second_parent_id)->transform;
    second_parent_transform.position = Vec3(-2.0f, 0.0f, 0.0f);
    ASSERT_TRUE(document.SetEntityTransform(
        second_parent_id, second_parent_transform));

    EditorEntity& light =
        document.CreateEntity("Spot Light", first_parent_id);
    const EditorEntityId light_id = light.id;
    light.has_light = true;
    light.light.type = EditorLightType::Spot;
    EditorTransformData light_transform = light.transform;
    light_transform.position = Vec3(1.0f, 0.0f, 0.0f);
    ASSERT_TRUE(document.SetEntityTransform(light_id, light_transform));
    document.SetDirty(false);

    ASSERT_TRUE(document.SetEntityParent(light_id, second_parent_id));
    const EditorEntity* synced_light = document.FindEntity(light_id);
    ASSERT_NE(synced_light, nullptr);
    ExpectVec3Near(synced_light->light.position,
                   Vec3(-1.0f, 0.0f, 0.0f));
}

TEST(EditorDocumentTest, DuplicateEntityCopiesSubtreeWithNewIds) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorEntity& source =
        document.CreateEntity("Source", "preview-cube");
    const EditorEntityId source_id = source.id;
    source.transform.position = Vec3(1.0f, 2.0f, 3.0f);
    source.has_mesh = true;
    source.mesh.kind = "procedural";
    source.mesh.name = "sphere";
    source.editor_metadata["editor.note"] = "Duplicate me";

    EditorEntity& child = document.CreateEntity("Child", source_id);
    const EditorEntityId child_id = child.id;
    child.has_light = true;
    child.light.type = EditorLightType::Point;

    EditorEntity& grandchild = document.CreateEntity("Grandchild", child_id);
    const EditorEntityId grandchild_id = grandchild.id;
    grandchild.has_camera = true;

    document.SetDirty(false);

    EditorEntityId duplicate_id;
    ASSERT_TRUE(document.DuplicateEntity(source_id, &duplicate_id));

    EXPECT_TRUE(document.IsDirty());
    EXPECT_FALSE(duplicate_id.empty());
    EXPECT_NE(duplicate_id, source_id);

    const EditorEntity* duplicate = document.FindEntity(duplicate_id);
    ASSERT_NE(duplicate, nullptr);
    EXPECT_EQ(duplicate->name, "Source Copy");
    EXPECT_EQ(duplicate->parent_id, "preview-cube");
    EXPECT_TRUE(duplicate->has_mesh);
    EXPECT_EQ(duplicate->mesh.name, "sphere");
    ASSERT_TRUE(duplicate->editor_metadata.contains("editor.note"));
    EXPECT_EQ(duplicate->editor_metadata.at("editor.note"), "Duplicate me");
    EXPECT_NEAR(duplicate->transform.position.x, 1.0f, 0.0001f);
    EXPECT_NEAR(duplicate->transform.position.y, 2.0f, 0.0001f);
    EXPECT_NEAR(duplicate->transform.position.z, 3.0f, 0.0001f);

    const std::vector<const EditorEntity*> duplicate_children =
        document.GetChildren(duplicate_id);
    ASSERT_EQ(duplicate_children.size(), 1u);
    const EditorEntity* duplicate_child = duplicate_children.front();
    ASSERT_NE(duplicate_child, nullptr);
    EXPECT_NE(duplicate_child->id, child_id);
    EXPECT_EQ(duplicate_child->name, "Child");
    EXPECT_EQ(duplicate_child->parent_id, duplicate_id);
    EXPECT_TRUE(duplicate_child->has_light);
    EXPECT_EQ(duplicate_child->light.type, EditorLightType::Point);

    const std::vector<const EditorEntity*> duplicate_grandchildren =
        document.GetChildren(duplicate_child->id);
    ASSERT_EQ(duplicate_grandchildren.size(), 1u);
    const EditorEntity* duplicate_grandchild =
        duplicate_grandchildren.front();
    ASSERT_NE(duplicate_grandchild, nullptr);
    EXPECT_NE(duplicate_grandchild->id, grandchild_id);
    EXPECT_EQ(duplicate_grandchild->name, "Grandchild");
    EXPECT_EQ(duplicate_grandchild->parent_id, duplicate_child->id);
    EXPECT_TRUE(duplicate_grandchild->has_camera);
}

TEST(EditorDocumentTest, DuplicateMissingEntityDoesNotDirtyDocument) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetDirty(false);

    EditorEntityId duplicate_id = "unchanged";
    EXPECT_FALSE(document.DuplicateEntity("missing", &duplicate_id));
    EXPECT_EQ(duplicate_id, "unchanged");
    EXPECT_FALSE(document.IsDirty());
}

TEST(EditorCommandStackTest, UndoRedoRestoresDocumentAndSelectionSnapshots) {
    EditorDocument before = EditorDocument::CreateDefault();
    before.SetName("Before");
    before.SetDirty(false);

    EditorDocument after = before;
    EditorEntity& created = after.CreateEntity("Created");
    const EditorEntityId created_id = created.id;
    after.SetName("After");

    EditorDocument document = after;
    EditorEntityId selected = created_id;
    EditorCommandStack stack;
    stack.Push("Create Entity", Snapshot(before, "preview-cube"),
               Snapshot(after, created_id));

    ASSERT_TRUE(stack.CanUndo());
    EXPECT_EQ(stack.GetUndoName(), "Create Entity");
    ASSERT_TRUE(stack.Undo(&document, &selected));

    EXPECT_EQ(document.GetName(), "Before");
    EXPECT_EQ(document.FindEntity(created_id), nullptr);
    EXPECT_EQ(selected, "preview-cube");
    EXPECT_FALSE(stack.CanUndo());
    ASSERT_TRUE(stack.CanRedo());
    EXPECT_EQ(stack.GetRedoName(), "Create Entity");

    ASSERT_TRUE(stack.Redo(&document, &selected));
    EXPECT_EQ(document.GetName(), "After");
    EXPECT_NE(document.FindEntity(created_id), nullptr);
    EXPECT_EQ(selected, created_id);
    EXPECT_TRUE(stack.CanUndo());
    EXPECT_FALSE(stack.CanRedo());
}

TEST(EditorCommandStackTest, PushClearsRedoStack) {
    EditorDocument before = EditorDocument::CreateDefault();
    EditorDocument after = before;
    after.CreateEntity("First");

    EditorDocument document = after;
    EditorEntityId selected;
    EditorCommandStack stack;
    stack.Push("First", Snapshot(before), Snapshot(after));
    ASSERT_TRUE(stack.Undo(&document, &selected));
    ASSERT_TRUE(stack.CanRedo());

    EditorDocument second = document;
    second.CreateEntity("Second");
    stack.Push("Second", Snapshot(document), Snapshot(second));

    EXPECT_FALSE(stack.CanRedo());
    EXPECT_EQ(stack.GetRedoName(), "");
    EXPECT_TRUE(stack.CanUndo());
    EXPECT_EQ(stack.GetUndoName(), "Second");
}

TEST(EditorCommandStackTest, PushOrMergeCoalescesConsecutiveCommands) {
    EditorDocument before = EditorDocument::CreateDefault();
    EditorTransformData transform =
        before.FindEntity("preview-cube")->transform;

    EditorDocument first = before;
    transform.position = Vec3(1.0f, 0.0f, 0.0f);
    ASSERT_TRUE(first.SetEntityTransform("preview-cube", transform));

    EditorDocument second = first;
    transform.position = Vec3(2.0f, 0.0f, 0.0f);
    ASSERT_TRUE(second.SetEntityTransform("preview-cube", transform));

    EditorCommandStack stack;
    stack.PushOrMerge(
        "Set Position", "transform:preview-cube:position",
        Snapshot(before, "preview-cube"),
        Snapshot(first, "preview-cube"));
    stack.PushOrMerge(
        "Set Position", "transform:preview-cube:position",
        Snapshot(first, "preview-cube"),
        Snapshot(second, "preview-cube"));

    EditorDocument document = second;
    EditorEntityId selected = "preview-cube";
    ASSERT_TRUE(stack.Undo(&document, &selected));

    const EditorEntity* restored = document.FindEntity("preview-cube");
    ASSERT_NE(restored, nullptr);
    ExpectVec3Near(
        restored->transform.position,
        before.FindEntity("preview-cube")->transform.position);
    EXPECT_FALSE(stack.CanUndo());
    EXPECT_TRUE(stack.CanRedo());

    ASSERT_TRUE(stack.Redo(&document, &selected));
    const EditorEntity* redone = document.FindEntity("preview-cube");
    ASSERT_NE(redone, nullptr);
    ExpectVec3Near(redone->transform.position, Vec3(2.0f, 0.0f, 0.0f));
}

TEST(EditorCommandStackTest, PushOrMergeDoesNotCrossDifferentCommand) {
    EditorDocument before = EditorDocument::CreateDefault();
    EditorTransformData transform =
        before.FindEntity("preview-cube")->transform;

    EditorDocument first = before;
    transform.position = Vec3(1.0f, 0.0f, 0.0f);
    ASSERT_TRUE(first.SetEntityTransform("preview-cube", transform));

    EditorDocument renamed = first;
    ASSERT_TRUE(renamed.SetEntityName("preview-cube", "Renamed Cube"));

    EditorDocument second = renamed;
    transform = second.FindEntity("preview-cube")->transform;
    transform.position = Vec3(2.0f, 0.0f, 0.0f);
    ASSERT_TRUE(second.SetEntityTransform("preview-cube", transform));

    EditorCommandStack stack;
    stack.PushOrMerge(
        "Set Position", "transform:preview-cube:position",
        Snapshot(before), Snapshot(first));
    stack.Push("Rename Entity", Snapshot(first), Snapshot(renamed));
    stack.PushOrMerge(
        "Set Position", "transform:preview-cube:position",
        Snapshot(renamed), Snapshot(second));

    EditorDocument document = second;
    EditorEntityId selected;
    ASSERT_TRUE(stack.Undo(&document, &selected));
    const EditorEntity* restored = document.FindEntity("preview-cube");
    ASSERT_NE(restored, nullptr);
    ExpectVec3Near(restored->transform.position, Vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(restored->name, "Renamed Cube");
    EXPECT_TRUE(stack.CanUndo());
}

TEST(EditorCommandStackTest, UndoRedoRestoresEntityEditorMetadata) {
    EditorDocument before = EditorDocument::CreateDefault();
    before.SetDirty(false);

    EditorDocument after = before;
    ASSERT_TRUE(after.SetEntityEditorMetadata(
        "preview-cube", "editor.note", "Needs polish"));

    EditorDocument document = after;
    EditorEntityId selected = "preview-cube";
    EditorCommandStack stack;
    stack.PushOrMerge(
        "Set Editor Note", "entity:preview-cube:metadata:editor.note",
        Snapshot(before, "preview-cube"), Snapshot(after, "preview-cube"));

    ASSERT_TRUE(stack.Undo(&document, &selected));
    const EditorEntity* undone = document.FindEntity("preview-cube");
    ASSERT_NE(undone, nullptr);
    EXPECT_FALSE(undone->editor_metadata.contains("editor.note"));
    EXPECT_EQ(selected, "preview-cube");

    ASSERT_TRUE(stack.Redo(&document, &selected));
    const EditorEntity* redone = document.FindEntity("preview-cube");
    ASSERT_NE(redone, nullptr);
    ASSERT_TRUE(redone->editor_metadata.contains("editor.note"));
    EXPECT_EQ(redone->editor_metadata.at("editor.note"), "Needs polish");
    EXPECT_EQ(selected, "preview-cube");
}

TEST(EditorCommandStackTest, UndoRedoRestoresCustomEntityEditorMetadata) {
    EditorDocument before = EditorDocument::CreateDefault();
    before.SetDirty(false);

    EditorDocument after = before;
    ASSERT_TRUE(after.SetEntityEditorMetadata(
        "preview-cube", "tool.foldout", "open"));

    EditorDocument document = after;
    EditorEntityId selected = "preview-cube";
    EditorCommandStack stack;
    stack.PushOrMerge(
        "Set Metadata", "entity:preview-cube:metadata:tool.foldout",
        Snapshot(before, "preview-cube"), Snapshot(after, "preview-cube"));

    ASSERT_TRUE(stack.Undo(&document, &selected));
    const EditorEntity* undone = document.FindEntity("preview-cube");
    ASSERT_NE(undone, nullptr);
    EXPECT_FALSE(undone->editor_metadata.contains("tool.foldout"));
    EXPECT_EQ(selected, "preview-cube");

    ASSERT_TRUE(stack.Redo(&document, &selected));
    const EditorEntity* redone = document.FindEntity("preview-cube");
    ASSERT_NE(redone, nullptr);
    ASSERT_TRUE(redone->editor_metadata.contains("tool.foldout"));
    EXPECT_EQ(redone->editor_metadata.at("tool.foldout"), "open");
    EXPECT_EQ(selected, "preview-cube");
}

}  // namespace leisure::editor
