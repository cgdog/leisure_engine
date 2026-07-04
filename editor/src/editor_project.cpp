#include <leisure/editor/editor_project.h>

#include <algorithm>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <leisure/serialization/save_system.h>

namespace leisure::editor {
namespace {

constexpr uint32_t kProjectSchemaVersion = 1;
constexpr uint32_t kEditorSettingsSchemaVersion = 1;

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

std::string OperationLabel(EditorFileOperation operation) {
    switch (operation) {
        case EditorFileOperation::Save:
            return "save";
        case EditorFileOperation::Load:
            return "load";
    }
    return "open";
}

std::string PathOrPlaceholder(const std::filesystem::path& path) {
    if (path.empty()) {
        return "<empty>";
    }
    return path.lexically_normal().generic_string();
}

std::string BoolLabel(bool value) {
    return value ? "yes" : "no";
}

std::string BuildFileOperationDiagnostic(
    EditorFileOperation operation,
    const std::filesystem::path& path,
    std::string_view error,
    std::string_view empty_path_suggestion,
    std::string_view missing_load_suggestion,
    std::string_view load_format_suggestion,
    std::string_view save_fallback_suggestion) {
    const std::filesystem::path normalized_path = path.lexically_normal();
    const std::filesystem::path parent = normalized_path.parent_path();
    const std::filesystem::path backup =
        std::filesystem::path(normalized_path.string() + ".bak");

    std::error_code fs_error;
    const bool path_exists =
        !normalized_path.empty() &&
        std::filesystem::exists(normalized_path, fs_error);
    fs_error.clear();
    const bool path_is_directory =
        path_exists && std::filesystem::is_directory(normalized_path, fs_error);
    fs_error.clear();
    const bool path_is_regular =
        path_exists &&
        std::filesystem::is_regular_file(normalized_path, fs_error);
    fs_error.clear();
    const bool parent_exists =
        !parent.empty() && std::filesystem::exists(parent, fs_error);
    fs_error.clear();
    const bool parent_is_directory =
        parent_exists && std::filesystem::is_directory(parent, fs_error);
    fs_error.clear();
    const bool backup_exists =
        !normalized_path.empty() && std::filesystem::exists(backup, fs_error);

    std::ostringstream stream;
    stream << "Failed to " << OperationLabel(operation) << " '"
           << PathOrPlaceholder(normalized_path) << "'";
    if (!error.empty()) {
        stream << ": " << error;
    }
    stream << ". Target exists: " << BoolLabel(path_exists);
    if (path_exists) {
        stream << ", target type: "
               << (path_is_directory ? "directory" :
                   (path_is_regular ? "file" : "other"));
    }
    if (!parent.empty()) {
        stream << ". Parent: " << PathOrPlaceholder(parent)
               << " (exists: " << BoolLabel(parent_exists)
               << ", directory: " << BoolLabel(parent_is_directory) << ")";
    }
    if (backup_exists) {
        stream << ". Backup exists: " << backup.generic_string();
    }

    stream << ". Suggestion: ";
    if (normalized_path.empty()) {
        stream << empty_path_suggestion;
    } else if (operation == EditorFileOperation::Load) {
        if (!path_exists) {
            stream << missing_load_suggestion;
        } else if (path_is_directory) {
            stream << "choose a file path; the selected path is a directory.";
        } else {
            stream << load_format_suggestion;
        }
    } else {
        if (path_exists && path_is_directory) {
            stream << "choose a file path; the target path is a directory.";
        } else if (!parent.empty() && parent_exists && !parent_is_directory) {
            stream << "choose another location; the parent path is not a "
                      "directory.";
        } else {
            stream << save_fallback_suggestion;
        }
    }
    return stream.str();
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

std::string NormalizeRecentProjectPath(
    const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }
    return NormalizeProjectRootInput(path).lexically_normal().string();
}

std::vector<std::string> NormalizeRecentProjectList(
    const std::vector<std::string>& paths,
    size_t max_projects) {
    std::vector<std::string> normalized_paths;
    if (max_projects == 0) {
        return normalized_paths;
    }

    normalized_paths.reserve(std::min(paths.size(), max_projects));
    for (const std::string& path : paths) {
        const std::string normalized = NormalizeRecentProjectPath(path);
        if (normalized.empty()) {
            continue;
        }
        if (std::find(normalized_paths.begin(), normalized_paths.end(),
                      normalized) != normalized_paths.end()) {
            continue;
        }
        normalized_paths.push_back(normalized);
        if (normalized_paths.size() >= max_projects) {
            break;
        }
    }
    return normalized_paths;
}

void AddRecentProjectPath(
    std::vector<std::string>* recent_projects,
    const std::filesystem::path& path,
    size_t max_projects) {
    if (!recent_projects || max_projects == 0) {
        return;
    }

    const std::string normalized = NormalizeRecentProjectPath(path);
    if (normalized.empty()) {
        return;
    }

    std::vector<std::string> paths;
    paths.reserve(recent_projects->size() + 1);
    paths.push_back(normalized);
    paths.insert(paths.end(), recent_projects->begin(), recent_projects->end());
    *recent_projects = NormalizeRecentProjectList(paths, max_projects);
}

void RemoveRecentProjectPath(
    std::vector<std::string>* recent_projects,
    const std::filesystem::path& path) {
    if (!recent_projects) {
        return;
    }

    const std::string normalized = NormalizeRecentProjectPath(path);
    recent_projects->erase(
        std::remove(
            recent_projects->begin(), recent_projects->end(), normalized),
        recent_projects->end());
}

std::string BuildEditorFileOperationDiagnostic(
    EditorFileOperation operation,
    const std::filesystem::path& path,
    std::string_view error) {
    return BuildFileOperationDiagnostic(
        operation, path, error, "choose a valid project or scene path.",
        "verify the project root and scene path, or choose an existing "
        ".lescene/.leisureproject file.",
        "check the file format, schema version, checksum, and backup recovery "
        "state.",
        "check write permissions, available disk space, and whether another "
        "process is locking the file.");
}

std::string BuildEditorSettingsFileOperationDiagnostic(
    EditorFileOperation operation,
    const std::filesystem::path& path,
    std::string_view error) {
    return BuildFileOperationDiagnostic(
        operation, path, error, "choose a valid editor settings path.",
        "the editor can continue with default settings; verify the user config "
        "directory or recreate editor_settings.json.",
        "delete or repair editor_settings.json; the editor can recreate it "
        "with default settings on the next successful save.",
        "check user config write permissions, available disk space, and whether "
        "another process is locking editor_settings.json.");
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
    if (!result.success) {
        result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Save, path, result.error);
    }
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
        project_result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Load, path, project_result.error);
        return project_result;
    }

    std::string error;
    if (!FromValue(result.payload, &project_result.project, &error)) {
        project_result.success = false;
        project_result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Load, path, error);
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

EditorSettingsSerializer::EditorSettingsSerializer() = default;

EditorSettingsSaveResult EditorSettingsSerializer::Save(
    const std::filesystem::path& path,
    const EditorSettings& settings) const {
    SaveSystem save_system({
        .current_schema_version = kEditorSettingsSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result = save_system.Save(path, ToValue(settings));
    if (!result.success) {
        result.error = BuildEditorSettingsFileOperationDiagnostic(
            EditorFileOperation::Save, path, result.error);
    }
    return {
        .success = result.success,
        .error = std::move(result.error),
    };
}

EditorSettingsLoadResult EditorSettingsSerializer::Load(
    const std::filesystem::path& path) const {
    SaveSystem save_system({
        .current_schema_version = kEditorSettingsSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });

    SaveLoadResult result = save_system.Load(path);
    EditorSettingsLoadResult settings_result;
    settings_result.success = result.success;
    settings_result.used_backup = result.used_backup;
    settings_result.error = std::move(result.error);
    if (!result.success) {
        settings_result.error = BuildEditorSettingsFileOperationDiagnostic(
            EditorFileOperation::Load, path, settings_result.error);
        return settings_result;
    }

    std::string error;
    if (!FromValue(result.payload, &settings_result.settings, &error)) {
        settings_result.success = false;
        settings_result.error = BuildEditorSettingsFileOperationDiagnostic(
            EditorFileOperation::Load, path, error);
    }
    return settings_result;
}

SerializationValue EditorSettingsSerializer::ToValue(
    const EditorSettings& settings) const {
    SerializationValue value = SerializationValue::MakeObject();
    SerializationValue recent = SerializationValue::MakeArray();
    const std::vector<std::string> normalized_recent_projects =
        NormalizeRecentProjectList(settings.recent_projects,
                                   kMaxEditorRecentProjects);
    for (const std::string& path : normalized_recent_projects) {
        recent.AsArray().push_back(SerializationValue(path));
    }
    value.Set("recent_projects", std::move(recent));
    return value;
}

bool EditorSettingsSerializer::FromValue(
    const SerializationValue& value,
    EditorSettings* settings,
    std::string* error) const {
    if (!settings) {
        if (error) {
            *error = "Editor settings output is null";
        }
        return false;
    }
    if (!value.IsObject()) {
        if (error) {
            *error = "Editor settings payload is not an object";
        }
        return false;
    }

    settings->recent_projects.clear();
    std::vector<std::string> recent_project_paths;
    const SerializationValue* recent = value.Find("recent_projects");
    if (recent && recent->IsArray()) {
        for (const SerializationValue& entry : recent->AsArray()) {
            recent_project_paths.push_back(entry.GetString());
        }
    }
    settings->recent_projects = NormalizeRecentProjectList(
        recent_project_paths, kMaxEditorRecentProjects);
    return true;
}

}  // namespace leisure::editor
