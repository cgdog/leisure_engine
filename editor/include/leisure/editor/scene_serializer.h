#pragma once

#include <filesystem>
#include <string>

#include <leisure/editor/editor_document.h>
#include <leisure/serialization/serialization_value.h>

namespace leisure::editor {

struct SceneSaveResult {
    bool success = false;
    std::string error;
};

struct SceneLoadResult {
    bool success = false;
    bool used_backup = false;
    std::string error;
    EditorDocument document;
};

class SceneSerializer {
public:
    SceneSerializer();

    SceneSaveResult Save(const std::filesystem::path& path,
                         const EditorDocument& document) const;
    SceneLoadResult Load(const std::filesystem::path& path) const;

    SerializationValue ToValue(const EditorDocument& document) const;
    bool FromValue(const SerializationValue& value, EditorDocument* document,
                   std::string* error) const;
};

}  // namespace leisure::editor
