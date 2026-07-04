#include <leisure/editor/editor_play_session.h>
#include <leisure/editor/editor_status.h>

#include <utility>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

EditorStateSnapshot Snapshot(
    const EditorDocument& document, EditorEntityId selected_entity_id) {
    return {
        .document = document,
        .selected_entity_id = std::move(selected_entity_id),
    };
}

}  // namespace

TEST(EditorPlaySessionTest, BeginStoresEditSnapshot) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetDirty(true);
    EditorPlaySession session;

    ASSERT_TRUE(session.Begin(Snapshot(document, "preview-cube")));

    EXPECT_EQ(session.GetMode(), EditorMode::Play);
    EXPECT_TRUE(session.IsPlaying());
    EXPECT_TRUE(session.IsInPlayMode());
    EXPECT_TRUE(session.HasSnapshot());
    EXPECT_FALSE(session.Begin(Snapshot(document, "editor-camera")));
}

TEST(EditorPlaySessionTest, PauseAndResumeOnlyWorkInsidePlayMode) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorPlaySession session;

    EXPECT_FALSE(session.Pause());
    EXPECT_FALSE(session.Resume());

    ASSERT_TRUE(session.Begin(Snapshot(document, "preview-cube")));
    ASSERT_TRUE(session.Pause());

    EXPECT_EQ(session.GetMode(), EditorMode::Paused);
    EXPECT_TRUE(session.IsPaused());
    EXPECT_FALSE(session.Pause());

    ASSERT_TRUE(session.Resume());

    EXPECT_EQ(session.GetMode(), EditorMode::Play);
    EXPECT_TRUE(session.IsPlaying());
    EXPECT_FALSE(session.Resume());
}

TEST(EditorPlaySessionTest, StopRestoresSnapshotDocumentAndSelection) {
    EditorDocument edit_document = EditorDocument::CreateDefault();
    edit_document.SetDirty(true);
    const EditorEntityId edit_selection = "preview-cube";

    EditorPlaySession session;
    ASSERT_TRUE(session.Begin(Snapshot(edit_document, edit_selection)));

    EditorDocument runtime_document = edit_document;
    ASSERT_TRUE(runtime_document.DeleteEntity("preview-cube"));
    runtime_document.SetDirty(false);
    EditorEntityId runtime_selection = "editor-camera";

    ASSERT_TRUE(session.Stop(&runtime_document, &runtime_selection));

    EXPECT_EQ(session.GetMode(), EditorMode::Edit);
    EXPECT_FALSE(session.HasSnapshot());
    EXPECT_TRUE(runtime_document.ContainsEntity("preview-cube"));
    EXPECT_TRUE(runtime_document.IsDirty());
    EXPECT_EQ(runtime_selection, edit_selection);
}

TEST(EditorPlaySessionTest, StopRestoresSnapshotFromPausedMode) {
    EditorDocument edit_document = EditorDocument::CreateDefault();
    const EditorEntityId edit_selection = "preview-cube";

    EditorPlaySession session;
    ASSERT_TRUE(session.Begin(Snapshot(edit_document, edit_selection)));
    ASSERT_TRUE(session.Pause());

    EditorDocument runtime_document = edit_document;
    ASSERT_TRUE(runtime_document.DeleteEntity("preview-cube"));
    EditorEntityId runtime_selection = "editor-camera";

    ASSERT_TRUE(session.Stop(&runtime_document, &runtime_selection));

    EXPECT_TRUE(session.IsEditing());
    EXPECT_TRUE(runtime_document.ContainsEntity("preview-cube"));
    EXPECT_EQ(runtime_selection, edit_selection);
}

TEST(EditorPlaySessionTest, CancelDiscardsSnapshotWithoutRestore) {
    EditorDocument document = EditorDocument::CreateDefault();
    EditorPlaySession session;
    ASSERT_TRUE(session.Begin(Snapshot(document, "preview-cube")));

    session.Cancel();

    EXPECT_TRUE(session.IsEditing());
    EXPECT_FALSE(session.HasSnapshot());
    EXPECT_FALSE(session.Stop(&document, nullptr));
}

TEST(EditorStatusTest, SummarizesDocumentState) {
    EditorDocument document = EditorDocument::CreateDefault();
    document.SetName("Gameplay");
    EditorEnvironmentData environment;
    environment.enabled = true;
    document.SetEnvironment(environment);
    EditorEntity* cube = document.FindEntity("preview-cube");
    ASSERT_NE(cube, nullptr);
    cube->visible = false;
    cube->has_physics_body = true;
    document.SetDirty(true);

    const EditorStatusSummary summary = BuildEditorStatusSummary({
        .project_name = "Demo",
        .project_root = "/tmp/demo_project",
        .scene_path = "scenes/main.lescene",
        .mode = EditorMode::Paused,
        .document = &document,
        .material_draft_dirty = true,
        .material_draft_path = "materials/paint.lematerial",
    });

    EXPECT_EQ(summary.project_name, "Demo");
    EXPECT_EQ(summary.project_root, "/tmp/demo_project");
    EXPECT_EQ(summary.scene_path, "scenes/main.lescene");
    EXPECT_EQ(summary.document_name, "Gameplay");
    EXPECT_EQ(summary.mode, EditorMode::Paused);
    EXPECT_TRUE(summary.dirty);
    EXPECT_EQ(summary.entity_count, 3u);
    EXPECT_EQ(summary.visible_entity_count, 2u);
    EXPECT_EQ(summary.mesh_count, 1u);
    EXPECT_EQ(summary.camera_count, 1u);
    EXPECT_EQ(summary.light_count, 1u);
    EXPECT_EQ(summary.physics_body_count, 1u);
    EXPECT_TRUE(summary.environment_enabled);
    EXPECT_EQ(summary.active_camera_id, "editor-camera");
    EXPECT_TRUE(summary.material_draft_dirty);
    EXPECT_EQ(summary.material_draft_path, "materials/paint.lematerial");

    const std::vector<std::string> lines = BuildEditorStatusLines(summary);
    ASSERT_EQ(lines.size(), 9u);
    EXPECT_EQ(lines[1], "Mode: Paused");
    EXPECT_EQ(lines[3], "Document: Gameplay (dirty)");
    EXPECT_EQ(lines[4],
              "Material draft: materials/paint.lematerial (dirty)");
    EXPECT_EQ(lines[6], "Components: Mesh 1, Camera 1, Light 1, Physics 1");
    EXPECT_EQ(lines[8], "Environment: enabled");
}

TEST(EditorStatusTest, HandlesMissingDocument) {
    const EditorStatusSummary summary = BuildEditorStatusSummary({
        .mode = EditorMode::Edit,
        .document = nullptr,
    });

    EXPECT_EQ(summary.project_name, "<none>");
    EXPECT_EQ(summary.project_root, "<none>");
    EXPECT_EQ(summary.scene_path, "<none>");
    EXPECT_EQ(summary.document_name, "<none>");
    EXPECT_FALSE(summary.dirty);
    EXPECT_EQ(summary.entity_count, 0u);
    EXPECT_FALSE(summary.material_draft_dirty);
    EXPECT_EQ(summary.material_draft_path, "<none>");

    const std::vector<std::string> lines = BuildEditorStatusLines(summary);
    ASSERT_EQ(lines.size(), 9u);
    EXPECT_EQ(lines[0], "Project: <none>");
    EXPECT_EQ(lines[3], "Document: <none> (clean)");
    EXPECT_EQ(lines[4], "Material draft: <none> (clean)");
    EXPECT_EQ(lines[7], "Active camera: <none>");
}

}  // namespace leisure::editor
