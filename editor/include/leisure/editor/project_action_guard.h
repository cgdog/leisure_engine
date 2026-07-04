#pragma once

#include <filesystem>
#include <string_view>

namespace leisure::editor {

enum class ProjectAction {
    None,
    NewScene,
    LoadScene,
    NewProject,
    OpenProject,
    Exit,
};

struct ProjectActionRequest {
    ProjectAction action = ProjectAction::None;
    std::filesystem::path project_root;
    std::filesystem::path scene_path;
};

enum class ProjectActionDecision {
    Ignored,
    ExecuteNow,
    Deferred,
};

enum class EditorCloseAction {
    CloseNow,
    StopPlayMode,
    ShowPendingAction,
    ShowDirtyMaterialDraft,
    RequestDirtyExit,
};

std::string_view ProjectActionLabel(ProjectAction action);
EditorCloseAction DecideEditorCloseAction(bool in_play_mode,
                                          bool has_pending_project_action,
                                          bool has_dirty_material_draft,
                                          bool document_dirty);

class ProjectActionGuard {
public:
    ProjectActionDecision Request(ProjectActionRequest request,
                                  bool document_dirty);

    bool HasPendingAction() const {
        return pending_request_.action != ProjectAction::None;
    }
    const ProjectActionRequest& GetPendingAction() const {
        return pending_request_;
    }

    ProjectActionRequest ConsumePendingAction();
    void RestorePendingAction(ProjectActionRequest request);
    void Cancel();

private:
    ProjectActionRequest pending_request_;
};

}  // namespace leisure::editor
