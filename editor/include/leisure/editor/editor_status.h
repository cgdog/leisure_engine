#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include <leisure/editor/editor_document.h>
#include <leisure/editor/editor_play_session.h>

namespace leisure::editor {

struct EditorStatusContext {
    std::string project_name;
    std::filesystem::path project_root;
    std::filesystem::path scene_path;
    EditorMode mode = EditorMode::Edit;
    const EditorDocument* document = nullptr;
    bool material_draft_dirty = false;
    std::string material_draft_path;
};

struct EditorStatusSummary {
    std::string project_name;
    std::string project_root;
    std::string scene_path;
    std::string document_name;
    EditorMode mode = EditorMode::Edit;
    bool dirty = false;
    size_t entity_count = 0;
    size_t visible_entity_count = 0;
    size_t mesh_count = 0;
    size_t camera_count = 0;
    size_t light_count = 0;
    size_t physics_body_count = 0;
    bool environment_enabled = false;
    std::string active_camera_id;
    bool material_draft_dirty = false;
    std::string material_draft_path;
};

EditorStatusSummary BuildEditorStatusSummary(
    const EditorStatusContext& context);
std::vector<std::string> BuildEditorStatusLines(
    const EditorStatusSummary& summary);

}  // namespace leisure::editor
