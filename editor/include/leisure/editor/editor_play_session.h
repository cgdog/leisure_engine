#pragma once

#include <optional>
#include <string_view>

#include <leisure/editor/editor_command.h>

namespace leisure::editor {

enum class EditorMode {
    Edit,
    Play,
    Paused,
};

std::string_view EditorModeLabel(EditorMode mode);

class EditorPlaySession {
public:
    EditorMode GetMode() const { return mode_; }
    bool IsEditing() const { return mode_ == EditorMode::Edit; }
    bool IsPlaying() const { return mode_ == EditorMode::Play; }
    bool IsPaused() const { return mode_ == EditorMode::Paused; }
    bool IsInPlayMode() const { return !IsEditing(); }
    bool HasSnapshot() const { return snapshot_.has_value(); }

    bool Begin(EditorStateSnapshot snapshot);
    bool Pause();
    bool Resume();
    bool Stop(EditorDocument* document, EditorEntityId* selected_entity_id);
    void Cancel();

private:
    EditorMode mode_ = EditorMode::Edit;
    std::optional<EditorStateSnapshot> snapshot_;
};

}  // namespace leisure::editor
