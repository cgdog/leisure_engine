#include "core/model_importer_registry.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace leisure::detail {
namespace {

constexpr ModelImporterDescriptor kGLTFImporter{
    ModelImporterBackend::GLTF, "TinyGLTF"};
constexpr ModelImporterDescriptor kFBXImporter{
    ModelImporterBackend::FBX, "ufbx"};

} // namespace

const ModelImporterDescriptor *
FindModelImporter(std::string_view extension) {
  std::string normalized(extension);
  std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                 [](unsigned char value) {
                   return static_cast<char>(std::tolower(value));
                 });
  if (normalized == ".gltf" || normalized == ".glb") {
    return &kGLTFImporter;
  }
  if (normalized == ".fbx") {
    return &kFBXImporter;
  }
  return nullptr;
}

std::string SupportedModelExtensions() { return ".gltf, .glb, .fbx"; }

} // namespace leisure::detail
