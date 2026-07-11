#pragma once

#include <string>
#include <string_view>

namespace leisure::detail {

/** Private parser backend selected by the format-neutral model API. */
enum class ModelImporterBackend {
  GLTF,
  FBX,
};

struct ModelImporterDescriptor {
  ModelImporterBackend backend;
  std::string_view name;
};

/** Finds an importer by a case-insensitive extension including the dot. */
const ModelImporterDescriptor *
FindModelImporter(std::string_view extension);

/** Stable user-facing list used by unsupported-format diagnostics. */
std::string SupportedModelExtensions();

} // namespace leisure::detail
