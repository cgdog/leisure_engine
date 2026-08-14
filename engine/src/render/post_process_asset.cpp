#include "leisure/render/post_process_asset.h"

#include <fstream>
#include <cmath>
#include <limits>
#include <unordered_set>

#include <json.hpp>

#include "leisure/core/resource_locator.h"

namespace leisure {
namespace {
using Json = nlohmann::json;

PostProcessAssetLoadResult Failure(PostProcessAssetError error,
                                   std::string identifier,
                                   std::string message) {
  return {.identifier = std::move(identifier),
          .error = error,
          .message = std::move(message)};
}

bool ParseDomain(std::string_view value, PostProcessDomain *domain) {
  if (!domain) return false;
  if (value == "hdr") *domain = PostProcessDomain::HDR;
  else if (value == "beforeToneMap") *domain = PostProcessDomain::BeforeToneMap;
  else if (value == "toneMap") *domain = PostProcessDomain::ToneMap;
  else if (value == "afterToneMap") *domain = PostProcessDomain::AfterToneMap;
  else return false;
  return true;
}

bool ParseStringArray(const Json &json, std::vector<std::string> *result) {
  if (!result || !json.is_array()) return false;
  for (const Json &value : json) {
    if (!value.is_string()) return false;
    result->push_back(value.get<std::string>());
  }
  return true;
}

bool JsonToFloat(const Json &json, float *result) {
  if (!result || !json.is_number()) return false;
  const double value = json.get<double>();
  if (!std::isfinite(value) ||
      std::abs(value) > static_cast<double>(std::numeric_limits<float>::max())) {
    return false;
  }
  *result = static_cast<float>(value);
  return true;
}

bool JsonToInt32(const Json &json, int32_t *result) {
  if (!result || !json.is_number_integer()) return false;
  if (json.is_number_unsigned()) {
    const uint64_t value = json.get<uint64_t>();
    if (value > static_cast<uint64_t>(std::numeric_limits<int32_t>::max())) {
      return false;
    }
    *result = static_cast<int32_t>(value);
    return true;
  }
  const int64_t value = json.get<int64_t>();
  if (value < std::numeric_limits<int32_t>::min() ||
      value > std::numeric_limits<int32_t>::max()) {
    return false;
  }
  *result = static_cast<int32_t>(value);
  return true;
}

bool ReadOptionalBool(const Json &object, const char *name, bool *result) {
  const auto value = object.find(name);
  if (value == object.end()) return true;
  if (!value->is_boolean()) return false;
  *result = value->get<bool>();
  return true;
}

bool ReadOptionalFloat(const Json &object, const char *name, float *result) {
  const auto value = object.find(name);
  return value == object.end() || JsonToFloat(*value, result);
}

bool ReadOptionalUint32(const Json &object, const char *name,
                        uint32_t *result) {
  const auto value = object.find(name);
  if (value == object.end()) return true;
  int32_t parsed = 0;
  if (!JsonToInt32(*value, &parsed) || parsed < 0) return false;
  *result = static_cast<uint32_t>(parsed);
  return true;
}

bool ReadOptionalString(const Json &object, const char *name,
                        std::string *result) {
  const auto value = object.find(name);
  if (value == object.end()) return true;
  if (!value->is_string()) return false;
  *result = value->get<std::string>();
  return true;
}

bool ParseParameters(const Json &json, PassParameters *parameters) {
  if (!parameters || !json.is_object()) return false;
  for (auto it = json.begin(); it != json.end(); ++it) {
    const std::string &name = it.key();
    const Json &value = it.value();
    if (value.is_boolean()) {
      parameters->SetInt(name, value.get<bool>() ? 1 : 0);
    } else if (value.is_number_integer()) {
      int32_t parsed = 0;
      if (!JsonToInt32(value, &parsed)) return false;
      parameters->SetInt(name, parsed);
    } else if (value.is_number()) {
      float parsed = 0.0f;
      if (!JsonToFloat(value, &parsed)) return false;
      parameters->SetFloat(name, parsed);
    } else if (value.is_array() && value.size() >= 2 && value.size() <= 4) {
      for (const Json &component : value) {
        float parsed = 0.0f;
        if (!JsonToFloat(component, &parsed)) return false;
      }
      const auto component = [&](size_t index) {
        float result = 0.0f;
        JsonToFloat(value[index], &result);
        return result;
      };
      if (value.size() == 2) {
        parameters->SetVector2(name, Vec2(component(0), component(1)));
      } else if (value.size() == 3) {
        parameters->SetVector3(name, Vec3(component(0), component(1),
                                         component(2)));
      } else {
        parameters->SetVector4(name, Vec4(component(0), component(1),
                                         component(2), component(3)));
      }
    } else {
      return false;
    }
  }
  return true;
}
} // namespace

PostProcessAssetLoadResult LoadPostProcessStackAsset(
    const ResourceLocator &locator, std::string_view identifier) {
  const ResourceLocation location = locator.Resolve(identifier);
  if (!location.IsValid() || location.physical_path.extension() != ".lepostprocess") {
    return Failure(PostProcessAssetError::MissingFile, std::string(identifier),
                   ResourceLocator::Describe(location));
  }
  std::ifstream stream(location.physical_path);
  if (!stream) {
    return Failure(PostProcessAssetError::ReadFailed, std::string(identifier),
                   "Unable to read post-process asset");
  }
  Json root = Json::parse(stream, nullptr, false);
  if (root.is_discarded()) {
    return Failure(PostProcessAssetError::InvalidJson, std::string(identifier),
                   "Invalid post-process asset JSON");
  }
  const auto version = root.find("version");
  const auto effects = root.find("effects");
  int32_t parsed_version = 0;
  if (!root.is_object() || version == root.end() ||
      !JsonToInt32(*version, &parsed_version) || parsed_version != 1 ||
      effects == root.end() || !effects->is_array()) {
    return Failure(PostProcessAssetError::InvalidSchema, std::string(identifier),
                   "Post-process asset requires version 1 and an effects array");
  }

  PostProcessStackAsset asset;
  if (const auto bloom = root.find("bloom"); bloom != root.end()) {
    if (!bloom->is_object()) return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "bloom must be an object");
    if (!ReadOptionalBool(*bloom, "enabled", &asset.bloom.enabled) ||
        !ReadOptionalFloat(*bloom, "threshold", &asset.bloom.threshold) ||
        !ReadOptionalFloat(*bloom, "softKnee", &asset.bloom.soft_knee) ||
        !ReadOptionalFloat(*bloom, "intensity", &asset.bloom.intensity) ||
        !ReadOptionalFloat(*bloom, "radius", &asset.bloom.radius) ||
        !ReadOptionalFloat(*bloom, "resolutionScale",
                           &asset.bloom.resolution_scale) ||
        !ReadOptionalUint32(*bloom, "mipCount", &asset.bloom.mip_count)) {
      return Failure(PostProcessAssetError::InvalidSchema,
                     std::string(identifier), "Invalid bloom settings");
    }
  }
  if (const auto vignette = root.find("vignette"); vignette != root.end()) {
    if (!vignette->is_object()) return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "vignette must be an object");
    if (!ReadOptionalBool(*vignette, "enabled", &asset.vignette.enabled) ||
        !ReadOptionalFloat(*vignette, "intensity",
                           &asset.vignette.intensity) ||
        !ReadOptionalFloat(*vignette, "smoothness",
                           &asset.vignette.smoothness) ||
        !ReadOptionalFloat(*vignette, "roundness",
                           &asset.vignette.roundness)) {
      return Failure(PostProcessAssetError::InvalidSchema,
                     std::string(identifier), "Invalid vignette settings");
    }
  }
  if (const auto tone = root.find("toneMapping"); tone != root.end()) {
    if (!tone->is_object()) return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "toneMapping must be an object");
    std::string curve = "aces";
    if (!ReadOptionalBool(*tone, "enabled", &asset.tone_mapping.enabled) ||
        !ReadOptionalFloat(*tone, "exposure",
                           &asset.tone_mapping.exposure) ||
        !ReadOptionalString(*tone, "operator", &curve)) {
      return Failure(PostProcessAssetError::InvalidSchema,
                     std::string(identifier), "Invalid tone-mapping settings");
    }
    if (curve == "aces") asset.tone_mapping.operator_type = ToneMappingOperator::Aces;
    else if (curve == "reinhard") asset.tone_mapping.operator_type = ToneMappingOperator::Reinhard;
    else return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "Unknown tone-mapping operator");
  }

  std::unordered_set<std::string> ids;
  for (const Json &json : *effects) {
    if (!json.is_object() || !json.contains("id") || !json.contains("shader") ||
        !json.contains("domain") || !json["id"].is_string() ||
        !json["shader"].is_string() || !json["domain"].is_string()) {
      return Failure(PostProcessAssetError::InvalidSchema, std::string(identifier),
                     "Every effect requires string id, shader, and domain");
    }
    FullscreenPostProcessEffectDesc desc;
    desc.metadata.id = json["id"].get<std::string>();
    desc.metadata.name = desc.metadata.id;
    desc.fragment_shader = json["shader"].get<std::string>();
    if (!ReadOptionalString(json, "name", &desc.metadata.name) ||
        !ReadOptionalBool(json, "enabled", &desc.enabled)) {
      return Failure(PostProcessAssetError::InvalidSchema,
                     std::string(identifier),
                     "Effect name and enabled members have invalid types");
    }
    if (desc.metadata.id.empty() || !ids.insert(desc.metadata.id).second ||
        !ParseDomain(json["domain"].get<std::string>(), &desc.metadata.domain) ||
        (json.contains("runAfter") && !ParseStringArray(json["runAfter"], &desc.metadata.run_after)) ||
        (json.contains("runBefore") && !ParseStringArray(json["runBefore"], &desc.metadata.run_before)) ||
        (json.contains("parameters") && !ParseParameters(json["parameters"], &desc.parameters))) {
      return Failure(PostProcessAssetError::InvalidSchema, std::string(identifier),
                     "Invalid effect metadata, dependencies, or parameters");
    }
    asset.effects.push_back(std::move(desc));
  }
  return {.asset = std::move(asset),
          .identifier = std::string(identifier),
          .error = PostProcessAssetError::None};
}

bool ApplyPostProcessStackAsset(PostProcessStackAsset asset,
                                PostProcessing *post_processing,
                                std::string *error) {
  if (!post_processing) {
    if (error) *error = "PostProcessing is required";
    return false;
  }
  post_processing->Bloom() = asset.bloom;
  post_processing->Vignette() = asset.vignette;
  post_processing->ToneMapping() = asset.tone_mapping;
  for (auto &desc : asset.effects) {
    const std::string id = desc.metadata.id;
    if (!post_processing->AddEffect(
            std::make_unique<FullscreenPostProcessEffect>(std::move(desc)))) {
      if (error) *error = "Failed to initialize post-process effect '" + id + "'";
      return false;
    }
  }
  if (error) error->clear();
  return true;
}

} // namespace leisure
