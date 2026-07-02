#include <leisure/editor/editor_project.h>

#include <string>
#include <system_error>
#include <utility>

#include <leisure/serialization/save_system.h>

namespace leisure::editor {
namespace {

constexpr uint32_t kProjectSchemaVersion = 1;

std::string PathToStoredString(const std::filesystem::path& path) {
    return path.lexically_normal().generic_string();
}

std::filesystem::path StringToPath(std::string value) {
    return std::filesystem::path(std::move(value)).lexically_normal();
}

std::filesystem::path NormalizeUserPath(const std::filesystem::path& input) {
    if (input.empty()) {
        return {};
    }
    std::filesystem::path path = input;
    if (path.is_relative()) {
        path = std::filesystem::current_path() / path;
    }

    std::error_code error;
    std::filesystem::path canonical =
        std::filesystem::weakly_canonical(path, error);
    if (!error) {
        return canonical.lexically_normal();
    }
    return path.lexically_normal();
}

bool StartsWithParentReference(const std::filesystem::path& path) {
    auto it = path.begin();
    return it != path.end() && *it == "..";
}

}  // namespace

EditorProject EditorProject::CreateDefault(
    const std::filesystem::path& root) {
    EditorProject project;
    project.root = root.lexically_normal();
    const std::string name = project.root.filename().string();
    project.name = name.empty() ? "Untitled" : name;
    return project;
}

std::filesystem::path EditorProjectFilePath(
    const std::filesystem::path& root) {
    return root / std::filesystem::path(std::string(kEditorProjectFileName));
}

std::filesystem::path NormalizeProjectRootInput(
    const std::filesystem::path& input) {
    std::filesystem::path normalized = NormalizeUserPath(input);
    if (normalized.filename().string() ==
        std::string(kEditorProjectFileName)) {
        return normalized.parent_path().lexically_normal();
    }
    return normalized.lexically_normal();
}

std::filesystem::path ResolveProjectPath(
    const std::filesystem::path& root, const std::filesystem::path& path) {
    if (path.empty()) {
        return root.lexically_normal();
    }
    if (path.is_absolute()) {
        return path.lexically_normal();
    }
    return (root / path).lexically_normal();
}

std::filesystem::path MakeProjectRelativePath(
    const std::filesystem::path& root, const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }
    if (!path.is_absolute()) {
        return path.lexically_normal();
    }

    const std::filesystem::path normalized_root = root.lexically_normal();
    const std::filesystem::path normalized_path = path.lexically_normal();
    const std::filesystem::path relative =
        normalized_path.lexically_relative(normalized_root);
    if (relative.empty() || relative.is_absolute() ||
        StartsWithParentReference(relative)) {
        return normalized_path;
    }
    return relative.lexically_normal();
}

ProjectSerializer::ProjectSerializer() = default;

ProjectSaveResult ProjectSerializer::Save(
    const std::filesystem::path& path, const EditorProject& project) const {
    SaveSystem save_system({
        .current_schema_version = kProjectSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result = save_system.Save(path, ToValue(project));
    return {
        .success = result.success,
        .error = std::move(result.error),
    };
}

ProjectLoadResult ProjectSerializer::Load(
    const std::filesystem::path& path) const {
    SaveSystem save_system({
        .current_schema_version = kProjectSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });

    SaveLoadResult result = save_system.Load(path);
    ProjectLoadResult project_result;
    project_result.success = result.success;
    project_result.used_backup = result.used_backup;
    project_result.error = std::move(result.error);
    if (!result.success) {
        return project_result;
    }

    std::string error;
    if (!FromValue(result.payload, &project_result.project, &error)) {
        project_result.success = false;
        project_result.error = std::move(error);
        return project_result;
    }
    project_result.project.root = path.parent_path().lexically_normal();
    return project_result;
}

SerializationValue ProjectSerializer::ToValue(
    const EditorProject& project) const {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("name", project.name);
    value.Set("asset_root", PathToStoredString(project.asset_root));
    value.Set("startup_scene", PathToStoredString(project.startup_scene));

    SerializationValue editor = SerializationValue::MakeObject();
    editor.Set(
        "last_open_scene", PathToStoredString(project.last_open_scene));
    value.Set("editor", std::move(editor));
    return value;
}

bool ProjectSerializer::FromValue(
    const SerializationValue& value, EditorProject* project,
    std::string* error) const {
    if (!project) {
        if (error) {
            *error = "Project output is null";
        }
        return false;
    }
    if (!value.IsObject()) {
        if (error) {
            *error = "Project payload is not an object";
        }
        return false;
    }

    project->name = value.GetString("name", "Untitled");
    if (project->name.empty()) {
        project->name = "Untitled";
    }

    project->asset_root =
        StringToPath(value.GetString("asset_root", "assets"));
    if (project->asset_root.empty()) {
        project->asset_root = "assets";
    }

    project->startup_scene =
        StringToPath(value.GetString("startup_scene", "editor_scene.lescene"));
    if (project->startup_scene.empty()) {
        project->startup_scene = "editor_scene.lescene";
    }

    project->last_open_scene = project->startup_scene;
    if (const SerializationValue* editor = value.Find("editor")) {
        if (editor->IsObject()) {
            project->last_open_scene = StringToPath(
                editor->GetString(
                    "last_open_scene",
                    PathToStoredString(project->startup_scene)));
        }
    }
    if (project->last_open_scene.empty()) {
        project->last_open_scene = project->startup_scene;
    }
    return true;
}

}  // namespace leisure::editor
