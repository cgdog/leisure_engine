#include "leisure/render/shader_asset.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <unordered_set>

#include <json.hpp>

#include "core/utf8_path.h"
#include "leisure/core/resource_locator.h"

namespace leisure {
namespace {

using Json = nlohmann::json;

ShaderAssetLoadResult Failure(ShaderAssetError error, std::string identifier,
                              std::string message) {
  ShaderAssetLoadResult result;
  result.identifier = std::move(identifier);
  result.error = error;
  result.message = std::move(message);
  return result;
}

std::string CanonicalIdentifier(const ResourceLocation &location) {
  return location.scheme + "://" + GenericPathToUtf8(location.relative_path);
}

bool ParseIncludeDirective(std::string_view line, std::string *include_path) {
  size_t index = 0;
  while (index < line.size() && (line[index] == ' ' || line[index] == '\t')) {
    ++index;
  }
  if (index >= line.size() || line[index++] != '#')
    return false;
  while (index < line.size() && (line[index] == ' ' || line[index] == '\t')) {
    ++index;
  }
  constexpr std::string_view directive = "include";
  if (line.substr(index, directive.size()) != directive)
    return false;
  index += directive.size();
  while (index < line.size() && (line[index] == ' ' || line[index] == '\t')) {
    ++index;
  }
  if (index >= line.size() || (line[index] != '"' && line[index] != '<')) {
    return false;
  }
  const char close = line[index++] == '"' ? '"' : '>';
  const size_t end = line.find(close, index);
  if (end == std::string_view::npos || end == index)
    return false;
  *include_path = std::string(line.substr(index, end - index));
  return true;
}

bool LooksLikeIncludeDirective(std::string_view line) {
  size_t index = 0;
  while (index < line.size() && (line[index] == ' ' || line[index] == '\t')) {
    ++index;
  }
  if (index >= line.size() || line[index++] != '#')
    return false;
  while (index < line.size() && (line[index] == ' ' || line[index] == '\t')) {
    ++index;
  }
  return line.substr(index, 7) == "include";
}

bool ValidateDependencyRecursive(const ResourceLocator &locator,
                                 const ResourceLocation &source,
                                 std::unordered_set<std::string> *visited,
                                 ShaderDependencyValidationResult *result) {
  const std::string source_identifier = CanonicalIdentifier(source);
  if (!visited->insert(source_identifier).second)
    return true;
  std::ifstream stream(source.physical_path);
  if (!stream) {
    result->error = ShaderAssetError::ReadFailed;
    result->message =
        "Failed to read shader source " + ResourceLocator::Describe(source);
    return false;
  }
  std::string line;
  size_t line_number = 0;
  while (std::getline(stream, line)) {
    ++line_number;
    std::string include_path;
    if (!ParseIncludeDirective(line, &include_path)) {
      if (LooksLikeIncludeDirective(line)) {
        result->error = ShaderAssetError::InvalidReference;
        result->message =
            "Shader include must use a literal relative path at '" +
            source_identifier + ":" + std::to_string(line_number) + "'";
        return false;
      }
      continue;
    }
    const std::filesystem::path include = PathFromUtf8(include_path);
    if (include.is_absolute() || include.has_root_name() ||
        include.has_root_directory() ||
        include_path.find("://") != std::string::npos) {
      result->error = ShaderAssetError::InvalidReference;
      result->message = "Shader include must be relative at '" +
                        source_identifier + ":" + std::to_string(line_number) +
                        "': '" + include_path + "'";
      return false;
    }
    const std::filesystem::path logical_path =
        (source.relative_path.parent_path() / include).lexically_normal();
    const std::string candidate =
        source.scheme + "://" + GenericPathToUtf8(logical_path);
    const ResourceLocation dependency = locator.Resolve(candidate);
    if (!dependency.IsValid() || !dependency.exists) {
      result->error = ShaderAssetError::InvalidReference;
      result->message = "Invalid shader include at '" + source_identifier +
                        ":" + std::to_string(line_number) +
                        "': " + ResourceLocator::Describe(dependency);
      return false;
    }
    const std::string dependency_identifier = CanonicalIdentifier(dependency);
    result->dependencies.push_back(dependency_identifier);
    if (!ValidateDependencyRecursive(locator, dependency, visited, result)) {
      return false;
    }
  }
  return true;
}

bool HasOnlyKeys(const Json &object,
                 std::initializer_list<std::string_view> allowed,
                 std::string_view context, std::string *error) {
  if (!object.is_object()) {
    *error = std::string(context) + " must be an object";
    return false;
  }
  for (auto it = object.begin(); it != object.end(); ++it) {
    const bool known =
        std::any_of(allowed.begin(), allowed.end(),
                    [&](std::string_view key) { return it.key() == key; });
    if (!known) {
      *error =
          std::string(context) + " contains unknown member '" + it.key() + "'";
      return false;
    }
  }
  return true;
}

std::optional<ShaderPassType> ParsePassType(std::string_view value) {
  if (value == "Forward")
    return ShaderPassType::Forward;
  if (value == "ShadowCaster")
    return ShaderPassType::ShadowCaster;
  if (value == "DepthOnly")
    return ShaderPassType::DepthOnly;
  if (value == "GBuffer")
    return ShaderPassType::GBuffer;
  if (value == "Overlay")
    return ShaderPassType::Overlay;
  if (value == "Custom")
    return ShaderPassType::Custom;
  return std::nullopt;
}

std::optional<ShaderPropertyType> ParsePropertyType(std::string_view value) {
  if (value == "float")
    return ShaderPropertyType::Float;
  if (value == "int")
    return ShaderPropertyType::Int;
  if (value == "vector2")
    return ShaderPropertyType::Vector2;
  if (value == "vector3")
    return ShaderPropertyType::Vector3;
  if (value == "vector4")
    return ShaderPropertyType::Vector4;
  if (value == "matrix4")
    return ShaderPropertyType::Matrix4;
  if (value == "texture2D")
    return ShaderPropertyType::Texture2D;
  if (value == "textureCube")
    return ShaderPropertyType::TextureCube;
  return std::nullopt;
}

bool ReadFloat(const Json &value, float *destination) {
  if (!destination || !value.is_number())
    return false;
  const double parsed = value.get<double>();
  if (!std::isfinite(parsed) ||
      std::abs(parsed) >
          static_cast<double>(std::numeric_limits<float>::max())) {
    return false;
  }
  *destination = static_cast<float>(parsed);
  return true;
}

bool ReadInt32(const Json &value, int32_t *destination) {
  if (!destination || !value.is_number_integer())
    return false;
  if (value.is_number_unsigned()) {
    const uint64_t parsed = value.get<uint64_t>();
    if (parsed > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
      return false;
    *destination = static_cast<int32_t>(parsed);
    return true;
  }
  const int64_t parsed = value.get<int64_t>();
  if (parsed < std::numeric_limits<int32_t>::min() ||
      parsed > std::numeric_limits<int32_t>::max()) {
    return false;
  }
  *destination = static_cast<int32_t>(parsed);
  return true;
}

bool ReadVector(const Json &value, size_t size, float *destination) {
  if (!value.is_array() || value.size() != size)
    return false;
  for (size_t index = 0; index < size; ++index) {
    if (!ReadFloat(value[index], &destination[index]))
      return false;
  }
  return true;
}

bool ParsePropertyDefault(ShaderPropertyType type, const Json &value,
                          ShaderPropertyDefault *result) {
  switch (type) {
  case ShaderPropertyType::Float:
    {
    float parsed = 0.0f;
    if (!ReadFloat(value, &parsed))
      return false;
    *result = parsed;
    return true;
    }
  case ShaderPropertyType::Int:
    {
    int32_t parsed = 0;
    if (!ReadInt32(value, &parsed))
      return false;
    *result = parsed;
    return true;
    }
  case ShaderPropertyType::Vector2: {
    float components[2];
    if (!ReadVector(value, 2, components))
      return false;
    *result = Vec2(components[0], components[1]);
    return true;
  }
  case ShaderPropertyType::Vector3: {
    float components[3];
    if (!ReadVector(value, 3, components))
      return false;
    *result = Vec3(components[0], components[1], components[2]);
    return true;
  }
  case ShaderPropertyType::Vector4: {
    float components[4];
    if (!ReadVector(value, 4, components))
      return false;
    *result = Vec4(components[0], components[1], components[2], components[3]);
    return true;
  }
  case ShaderPropertyType::Matrix4: {
    float components[16];
    if (!ReadVector(value, 16, components))
      return false;
    Mat4 matrix(1.0f);
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) {
        matrix[column][row] = components[column * 4 + row];
      }
    }
    *result = matrix;
    return true;
  }
  case ShaderPropertyType::Texture2D:
  case ShaderPropertyType::TextureCube:
    if (!value.is_string())
      return false;
    *result = value.get<std::string>();
    return true;
  case ShaderPropertyType::Unknown:
    return false;
  }
  return false;
}

std::optional<std::string> ResolveReference(const ResourceLocator &locator,
                                            const ResourceLocation &asset,
                                            std::string_view reference,
                                            std::string *error) {
  if (reference.empty()) {
    *error = "shader stage source must not be empty";
    return std::nullopt;
  }
  std::string candidate;
  if (reference.find("://") != std::string_view::npos) {
    candidate = std::string(reference);
  } else {
    if (!reference.starts_with("./")) {
      *error = "relative shader stage source must start with './'";
      return std::nullopt;
    }
    const std::filesystem::path relative =
        (asset.relative_path.parent_path() /
         PathFromUtf8(reference.substr(2)))
            .lexically_normal();
    candidate = asset.scheme + "://" + GenericPathToUtf8(relative);
  }
  const ResourceLocation location = locator.Resolve(candidate);
  if (!location.IsValid() || !location.exists) {
    *error = ResourceLocator::Describe(location);
    return std::nullopt;
  }
  return CanonicalIdentifier(location);
}

bool ParseStage(const Json &json, const ResourceLocator &locator,
                const ResourceLocation &asset, ShaderStageSource *stage,
                std::string *error) {
  if (!HasOnlyKeys(json, {"source", "entry"}, "shader stage", error)) {
    return false;
  }
  if (!json.contains("source") || !json["source"].is_string()) {
    *error = "shader stage requires string member 'source'";
    return false;
  }
  const auto source = ResolveReference(
      locator, asset, json["source"].get<std::string>(), error);
  if (!source)
    return false;
  stage->resource_identifier = *source;
  if (json.contains("entry")) {
    if (!json["entry"].is_string() ||
        json["entry"].get<std::string>().empty()) {
      *error = "shader stage 'entry' must be a non-empty string";
      return false;
    }
    stage->entry_point = json["entry"].get<std::string>();
  }
  return true;
}

} // namespace

ShaderDependencyValidationResult
ValidateShaderSourceDependencies(const ResourceLocator &locator,
                                 std::string_view source_identifier) {
  ShaderDependencyValidationResult result;
  const ResourceLocation source = locator.Resolve(source_identifier);
  if (!source.IsValid()) {
    result.error = ShaderAssetError::InvalidIdentifier;
    result.message = ResourceLocator::Describe(source);
    return result;
  }
  if (!source.exists) {
    result.error = ShaderAssetError::MissingFile;
    result.message = ResourceLocator::Describe(source);
    return result;
  }
  std::unordered_set<std::string> visited;
  if (!ValidateDependencyRecursive(locator, source, &visited, &result)) {
    return result;
  }
  std::sort(result.dependencies.begin(), result.dependencies.end());
  result.dependencies.erase(
      std::unique(result.dependencies.begin(), result.dependencies.end()),
      result.dependencies.end());
  result.error = ShaderAssetError::None;
  return result;
}

bool ValidateShaderPropertyLayouts(
    const ShaderDesc &desc, const std::vector<ShaderLayout> &pass_layouts,
    std::string *error) {
  const auto fail = [&](const std::string &message) {
    if (error)
      *error = message;
    return false;
  };
  for (const ShaderPropertyDesc &property : desc.properties) {
    const bool declared_texture =
        property.type == ShaderPropertyType::Texture2D ||
        property.type == ShaderPropertyType::TextureCube;
    bool found = false;
    for (const ShaderLayout &layout : pass_layouts) {
      for (const ShaderProperty &reflected : layout.push_constant_properties) {
        if (reflected.name != property.name)
          continue;
        found = true;
        if (declared_texture || reflected.type != property.type) {
          return fail("Shader property '" + property.name +
                      "' does not match reflected push-constant type");
        }
      }
      for (const ShaderDescriptorBinding &reflected :
           layout.descriptor_bindings) {
        if (reflected.name != property.name)
          continue;
        found = true;
        if (!declared_texture || reflected.descriptor_type !=
                                     RHIDescriptorType::CombinedImageSampler) {
          return fail("Shader property '" + property.name +
                      "' does not match reflected texture binding");
        }
        const ShaderTextureDimension expected =
            property.type == ShaderPropertyType::TextureCube
                ? ShaderTextureDimension::TextureCube
                : ShaderTextureDimension::Texture2D;
        // The material schema uses texture2D for both single images and
        // shadow arrays. The pipeline still needs the exact reflected view.
        const bool is_array =
            expected == ShaderTextureDimension::Texture2D &&
            reflected.texture_dimension == ShaderTextureDimension::Texture2DArray;
        if (reflected.texture_dimension != expected && !is_array) {
          return fail("Shader texture property '" + property.name +
                      "' has the wrong reflected dimension");
        }
      }
    }
    if (!found) {
      return fail("Shader property '" + property.name +
                  "' was not found in any pass reflection layout");
    }
  }
  return true;
}

bool ValidateShaderMaterialParameters(const ShaderDesc &desc,
                                      const MaterialParameters &parameters,
                                      std::string *error) {
  if (desc.properties.empty()) {
    return true;
  }
  const auto find_property = [&](ParameterId id) {
    return std::find_if(desc.properties.begin(), desc.properties.end(),
                        [&](const ShaderPropertyDesc &property) {
                          return ParameterId::FromName(property.name) == id;
                        });
  };
  const auto fail = [&](const std::string &message) {
    if (error)
      *error = message;
    return false;
  };
  for (const auto &[id, value] : parameters.GetValuesById()) {
    const auto property = find_property(id);
    if (property == desc.properties.end()) {
      const std::string diagnostic_name = parameters.GetDiagnosticName(id);
      return fail("Material value '" +
                  (diagnostic_name.empty()
                       ? ("ParameterId " + std::to_string(id.value))
                       : diagnostic_name) +
                  "'" + " is not declared by Shader '" + desc.name + "'");
    }
    if (property->type != value.type) {
      return fail("Material value '" + property->name +
                  "' has a type that does not match Shader '" + desc.name +
                  "'");
    }
  }
  for (const auto &[id, texture] : parameters.GetTexturesById()) {
    (void)texture;
    const auto property = find_property(id);
    if (property == desc.properties.end()) {
      const std::string diagnostic_name = parameters.GetDiagnosticName(id);
      return fail("Material texture '" +
                  (diagnostic_name.empty()
                       ? ("ParameterId " + std::to_string(id.value))
                       : diagnostic_name) +
                  "'" + " is not declared by Shader '" + desc.name + "'");
    }
    if (property->type != ShaderPropertyType::Texture2D &&
        property->type != ShaderPropertyType::TextureCube) {
      return fail("Material texture '" + property->name +
                  "' does not reference a texture property in Shader '" +
                  desc.name + "'");
    }
  }
  return true;
}

bool MigrateShaderMaterialParameters(const ShaderDesc &desc,
                                     const MaterialParameters &source,
                                     MaterialParameters *migrated,
                                     MaterialSchemaMigrationReport *report,
                                     std::string *diagnostic) {
  if (!migrated) {
    if (diagnostic) {
      *diagnostic = "Material migration output is required";
    }
    return false;
  }
  MaterialSchemaMigrationReport local_report;
  if (desc.properties.empty()) {
    *migrated = source;
    local_report.preserved = static_cast<uint32_t>(
        source.GetValuesById().size() + source.GetTexturesById().size());
    if (report) {
      *report = local_report;
    }
    if (diagnostic) {
      diagnostic->clear();
    }
    return true;
  }

  MaterialParameters result;
  for (const auto &[id, binding] : source.GetBuffersById()) {
    const std::string name = source.GetDiagnosticName(id);
    if (name.empty()) {
      result.SetBuffer(id, binding.buffer, binding.offset, binding.range);
    } else {
      result.SetBuffer(name, binding.buffer, binding.offset, binding.range);
    }
  }
  std::unordered_set<ParameterId, ParameterIdHash> declared;
  declared.reserve(desc.properties.size());
  const auto apply_default = [&](const ShaderPropertyDesc &property) {
    if (const auto *value = std::get_if<float>(&property.default_value)) {
      result.SetFloat(property.name, *value);
      return true;
    }
    if (const auto *value = std::get_if<int32_t>(&property.default_value)) {
      result.SetInt(property.name, *value);
      return true;
    }
    if (const auto *value = std::get_if<Vec2>(&property.default_value)) {
      result.SetVector2(property.name, *value);
      return true;
    }
    if (const auto *value = std::get_if<Vec3>(&property.default_value)) {
      result.SetVector3(property.name, *value);
      return true;
    }
    if (const auto *value = std::get_if<Vec4>(&property.default_value)) {
      result.SetVector4(property.name, *value);
      return true;
    }
    if (const auto *value = std::get_if<Mat4>(&property.default_value)) {
      result.SetMatrix4(property.name, *value);
      return true;
    }
    return false;
  };

  for (const ShaderPropertyDesc &property : desc.properties) {
    const ParameterId property_id = ParameterId::FromName(property.name);
    declared.insert(property_id);
    const bool texture_property =
        property.type == ShaderPropertyType::Texture2D ||
        property.type == ShaderPropertyType::TextureCube;
    const MaterialValue *existing_value = source.GetValue(property_id);
    const auto existing_texture = source.GetTexturesById().find(property_id);
    if (texture_property) {
      if (existing_texture != source.GetTexturesById().end()) {
        result.SetTexture(property.name, existing_texture->second);
        ++local_report.preserved;
      } else if (existing_value) {
        ++local_report.type_resets;
      }
      continue;
    }
    if (existing_value && existing_value->type == property.type) {
      result.SetValue(property.name, *existing_value);
      ++local_report.preserved;
      continue;
    }
    const bool wrong_type =
        existing_value || existing_texture != source.GetTexturesById().end();
    if (wrong_type) {
      ++local_report.type_resets;
    }
    if (apply_default(property)) {
      ++local_report.defaults_added;
    }
  }

  for (const auto &[id, value] : source.GetValuesById()) {
    if (!declared.contains(id)) {
      ++local_report.removed;
    }
  }
  for (const auto &[id, texture] : source.GetTexturesById()) {
    if (!declared.contains(id)) {
      ++local_report.removed;
    }
  }
  *migrated = std::move(result);
  if (report) {
    *report = local_report;
  }
  if (diagnostic) {
    std::ostringstream stream;
    stream << "Material schema migration for Shader '" << desc.name
           << "': preserved=" << local_report.preserved
           << ", defaults=" << local_report.defaults_added
           << ", type_resets=" << local_report.type_resets
           << ", removed=" << local_report.removed;
    *diagnostic = stream.str();
  }
  return true;
}

bool MigrateShaderMaterialOverrides(const ShaderDesc &desc,
                                    const MaterialParameters &source,
                                    MaterialParameters *migrated,
                                    MaterialSchemaMigrationReport *report) {
  if (!migrated) {
    return false;
  }
  if (desc.properties.empty()) {
    *migrated = source;
    if (report) {
      *report = {
          .preserved = static_cast<uint32_t>(source.GetValuesById().size() +
                                             source.GetTexturesById().size()),
      };
    }
    return true;
  }
  MaterialParameters result;
  MaterialSchemaMigrationReport local_report;
  for (const auto &[id, binding] : source.GetBuffersById()) {
    const std::string name = source.GetDiagnosticName(id);
    if (name.empty()) {
      result.SetBuffer(id, binding.buffer, binding.offset, binding.range);
    } else {
      result.SetBuffer(name, binding.buffer, binding.offset, binding.range);
    }
  }
  const auto find_property = [&](ParameterId id) {
    return std::find_if(desc.properties.begin(), desc.properties.end(),
                        [&](const ShaderPropertyDesc &property) {
                          return ParameterId::FromName(property.name) == id;
                        });
  };
  for (const auto &[id, value] : source.GetValuesById()) {
    const auto property = find_property(id);
    if (property == desc.properties.end()) {
      ++local_report.removed;
    } else if (property->type != value.type) {
      ++local_report.type_resets;
    } else {
      result.SetValue(property->name, value);
      ++local_report.preserved;
    }
  }
  for (const auto &[id, texture] : source.GetTexturesById()) {
    const auto property = find_property(id);
    if (property == desc.properties.end()) {
      ++local_report.removed;
    } else if (property->type != ShaderPropertyType::Texture2D &&
               property->type != ShaderPropertyType::TextureCube) {
      ++local_report.type_resets;
    } else {
      result.SetTexture(property->name, texture);
      ++local_report.preserved;
    }
  }
  *migrated = std::move(result);
  if (report) {
    *report = local_report;
  }
  return true;
}

ShaderAssetLoadResult LoadShaderAsset(const ResourceLocator &locator,
                                      std::string_view identifier) {
  const ResourceLocation asset = locator.Resolve(identifier);
  if (!asset.IsValid()) {
    return Failure(ShaderAssetError::InvalidIdentifier, std::string(identifier),
                   ResourceLocator::Describe(asset));
  }
  const std::string canonical_identifier = CanonicalIdentifier(asset);
  if (asset.physical_path.extension() != ".leshader") {
    return Failure(ShaderAssetError::InvalidIdentifier, canonical_identifier,
                   "Shader asset identifier must use the .leshader extension");
  }
  if (!asset.exists) {
    return Failure(ShaderAssetError::MissingFile, canonical_identifier,
                   ResourceLocator::Describe(asset));
  }

  std::ifstream stream(asset.physical_path);
  if (!stream) {
    return Failure(ShaderAssetError::ReadFailed, canonical_identifier,
                   "Failed to open " + ResourceLocator::Describe(asset));
  }
  Json root = Json::parse(stream, nullptr, false);
  if (root.is_discarded()) {
    return Failure(ShaderAssetError::InvalidJson, canonical_identifier,
                   "Invalid .leshader JSON");
  }

  std::string error;
  if (!HasOnlyKeys(root,
                   {"name", "properties", "keywords", "passes",
                    "frame_inputs"},
                   "Shader asset", &error)) {
    return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                   error);
  }
  if (!root.contains("name") || !root["name"].is_string() ||
      root["name"].get<std::string>().empty()) {
    return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                   "Shader asset requires non-empty string member 'name'");
  }
  if (!root.contains("passes") || !root["passes"].is_array() ||
      root["passes"].empty()) {
    return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                   "Shader asset requires non-empty array member 'passes'");
  }

  ShaderDesc desc;
  desc.name = root["name"].get<std::string>();
  if (root.contains("frame_inputs")) {
    if (!root["frame_inputs"].is_array()) {
      return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                     "Shader 'frame_inputs' must be an array");
    }
    std::unordered_set<std::string> frame_inputs;
    for (const Json &frame_input : root["frame_inputs"]) {
      if (!frame_input.is_string()) {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       "Shader frame input must be a string");
      }
      const std::string name = frame_input.get<std::string>();
      if (!frame_inputs.insert(name).second) {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       "Duplicate shader frame input '" + name + "'");
      }
      if (name == "scene_color") {
        desc.required_frame_inputs |=
            ShaderFrameInputBit(ShaderFrameInput::SceneColor);
      } else if (name == "scene_depth") {
        desc.required_frame_inputs |=
            ShaderFrameInputBit(ShaderFrameInput::SceneDepth);
      } else if (name == "composited_scene_color") {
        desc.required_frame_inputs |=
            ShaderFrameInputBit(ShaderFrameInput::CompositedSceneColor);
      } else {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       "Unknown shader frame input '" + name + "'");
      }
    }
  }
  if (root.contains("keywords")) {
    if (!root["keywords"].is_array()) {
      return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                     "Shader 'keywords' must be an array");
    }
    std::unordered_set<std::string> keywords;
    for (const Json &keyword : root["keywords"]) {
      if (!keyword.is_string() || keyword.get<std::string>().empty() ||
          !keywords.insert(keyword.get<std::string>()).second) {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       "Shader keywords must be unique non-empty strings");
      }
      desc.keywords.push_back(keyword.get<std::string>());
    }
  }
  if (root.contains("properties")) {
    if (!root["properties"].is_object()) {
      return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                     "Shader 'properties' must be an object");
    }
    for (auto it = root["properties"].begin(); it != root["properties"].end();
         ++it) {
      if (!HasOnlyKeys(it.value(), {"type", "default"},
                       "Shader property '" + it.key() + "'", &error) ||
          !it.value().contains("type") || !it.value()["type"].is_string()) {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       error.empty()
                           ? "Shader property requires string member 'type'"
                           : error);
      }
      const auto type =
          ParsePropertyType(it.value()["type"].get<std::string>());
      if (!type) {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       "Shader property '" + it.key() + "' has unknown type");
      }
      ShaderPropertyDesc property;
      property.name = it.key();
      property.id = ParameterId::FromName(property.name);
      property.type = *type;
      if (it.value().contains("default") &&
          !ParsePropertyDefault(*type, it.value()["default"],
                                &property.default_value)) {
        return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                       "Shader property '" + it.key() +
                           "' has an invalid default value");
      }
      desc.properties.push_back(std::move(property));
    }
  }

  std::unordered_set<std::string> pass_names;
  std::unordered_set<uint32_t> pass_types;
  for (const Json &pass_json : root["passes"]) {
    if (!HasOnlyKeys(pass_json, {"name", "type", "vertex", "fragment"},
                     "Shader pass", &error) ||
        !pass_json.contains("name") || !pass_json["name"].is_string() ||
        pass_json["name"].get<std::string>().empty() ||
        !pass_json.contains("type") || !pass_json["type"].is_string() ||
        !pass_json.contains("vertex")) {
      return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                     error.empty() ? "Shader pass is missing required members"
                                   : error);
    }
    ShaderPassDesc pass;
    pass.name = pass_json["name"].get<std::string>();
    const auto type = ParsePassType(pass_json["type"].get<std::string>());
    if (!type) {
      return Failure(ShaderAssetError::InvalidSchema, canonical_identifier,
                     "Shader pass '" + pass.name + "' has unknown type");
    }
    pass.type = *type;
    if (!pass_names.insert(pass.name).second ||
        (pass.type != ShaderPassType::Custom &&
         !pass_types.insert(static_cast<uint32_t>(pass.type)).second)) {
      return Failure(
          ShaderAssetError::InvalidSchema, canonical_identifier,
          "Shader pass names and non-Custom semantics must be unique");
    }
    if (!ParseStage(pass_json["vertex"], locator, asset, &pass.vertex,
                    &error) ||
        (pass_json.contains("fragment") &&
         !ParseStage(pass_json["fragment"], locator, asset, &pass.fragment,
                     &error))) {
      return Failure(ShaderAssetError::InvalidReference, canonical_identifier,
                     error);
    }
    desc.passes.push_back(std::move(pass));
  }

  ShaderAssetLoadResult result;
  result.desc = std::move(desc);
  result.identifier = canonical_identifier;
  result.error = ShaderAssetError::None;
  return result;
}

bool NormalizeShaderKeywords(const std::vector<std::string> &declared_keywords,
                             const std::vector<std::string> &requested_keywords,
                             std::vector<std::string> *normalized_keywords,
                             std::string *error) {
  if (!normalized_keywords) {
    if (error) {
      *error = "Normalized keyword output is required";
    }
    return false;
  }
  *normalized_keywords = requested_keywords;
  std::sort(normalized_keywords->begin(), normalized_keywords->end());
  if (std::adjacent_find(normalized_keywords->begin(),
                         normalized_keywords->end()) !=
      normalized_keywords->end()) {
    if (error) {
      *error = "Shader keyword set contains duplicates";
    }
    return false;
  }
  for (const std::string &keyword : *normalized_keywords) {
    if (std::find(declared_keywords.begin(), declared_keywords.end(),
                  keyword) == declared_keywords.end()) {
      if (error) {
        *error = "Shader does not declare keyword '" + keyword + "'";
      }
      return false;
    }
  }
  if (error) {
    error->clear();
  }
  return true;
}

std::string BuildShaderKeywordVariantKey(
    const std::vector<std::string> &normalized_keywords) {
  std::string key;
  for (const std::string &keyword : normalized_keywords) {
    key.append(std::to_string(keyword.size()));
    key.push_back(':');
    key.append(keyword);
    key.push_back(';');
  }
  return key;
}

} // namespace leisure
