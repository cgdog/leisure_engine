#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include <leisure/serialization/serialization_value.h>

namespace leisure::editor {

inline constexpr std::string_view kEditorProjectFileName = ".leisureproject";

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

std::filesystem::path EditorProjectFilePath(
    const std::filesystem::path& root);
std::filesystem::path NormalizeProjectRootInput(
    const std::filesystem::path& input);
std::filesystem::path ResolveProjectPath(
    const std::filesystem::path& root, const std::filesystem::path& path);
std::filesystem::path MakeProjectRelativePath(
    const std::filesystem::path& root, const std::filesystem::path& path);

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

}  // namespace leisure::editor
