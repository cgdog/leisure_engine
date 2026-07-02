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

}  // namespace leisure::editor
