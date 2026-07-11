#include "leisure/render/post_process_asset.h"

#include <fstream>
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

bool ParseParameters(const Json &json, PassParameters *parameters) {
  if (!parameters || !json.is_object()) return false;
  for (auto it = json.begin(); it != json.end(); ++it) {
    const std::string &name = it.key();
    const Json &value = it.value();
    if (value.is_boolean()) {
      parameters->SetInt(name, value.get<bool>() ? 1 : 0);
    } else if (value.is_number_integer()) {
      parameters->SetInt(name, value.get<int32_t>());
    } else if (value.is_number()) {
      parameters->SetFloat(name, value.get<float>());
    } else if (value.is_array() && value.size() >= 2 && value.size() <= 4) {
      for (const Json &component : value) {
        if (!component.is_number()) return false;
      }
      if (value.size() == 2) {
        parameters->SetVector2(name, Vec2(value[0].get<float>(), value[1].get<float>()));
      } else if (value.size() == 3) {
        parameters->SetVector3(name, Vec3(value[0].get<float>(), value[1].get<float>(),
                                         value[2].get<float>()));
      } else {
        parameters->SetVector4(name, Vec4(value[0].get<float>(), value[1].get<float>(),
                                         value[2].get<float>(), value[3].get<float>()));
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
  Json root;
  try {
    stream >> root;
  } catch (const Json::exception &exception) {
    return Failure(PostProcessAssetError::InvalidJson, std::string(identifier),
                   exception.what());
  }
  if (!root.is_object() || root.value("version", 0) != 1 ||
      !root.contains("effects") || !root["effects"].is_array()) {
    return Failure(PostProcessAssetError::InvalidSchema, std::string(identifier),
                   "Post-process asset requires version 1 and an effects array");
  }

  PostProcessStackAsset asset;
  if (const auto bloom = root.find("bloom"); bloom != root.end()) {
    if (!bloom->is_object()) return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "bloom must be an object");
    asset.bloom.enabled = bloom->value("enabled", asset.bloom.enabled);
    asset.bloom.threshold = bloom->value("threshold", asset.bloom.threshold);
    asset.bloom.soft_knee = bloom->value("softKnee", asset.bloom.soft_knee);
    asset.bloom.intensity = bloom->value("intensity", asset.bloom.intensity);
    asset.bloom.radius = bloom->value("radius", asset.bloom.radius);
    asset.bloom.resolution_scale = bloom->value("resolutionScale", asset.bloom.resolution_scale);
    asset.bloom.mip_count = bloom->value("mipCount", asset.bloom.mip_count);
  }
  if (const auto vignette = root.find("vignette"); vignette != root.end()) {
    if (!vignette->is_object()) return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "vignette must be an object");
    asset.vignette.enabled = vignette->value("enabled", asset.vignette.enabled);
    asset.vignette.intensity = vignette->value("intensity", asset.vignette.intensity);
    asset.vignette.smoothness = vignette->value("smoothness", asset.vignette.smoothness);
    asset.vignette.roundness = vignette->value("roundness", asset.vignette.roundness);
  }
  if (const auto tone = root.find("toneMapping"); tone != root.end()) {
    if (!tone->is_object()) return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "toneMapping must be an object");
    asset.tone_mapping.enabled = tone->value("enabled", asset.tone_mapping.enabled);
    asset.tone_mapping.exposure = tone->value("exposure", asset.tone_mapping.exposure);
    const std::string curve = tone->value("operator", std::string("aces"));
    if (curve == "aces") asset.tone_mapping.operator_type = ToneMappingOperator::Aces;
    else if (curve == "reinhard") asset.tone_mapping.operator_type = ToneMappingOperator::Reinhard;
    else return Failure(PostProcessAssetError::InvalidSchema,
        std::string(identifier), "Unknown tone-mapping operator");
  }

  std::unordered_set<std::string> ids;
  for (const Json &json : root["effects"]) {
    if (!json.is_object() || !json.contains("id") || !json.contains("shader") ||
        !json.contains("domain") || !json["id"].is_string() ||
        !json["shader"].is_string() || !json["domain"].is_string()) {
      return Failure(PostProcessAssetError::InvalidSchema, std::string(identifier),
                     "Every effect requires string id, shader, and domain");
    }
    FullscreenPostProcessEffectDesc desc;
    desc.metadata.id = json["id"].get<std::string>();
    desc.metadata.name = json.value("name", desc.metadata.id);
    desc.fragment_shader = json["shader"].get<std::string>();
    desc.enabled = json.value("enabled", true);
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
