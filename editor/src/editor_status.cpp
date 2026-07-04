#include <leisure/editor/editor_status.h>

#include <string_view>

namespace leisure::editor {
namespace {

std::string PathLabel(const std::filesystem::path& path) {
    if (path.empty()) {
        return "<none>";
    }
    return path.lexically_normal().generic_string();
}

std::string TextLabel(const std::string& text) {
    return text.empty() ? "<none>" : text;
}

std::string CountLabel(size_t count) {
    return std::to_string(static_cast<unsigned long long>(count));
}

}  // namespace

EditorStatusSummary BuildEditorStatusSummary(
    const EditorStatusContext& context) {
    EditorStatusSummary summary;
    summary.project_name = TextLabel(context.project_name);
    summary.project_root = PathLabel(context.project_root);
    summary.scene_path = PathLabel(context.scene_path);
    summary.mode = context.mode;
    summary.material_draft_dirty = context.material_draft_dirty;
    summary.material_draft_path = TextLabel(context.material_draft_path);

    const EditorDocument* document = context.document;
    if (!document) {
        summary.document_name = "<none>";
        return summary;
    }

    summary.document_name = TextLabel(document->GetName());
    summary.dirty = document->IsDirty();
    summary.active_camera_id = document->GetActiveCameraId();
    summary.environment_enabled = document->GetEnvironment().enabled;

    for (const EditorEntity& entity : document->GetEntities()) {
        ++summary.entity_count;
        if (entity.visible) {
            ++summary.visible_entity_count;
        }
        if (entity.has_mesh) {
            ++summary.mesh_count;
        }
        if (entity.has_camera) {
            ++summary.camera_count;
        }
        if (entity.has_light) {
            ++summary.light_count;
        }
        if (entity.has_physics_body) {
            ++summary.physics_body_count;
        }
    }

    return summary;
}

std::vector<std::string> BuildEditorStatusLines(
    const EditorStatusSummary& summary) {
    return {
        "Project: " + summary.project_name,
        "Mode: " + std::string(EditorModeLabel(summary.mode)),
        "Scene: " + summary.scene_path,
        "Document: " + summary.document_name +
            (summary.dirty ? " (dirty)" : " (clean)"),
        "Material draft: " + summary.material_draft_path +
            (summary.material_draft_dirty ? " (dirty)" : " (clean)"),
        "Entities: " + CountLabel(summary.entity_count) + " (visible " +
            CountLabel(summary.visible_entity_count) + ")",
        "Components: Mesh " + CountLabel(summary.mesh_count) + ", Camera " +
            CountLabel(summary.camera_count) + ", Light " +
            CountLabel(summary.light_count) + ", Physics " +
            CountLabel(summary.physics_body_count),
        "Active camera: " + TextLabel(summary.active_camera_id),
        std::string("Environment: ") +
            (summary.environment_enabled ? "enabled" : "disabled"),
    };
}

}  // namespace leisure::editor
