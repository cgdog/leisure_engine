#include <leisure/editor/editor_play_session.h>

#include <utility>

namespace leisure::editor {

std::string_view EditorModeLabel(EditorMode mode) {
    switch (mode) {
        case EditorMode::Edit:
            return "Edit";
        case EditorMode::Play:
            return "Play";
        case EditorMode::Paused:
            return "Paused";
    }
    return "Unknown";
}

bool EditorPlaySession::Begin(EditorStateSnapshot snapshot) {
    if (!IsEditing()) {
        return false;
    }

    snapshot_ = std::move(snapshot);
    mode_ = EditorMode::Play;
    return true;
}

bool EditorPlaySession::Pause() {
    if (!IsPlaying()) {
        return false;
    }

    mode_ = EditorMode::Paused;
    return true;
}

bool EditorPlaySession::Resume() {
    if (!IsPaused()) {
        return false;
    }

    mode_ = EditorMode::Play;
    return true;
}

bool EditorPlaySession::Stop(
    EditorDocument* document, EditorEntityId* selected_entity_id) {
    if (IsEditing() || !snapshot_) {
        return false;
    }

    if (document) {
        *document = snapshot_->document;
    }
    if (selected_entity_id) {
        *selected_entity_id = snapshot_->selected_entity_id;
    }
    snapshot_.reset();
    mode_ = EditorMode::Edit;
    return true;
}

void EditorPlaySession::Cancel() {
    snapshot_.reset();
    mode_ = EditorMode::Edit;
}

}  // namespace leisure::editor
