#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "leisure/render/post_processing.h"

namespace leisure {

class ResourceLocator;

enum class PostProcessAssetError : uint8_t {
  None,
  MissingFile,
  ReadFailed,
  InvalidJson,
  InvalidSchema,
};

/** Versioned CPU description of a post-process stack. */
struct PostProcessStackAsset {
  uint32_t version = 1;
  BloomSettings bloom;
  VignetteSettings vignette;
  ToneMappingSettings tone_mapping;
  std::vector<FullscreenPostProcessEffectDesc> effects;
};

struct PostProcessAssetLoadResult {
  PostProcessStackAsset asset;
  std::string identifier;
  PostProcessAssetError error = PostProcessAssetError::MissingFile;
  std::string message;

  explicit operator bool() const { return error == PostProcessAssetError::None; }
};

PostProcessAssetLoadResult LoadPostProcessStackAsset(
    const ResourceLocator &locator, std::string_view identifier);

/** Applies settings and instantiates custom effects on an initialized chain. */
bool ApplyPostProcessStackAsset(PostProcessStackAsset asset,
                                PostProcessing *post_processing,
                                std::string *error = nullptr);

} // namespace leisure
