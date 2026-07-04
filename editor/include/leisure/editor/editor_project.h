#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/serialization/serialization_value.h>

namespace leisure::editor {

inline constexpr std::string_view kEditorProjectFileName = ".leisureproject";
inline constexpr size_t kMaxEditorRecentProjects = 6;

enum class EditorFileOperation {
    Save,
    Load,
};

struct EditorProject {
    static EditorProject CreateDefault(const std::filesystem::path& root);

    std::string name = "Untitled";
    std::filesystem::path root;
    std::filesystem::path asset_root = "assets";
    std::filesystem::path startup_scene = "editor_scene.lescene";
    std::filesystem::path last_open_scene = "editor_scene.lescene";
};

struct ProjectSaveResult {
    bool success = false;
    std::string error;
};

struct ProjectLoadResult {
    bool success = false;
    bool used_backup = false;
    std::string error;
    EditorProject project;
};

struct EditorSettings {
    std::vector<std::string> recent_projects;
};

struct EditorSettingsSaveResult {
    bool success = false;
    std::string error;
};

struct EditorSettingsLoadResult {
    bool success = false;
    bool used_backup = false;
    std::string error;
    EditorSettings settings;
};

std::filesystem::path EditorProjectFilePath(
    const std::filesystem::path& root);
std::filesystem::path NormalizeProjectRootInput(
    const std::filesystem::path& input);
std::filesystem::path ResolveProjectPath(
    const std::filesystem::path& root, const std::filesystem::path& path);
std::filesystem::path MakeProjectRelativePath(
    const std::filesystem::path& root, const std::filesystem::path& path);
std::string NormalizeRecentProjectPath(
    const std::filesystem::path& path);
std::vector<std::string> NormalizeRecentProjectList(
    const std::vector<std::string>& paths,
    size_t max_projects = kMaxEditorRecentProjects);
void AddRecentProjectPath(
    std::vector<std::string>* recent_projects,
    const std::filesystem::path& path,
    size_t max_projects = kMaxEditorRecentProjects);
void RemoveRecentProjectPath(
    std::vector<std::string>* recent_projects,
    const std::filesystem::path& path);
std::string BuildEditorFileOperationDiagnostic(
    EditorFileOperation operation,
    const std::filesystem::path& path,
    std::string_view error);
std::string BuildEditorSettingsFileOperationDiagnostic(
    EditorFileOperation operation,
    const std::filesystem::path& path,
    std::string_view error);

class ProjectSerializer {
public:
    ProjectSerializer();

    ProjectSaveResult Save(const std::filesystem::path& path,
                           const EditorProject& project) const;
    ProjectLoadResult Load(const std::filesystem::path& path) const;

    SerializationValue ToValue(const EditorProject& project) const;
    bool FromValue(const SerializationValue& value, EditorProject* project,
                   std::string* error) const;
};

class EditorSettingsSerializer {
public:
    EditorSettingsSerializer();

    EditorSettingsSaveResult Save(
        const std::filesystem::path& path,
        const EditorSettings& settings) const;
    EditorSettingsLoadResult Load(
        const std::filesystem::path& path) const;

    SerializationValue ToValue(const EditorSettings& settings) const;
    bool FromValue(const SerializationValue& value,
                   EditorSettings* settings,
                   std::string* error) const;
};

}  // namespace leisure::editor
