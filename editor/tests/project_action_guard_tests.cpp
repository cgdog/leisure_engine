#include <leisure/editor/project_action_guard.h>

#include <filesystem>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

ProjectActionRequest MakeRequest(ProjectAction action) {
    ProjectActionRequest request;
    request.action = action;
    return request;
}

}  // namespace

TEST(ProjectActionGuardTest, CleanDocumentExecutesImmediately) {
    ProjectActionGuard guard;
    ProjectActionRequest request = MakeRequest(ProjectAction::LoadScene);
    request.scene_path = "scenes/main.lescene";

    EXPECT_EQ(guard.Request(request, false),
              ProjectActionDecision::ExecuteNow);
    EXPECT_FALSE(guard.HasPendingAction());
}

TEST(ProjectActionGuardTest, DirtyDocumentDefersActionWithPayload) {
    ProjectActionGuard guard;
    ProjectActionRequest request = MakeRequest(ProjectAction::OpenProject);
    request.project_root = "ExampleProject";

    EXPECT_EQ(guard.Request(request, true),
              ProjectActionDecision::Deferred);
    ASSERT_TRUE(guard.HasPendingAction());
    EXPECT_EQ(guard.GetPendingAction().action, ProjectAction::OpenProject);
    EXPECT_EQ(guard.GetPendingAction().project_root,
              std::filesystem::path("ExampleProject"));
}

TEST(ProjectActionGuardTest, ConsumeClearsAndRestoreKeepsPendingAction) {
    ProjectActionGuard guard;
    ProjectActionRequest request = MakeRequest(ProjectAction::NewProject);
    request.project_root = "NewProject";
    ASSERT_EQ(guard.Request(request, true),
              ProjectActionDecision::Deferred);

    ProjectActionRequest pending = guard.ConsumePendingAction();
    EXPECT_FALSE(guard.HasPendingAction());
    EXPECT_EQ(pending.action, ProjectAction::NewProject);

    guard.RestorePendingAction(std::move(pending));
    ASSERT_TRUE(guard.HasPendingAction());
    EXPECT_EQ(guard.GetPendingAction().action, ProjectAction::NewProject);
    EXPECT_EQ(guard.GetPendingAction().project_root,
              std::filesystem::path("NewProject"));
}

TEST(ProjectActionGuardTest, CancelClearsPendingAction) {
    ProjectActionGuard guard;
    ASSERT_EQ(guard.Request(MakeRequest(ProjectAction::Exit), true),
              ProjectActionDecision::Deferred);

    guard.Cancel();

    EXPECT_FALSE(guard.HasPendingAction());
    EXPECT_EQ(guard.GetPendingAction().action, ProjectAction::None);
}

TEST(ProjectActionGuardTest, DirtyRequestReplacesPreviousPendingAction) {
    ProjectActionGuard guard;
    ASSERT_EQ(guard.Request(MakeRequest(ProjectAction::NewScene), true),
              ProjectActionDecision::Deferred);

    ProjectActionRequest request = MakeRequest(ProjectAction::LoadScene);
    request.scene_path = "scenes/other.lescene";
    ASSERT_EQ(guard.Request(request, true),
              ProjectActionDecision::Deferred);

    EXPECT_EQ(guard.GetPendingAction().action, ProjectAction::LoadScene);
    EXPECT_EQ(guard.GetPendingAction().scene_path,
              std::filesystem::path("scenes/other.lescene"));
}

TEST(ProjectActionGuardTest, NoneRequestIsIgnored) {
    ProjectActionGuard guard;

    EXPECT_EQ(guard.Request(MakeRequest(ProjectAction::None), true),
              ProjectActionDecision::Ignored);
    EXPECT_FALSE(guard.HasPendingAction());
}

}  // namespace leisure::editor
