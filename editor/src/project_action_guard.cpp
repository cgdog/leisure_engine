#include <leisure/editor/project_action_guard.h>

#include <utility>

namespace leisure::editor {

std::string_view ProjectActionLabel(ProjectAction action) {
    switch (action) {
    case ProjectAction::NewScene:
        return "New Scene";
    case ProjectAction::LoadScene:
        return "Load Scene";
    case ProjectAction::NewProject:
        return "New Project";
    case ProjectAction::OpenProject:
        return "Open Project";
    case ProjectAction::Exit:
        return "Exit";
    case ProjectAction::None:
        break;
    }
    return "Project Action";
}

EditorCloseAction DecideEditorCloseAction(
    bool in_play_mode,
    bool has_pending_project_action,
    bool has_dirty_material_draft,
    bool document_dirty) {
    if (in_play_mode) {
        return EditorCloseAction::StopPlayMode;
    }
    if (has_pending_project_action) {
        return EditorCloseAction::ShowPendingAction;
    }
    if (has_dirty_material_draft) {
        return EditorCloseAction::ShowDirtyMaterialDraft;
    }
    if (document_dirty) {
        return EditorCloseAction::RequestDirtyExit;
    }
    return EditorCloseAction::CloseNow;
}

ProjectActionDecision ProjectActionGuard::Request(
    ProjectActionRequest request, bool document_dirty) {
    if (request.action == ProjectAction::None) {
        return ProjectActionDecision::Ignored;
    }
    if (!document_dirty) {
        return ProjectActionDecision::ExecuteNow;
    }

    pending_request_ = std::move(request);
    return ProjectActionDecision::Deferred;
}

ProjectActionRequest ProjectActionGuard::ConsumePendingAction() {
    ProjectActionRequest request = std::move(pending_request_);
    pending_request_ = {};
    return request;
}

void ProjectActionGuard::RestorePendingAction(
    ProjectActionRequest request) {
    pending_request_ = std::move(request);
}

void ProjectActionGuard::Cancel() {
    pending_request_ = {};
}

}  // namespace leisure::editor
