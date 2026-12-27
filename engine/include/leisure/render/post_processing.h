#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "leisure/core/type_token.h"
#include "leisure/render/frame_pipeline.h"
#include "leisure/render/handles.h"
#include "leisure/render/material.h"
#include "leisure/render/post_process_history.h"
#include "leisure/rhi/rhi_constants.h"

namespace leisure {

struct PostProcessEffectTypeDomain;
using PostProcessEffectTypeId = TypeToken;

/** Returns the process-local runtime identity for a post-process effect type. */
template <typename Effect>
PostProcessEffectTypeId GetPostProcessEffectTypeId() noexcept {
  return GetTypeToken<PostProcessEffectTypeDomain, Effect>();
}

class IRenderer;
class RenderGraph;
struct RenderFrameData;

/** Bright-pass extraction, blur, and composite settings. */
struct BloomSettings {
  bool enabled = true;
  float threshold = 1.0f;
  float soft_knee = 0.5f;
  float intensity = 0.8f;
  float radius = 1.0f;
  float resolution_scale = 1.0f;
  uint32_t mip_count = 5;
};

/** Builds distinct, monotonically decreasing render-target descriptions. */
std::vector<RenderTextureDesc> BuildBloomPyramidDescriptions(
    const RenderTextureDesc &base_desc, uint32_t source_width,
    uint32_t source_height, float resolution_scale, uint32_t mip_count);

/** Edge-darkening post-process settings. */
struct VignetteSettings {
  bool enabled = true;
  float intensity = 0.35f;
  float smoothness = 0.45f;
  float roundness = 1.0f;
};

/** Depth-aware camera focus blur settings. Distances use world units. */
struct DepthOfFieldSettings {
  bool enabled = false;
  float focus_distance = 5.0f;
  float focus_range = 2.0f;
  float aperture = 1.0f;
  float max_blur_radius = 8.0f;
};

/** Built-in HDR-to-display tone-mapping curve. */
enum class ToneMappingOperator : int32_t {
  Reinhard = 0,
  Aces = 1,
};

/** Exposure and output tone-mapping settings. */
struct ToneMappingSettings {
  bool enabled = true;
  float exposure = 1.0f;
  ToneMappingOperator operator_type = ToneMappingOperator::Aces;
};

enum class PostProcessDomain : uint8_t {
  HDR,
  BeforeToneMap,
  ToneMap,
  AfterToneMap,
};

/** Selects whether an effect runs in the ordinary scene-post chain or at a
 * forward-transparent composition boundary. */
enum class PostProcessPlacement : uint8_t {
  AfterScene,
  BeforeTransparentPriority,
};

/** Stable identity and ordering constraints for one effect node. */
struct PostProcessEffectMetadata {
  std::string id;
  std::string name;
  PostProcessDomain domain = PostProcessDomain::BeforeToneMap;
  std::vector<std::string> run_after;
  std::vector<std::string> run_before;
  PostProcessPlacement placement = PostProcessPlacement::AfterScene;
  int32_t transparent_priority = 0;
};

/** Stable topological order for one effect domain. */
bool BuildPostProcessEffectOrder(
    const std::vector<PostProcessEffectMetadata> &effects,
    PostProcessDomain domain, std::vector<size_t> *order,
    std::string *error = nullptr);

/** Returns the sorted unique forward-transparent boundaries requested by
 * effect metadata. Disabled-effect filtering remains the owner's job. */
std::vector<int32_t> BuildPostProcessTransparentBoundaryPriorities(
    const std::vector<PostProcessEffectMetadata> &effects);

/** Services exposed to an effect while it contributes its graph subgraph. */
struct PostProcessEffectBuildContext {
  /** Current graph; valid only during this effect Build call. */
  RenderGraph *graph = nullptr;
  const SceneRenderGraphOutputs *scene_outputs = nullptr;
  const RenderFrameData *frame_data = nullptr;
  uint32_t width = 1;
  uint32_t height = 1;
  uint64_t view_id = 0;
  PostProcessHistoryRegistry *history = nullptr;
  RenderTextureDesc default_output_desc;
  std::function<RenderGraphTextureView(
      const std::string &, TechniqueHandle, RenderGraphTextureView,
      const RenderTextureDesc &, PassParameters)>
      add_fullscreen_pass;
  /** Writes an existing graph/imported target, including an acquired temporal
   * history write view. Read and write targets must be distinct. */
  std::function<RenderGraphTextureView(
      const std::string &, TechniqueHandle, RenderGraphTextureView,
      RenderGraphTextureView, PassParameters)>
      add_fullscreen_pass_to;
};

/** Extensible post-process graph node with explicit lifecycle and order. */
class IPostProcessEffect {
public:
  virtual ~IPostProcessEffect() = default;
  /** Returns the concrete effect identity without relying on C++ RTTI. */
  virtual PostProcessEffectTypeId GetPostProcessEffectTypeId() const noexcept = 0;
  virtual const PostProcessEffectMetadata &Metadata() const = 0;
  virtual bool Initialize(IRenderer *renderer,
                          ShaderModuleHandle fullscreen_vertex,
                          RHIFormat color_attachment_format) = 0;
  virtual void Cleanup() = 0;
  virtual bool IsEnabled() const = 0;
  virtual RenderGraphTextureView
  Build(const PostProcessEffectBuildContext &context,
        RenderGraphTextureView source) = 0;
};

/** Reusable single-pass fragment effect node. */
struct FullscreenPostProcessEffectDesc {
  PostProcessEffectMetadata metadata;
  std::string fragment_shader;
  bool enabled = true;
  PassParameters parameters;
};

class FullscreenPostProcessEffect final : public IPostProcessEffect {
public:
  explicit FullscreenPostProcessEffect(FullscreenPostProcessEffectDesc desc);
  ~FullscreenPostProcessEffect() override;

  PostProcessEffectTypeId GetPostProcessEffectTypeId() const noexcept override {
    return ::leisure::GetPostProcessEffectTypeId<FullscreenPostProcessEffect>();
  }
  const PostProcessEffectMetadata &Metadata() const override;
  bool Initialize(IRenderer *renderer, ShaderModuleHandle fullscreen_vertex,
                  RHIFormat color_attachment_format) override;
  void Cleanup() override;
  bool IsEnabled() const override { return enabled_; }
  void SetEnabled(bool enabled) { enabled_ = enabled; }
  PassParameters &Parameters() { return parameters_; }
  const PassParameters &Parameters() const { return parameters_; }
  RenderGraphTextureView Build(const PostProcessEffectBuildContext &context,
                               RenderGraphTextureView source) override;

private:
  PostProcessEffectMetadata metadata_;
  std::string fragment_shader_identifier_;
  bool enabled_ = true;
  PassParameters parameters_;
  IRenderer *renderer_ = nullptr;
  ShaderModuleHandle fragment_shader_ = INVALID_SHADER_MODULE;
  TechniqueHandle pipeline_ = INVALID_TECHNIQUE;
};

/** Engine HDR post-processing chain with built-in and custom effects. */
class PostProcessing {
public:
  /** Creates an uninitialized post-processing chain. */
  PostProcessing() = default;
  /** Releases owned render textures, shaders, and pipelines. */
  ~PostProcessing();

  /** Loads built-in `engine://` shaders and creates fullscreen pipelines.
   */
  bool Initialize(IRenderer *renderer);
  /** Releases all renderer resources. */
  void Cleanup();

  void SetEnabled(bool enabled) { enabled_ = enabled; }
  bool IsEnabled() const { return enabled_; }

  /** Returns mutable/read-only built-in effect settings. */
  BloomSettings &Bloom() { return bloom_; }
  const BloomSettings &Bloom() const { return bloom_; }
  VignetteSettings &Vignette() { return vignette_; }
  const VignetteSettings &Vignette() const { return vignette_; }
  DepthOfFieldSettings &DepthOfField() { return depth_of_field_; }
  const DepthOfFieldSettings &DepthOfField() const { return depth_of_field_; }
  ToneMappingSettings &ToneMapping() { return tone_mapping_; }
  const ToneMappingSettings &ToneMapping() const { return tone_mapping_; }

  /** Initializes and inserts an application-defined effect node. */
  bool AddEffect(std::unique_ptr<IPostProcessEffect> effect);
  IPostProcessEffect *FindEffect(std::string_view id);
  const IPostProcessEffect *FindEffect(std::string_view id) const;

  /** Finds an effect only when both its stable id and concrete type match. */
  template <typename Effect>
  Effect *FindEffect(std::string_view id) {
    static_assert(std::is_base_of_v<IPostProcessEffect, Effect>);
    IPostProcessEffect *effect = FindEffect(id);
    if (!effect || effect->GetPostProcessEffectTypeId() !=
                       ::leisure::GetPostProcessEffectTypeId<Effect>()) {
      return nullptr;
    }
    return static_cast<Effect *>(effect);
  }

  /** Const overload of the typed effect lookup. */
  template <typename Effect>
  const Effect *FindEffect(std::string_view id) const {
    static_assert(std::is_base_of_v<IPostProcessEffect, Effect>);
    const IPostProcessEffect *effect = FindEffect(id);
    if (!effect || effect->GetPostProcessEffectTypeId() !=
                       ::leisure::GetPostProcessEffectTypeId<Effect>()) {
      return nullptr;
    }
    return static_cast<const Effect *>(effect);
  }

  /** Consumes scene outputs and returns a display-referred logical image.
   */
  DisplayRenderGraphOutput
  AddRenderGraphPasses(RenderGraph &graph, uint32_t image_index,
                       const RenderFrameData &frame_data,
                       const SceneRenderGraphOutputs &scene_outputs);
  DisplayRenderGraphOutput AddRenderGraphPasses(RenderGraph &, uint32_t, const RenderFrameData &,
                                                const SceneRenderGraphOutputs &,
                                                bool physical_exposure);

  /** Returns enabled forward-transparent boundaries required this frame. */
  std::vector<int32_t> ActiveTransparentBoundaryPriorities() const;

  /** Runs enabled HDR effects placed immediately before one transparent
   * priority and returns the new full-resolution HDR color. */
  RenderGraphTextureView AddTransparentBoundaryRenderGraphPasses(
      RenderGraph &graph, uint32_t image_index,
      const RenderFrameData &frame_data,
      const SceneRenderGraphOutputs &scene_outputs,
      int32_t transparent_priority);
  RenderGraphTextureView AddTransparentBoundaryRenderGraphPasses(RenderGraph &, uint32_t,
                                                                 const RenderFrameData &,
                                                                 const SceneRenderGraphOutputs &,
                                                                 int32_t, bool physical_exposure);

private:
  TechniqueHandle CreateFullscreenTechnique(ShaderModuleHandle fragment_shader);
  bool LoadFullscreenShaders();
  bool CreateFullscreenPipelines();
  std::unique_ptr<IPostProcessEffect> BuildBloomEffect();
  void AddBloomDownsampleChain(
      const PostProcessEffectBuildContext &context,
      const std::vector<RenderTextureDesc> &pyramid_descs,
      RenderGraphTextureView source,
      std::vector<RenderGraphTextureView> *levels) const;
  RenderGraphTextureView AddBloomUpsampleChain(
      const PostProcessEffectBuildContext &context,
      const std::vector<RenderTextureDesc> &pyramid_descs,
      const std::vector<RenderGraphTextureView> &levels) const;
  std::unique_ptr<IPostProcessEffect> BuildDepthOfFieldEffect();
  std::unique_ptr<IPostProcessEffect> BuildVignetteEffect();
  std::unique_ptr<IPostProcessEffect> BuildToneMappingEffect();
  RenderGraphTextureView
  AddFullscreenPass(RenderGraph &graph, const std::string &name,
                    TechniqueHandle pipeline, RenderGraphTextureView input,
                    RenderGraphTextureView output, PassParameters parameters,
                    uint32_t image_index);

  IRenderer *renderer_ = nullptr;
  bool enabled_ = true;
  RHIFormat color_attachment_format_ = RHIFormat::R16G16B16A16_SFLOAT;

  ShaderModuleHandle fullscreen_vertex_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle bloom_extract_fragment_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle bloom_blur_fragment_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle bloom_composite_fragment_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle depth_of_field_fragment_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle vignette_fragment_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle tone_mapping_fragment_ = INVALID_SHADER_MODULE;

  TechniqueHandle bloom_extract_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle bloom_blur_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle bloom_composite_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle depth_of_field_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle vignette_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle tone_mapping_pipeline_ = INVALID_TECHNIQUE;

  BloomSettings bloom_;
  DepthOfFieldSettings depth_of_field_;
  VignetteSettings vignette_;
  ToneMappingSettings tone_mapping_;
  std::vector<std::unique_ptr<IPostProcessEffect>> effects_;
  PostProcessHistoryRegistry history_;
};

} // namespace leisure
