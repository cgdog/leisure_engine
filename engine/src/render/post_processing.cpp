#include "leisure/render/post_processing.h"

#include <algorithm>
#include <utility>

#include <leisure/core/logger.h>
#include <leisure/math/math.h>

#include "leisure/render/frame_data.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_constants.h"

namespace leisure {
namespace {

class BuiltinPostProcessEffect final : public IPostProcessEffect {
public:
  using BuildCallback = std::function<RenderGraphTextureView(
      const PostProcessEffectBuildContext &, RenderGraphTextureView)>;

  BuiltinPostProcessEffect(PostProcessEffectMetadata metadata,
                           BuildCallback build)
      : metadata_(std::move(metadata)), build_(std::move(build)) {}

  PostProcessEffectTypeId GetPostProcessEffectTypeId() const noexcept override {
    return ::leisure::GetPostProcessEffectTypeId<BuiltinPostProcessEffect>();
  }
  const PostProcessEffectMetadata &Metadata() const override {
    return metadata_;
  }
  bool Initialize(IRenderer *, ShaderModuleHandle, RHIFormat) override {
    return static_cast<bool>(build_);
  }
  void Cleanup() override {}
  bool IsEnabled() const override { return true; }
  RenderGraphTextureView Build(const PostProcessEffectBuildContext &context,
                               RenderGraphTextureView source) override {
    return build_ ? build_(context, source) : RenderGraphTextureView{};
  }

private:
  PostProcessEffectMetadata metadata_;
  BuildCallback build_;
};

} // namespace

std::vector<RenderTextureDesc> BuildBloomPyramidDescriptions(
    const RenderTextureDesc &base_desc, uint32_t source_width,
    uint32_t source_height, float resolution_scale, uint32_t mip_count) {
  std::vector<RenderTextureDesc> result;
  if (source_width == 0 || source_height == 0 || mip_count == 0) {
    return result;
  }
  const float scale = std::clamp(resolution_scale, 0.125f, 1.0f);
  uint32_t width =
      std::max(1u, static_cast<uint32_t>(source_width * scale + 0.5f));
  uint32_t height =
      std::max(1u, static_cast<uint32_t>(source_height * scale + 0.5f));
  for (uint32_t level = 0; level < mip_count; ++level) {
    RenderTextureDesc desc = base_desc;
    desc.width = width;
    desc.height = height;
    result.push_back(desc);
    if (width == 1 && height == 1) {
      break;
    }
    width = std::max(1u, width / 2u);
    height = std::max(1u, height / 2u);
  }
  return result;
}

bool BuildPostProcessEffectOrder(
    const std::vector<PostProcessEffectMetadata> &effects,
    PostProcessDomain domain, std::vector<size_t> *order, std::string *error) {
  if (!order) {
    return false;
  }
  order->clear();
  std::vector<size_t> remaining;
  for (size_t i = 0; i < effects.size(); ++i) {
    if (effects[i].domain == domain) {
      remaining.push_back(i);
    }
  }
  for (size_t i : remaining) {
    if (effects[i].id.empty() ||
        std::count_if(remaining.begin(), remaining.end(),
                      [&](size_t candidate) {
                        return effects[candidate].id == effects[i].id;
                      }) != 1) {
      if (error) {
        *error = "Post-process effect ids must be non-empty and "
                 "unique within a domain";
      }
      return false;
    }
    const auto validate_dependencies = [&](const auto &dependencies) {
      return std::all_of(dependencies.begin(), dependencies.end(),
                         [&](const std::string &dependency) {
                           return std::any_of(
                               remaining.begin(), remaining.end(),
                               [&](size_t candidate) {
                                 return effects[candidate].id == dependency;
                               });
                         });
    };
    if (!validate_dependencies(effects[i].run_after) ||
        !validate_dependencies(effects[i].run_before)) {
      if (error) {
        *error = "Post-process effect '" + effects[i].id +
                 "' references a missing dependency in its domain";
      }
      return false;
    }
  }
  while (!remaining.empty()) {
    const auto ready =
        std::find_if(remaining.begin(), remaining.end(), [&](size_t candidate) {
          const auto pending_id = [&](const std::string &id) {
            return std::any_of(
                remaining.begin(), remaining.end(),
                [&](size_t pending) { return effects[pending].id == id; });
          };
          const bool waits_for_after =
              std::any_of(effects[candidate].run_after.begin(),
                          effects[candidate].run_after.end(), pending_id);
          const bool waits_for_before = std::any_of(
              remaining.begin(), remaining.end(), [&](size_t pending) {
                return pending != candidate &&
                       std::find(effects[pending].run_before.begin(),
                                 effects[pending].run_before.end(),
                                 effects[candidate].id) !=
                           effects[pending].run_before.end();
              });
          return !waits_for_after && !waits_for_before;
        });
    if (ready == remaining.end()) {
      if (error) {
        *error = "Post-process effect dependency cycle in domain " +
                 std::to_string(static_cast<uint32_t>(domain));
      }
      order->clear();
      return false;
    }
    order->push_back(*ready);
    remaining.erase(ready);
  }
  return true;
}

std::vector<int32_t> BuildPostProcessTransparentBoundaryPriorities(
    const std::vector<PostProcessEffectMetadata> &effects) {
  std::vector<int32_t> priorities;
  priorities.reserve(effects.size());
  for (const PostProcessEffectMetadata &effect : effects) {
    if (effect.placement ==
        PostProcessPlacement::BeforeTransparentPriority) {
      priorities.push_back(effect.transparent_priority);
    }
  }
  std::sort(priorities.begin(), priorities.end());
  priorities.erase(std::unique(priorities.begin(), priorities.end()),
                   priorities.end());
  return priorities;
}

FullscreenPostProcessEffect::FullscreenPostProcessEffect(
    FullscreenPostProcessEffectDesc desc)
    : metadata_(std::move(desc.metadata)),
      fragment_shader_identifier_(std::move(desc.fragment_shader)),
      enabled_(desc.enabled), parameters_(std::move(desc.parameters)) {}

FullscreenPostProcessEffect::~FullscreenPostProcessEffect() { Cleanup(); }

const PostProcessEffectMetadata &FullscreenPostProcessEffect::Metadata() const {
  return metadata_;
}

bool FullscreenPostProcessEffect::Initialize(
    IRenderer *renderer, ShaderModuleHandle fullscreen_vertex,
    RHIFormat color_attachment_format) {
  Cleanup();
  if (!renderer || fullscreen_vertex == INVALID_SHADER_MODULE ||
      metadata_.id.empty() || fragment_shader_identifier_.empty()) {
    return false;
  }
  renderer_ = renderer;
  fragment_shader_ =
      renderer_->LoadShaderModule(fragment_shader_identifier_, "main");
  if (fragment_shader_ == INVALID_SHADER_MODULE) {
    Cleanup();
    return false;
  }
  GraphicsPipelineDesc desc;
  desc.vertex_shader = fullscreen_vertex;
  desc.fragment_shader = fragment_shader_;
  desc.cull_mode = CullMode::None;
  desc.color_attachment_format = color_attachment_format;
  desc.depth_attachment_format = RHIFormat::Undefined;
  desc.depth_test_enable = false;
  desc.depth_write_enable = false;
  pipeline_ = renderer_->CreateGraphicsTechnique(desc);
  if (pipeline_ == INVALID_TECHNIQUE) {
    Cleanup();
    return false;
  }
  return true;
}

void FullscreenPostProcessEffect::Cleanup() {
  if (renderer_) {
    if (pipeline_ != INVALID_TECHNIQUE) {
      renderer_->DestroyTechnique(pipeline_);
    }
    if (fragment_shader_ != INVALID_SHADER_MODULE) {
      renderer_->DestroyShaderModule(fragment_shader_);
    }
  }
  renderer_ = nullptr;
  pipeline_ = INVALID_TECHNIQUE;
  fragment_shader_ = INVALID_SHADER_MODULE;
}

RenderGraphTextureView
FullscreenPostProcessEffect::Build(const PostProcessEffectBuildContext &context,
                                   RenderGraphTextureView source) {
  if (!enabled_ || pipeline_ == INVALID_TECHNIQUE ||
      !context.add_fullscreen_pass) {
    return source;
  }
  return context.add_fullscreen_pass(
      metadata_.name.empty() ? metadata_.id : metadata_.name, pipeline_, source,
      context.default_output_desc, parameters_);
}

PostProcessing::~PostProcessing() { Cleanup(); }

bool PostProcessing::Initialize(IRenderer *renderer) {
  Cleanup();
  if (!renderer) {
    return false;
  }
  renderer_ = renderer;
  if (!history_.Initialize(renderer_)) {
    Cleanup();
    return false;
  }
  if (!LoadFullscreenShaders() || !CreateFullscreenPipelines()) {
    LOG_ERROR("Failed to initialize post processing");
    Cleanup();
    return false;
  }
  if (!AddEffect(BuildBloomEffect()) ||
      !AddEffect(BuildDepthOfFieldEffect()) ||
      !AddEffect(BuildVignetteEffect()) ||
      !AddEffect(BuildToneMappingEffect())) {
    LOG_ERROR("Failed to initialize built-in post-process effects");
    Cleanup();
    return false;
  }
  renderer_->SetPostProcessing(this);
  return true;
}

bool PostProcessing::LoadFullscreenShaders() {
  fullscreen_vertex_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/fullscreen.vert.slang", "main");
  bloom_extract_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/bloom_extract.frag.slang", "main");
  bloom_blur_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/bloom_blur.frag.slang", "main");
  bloom_composite_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/bloom_composite.frag.slang", "main");
  depth_of_field_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/depth_of_field.frag.slang", "main");
  vignette_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/vignette.frag.slang", "main");
  tone_mapping_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/tone_mapping.frag.slang", "main");
  if (fullscreen_vertex_ == INVALID_SHADER_MODULE) {
    return false;
  }
  return true;
}

bool PostProcessing::CreateFullscreenPipelines() {
  bloom_extract_pipeline_ = CreateFullscreenTechnique(bloom_extract_fragment_);
  bloom_blur_pipeline_ = CreateFullscreenTechnique(bloom_blur_fragment_);
  bloom_composite_pipeline_ =
      CreateFullscreenTechnique(bloom_composite_fragment_);
  depth_of_field_pipeline_ =
      CreateFullscreenTechnique(depth_of_field_fragment_);
  vignette_pipeline_ = CreateFullscreenTechnique(vignette_fragment_);
  tone_mapping_pipeline_ = CreateFullscreenTechnique(tone_mapping_fragment_);
  return bloom_extract_pipeline_ != INVALID_TECHNIQUE &&
         bloom_blur_pipeline_ != INVALID_TECHNIQUE &&
         bloom_composite_pipeline_ != INVALID_TECHNIQUE &&
         depth_of_field_pipeline_ != INVALID_TECHNIQUE &&
         vignette_pipeline_ != INVALID_TECHNIQUE &&
         tone_mapping_pipeline_ != INVALID_TECHNIQUE;
}

std::unique_ptr<IPostProcessEffect> PostProcessing::BuildBloomEffect() {
  return std::make_unique<BuiltinPostProcessEffect>(
      PostProcessEffectMetadata{
          .id = "builtin.bloom",
          .name = "Bloom",
          .domain = PostProcessDomain::HDR,
      },
      [this](const PostProcessEffectBuildContext &context,
             RenderGraphTextureView source) {
        if (!bloom_.enabled) {
          return source;
        }
        const std::vector<RenderTextureDesc> pyramid_descs =
            BuildBloomPyramidDescriptions(
                context.default_output_desc, context.width, context.height,
                bloom_.resolution_scale, bloom_.mip_count);
        if (pyramid_descs.empty()) {
          return source;
        }

        PassParameters extract_parameters;
        extract_parameters.SetFloat(leisure::ParameterId::Literal("threshold"),
                                    bloom_.threshold);
        extract_parameters.SetFloat(leisure::ParameterId::Literal("softKnee"),
                                    bloom_.soft_knee);
        const RenderGraphTextureView extracted = context.add_fullscreen_pass(
            "Bloom Extract", bloom_extract_pipeline_, source,
            pyramid_descs.front(),
            std::move(extract_parameters));

        std::vector<RenderGraphTextureView> levels;
        AddBloomDownsampleChain(context, pyramid_descs, extracted, &levels);
        const RenderGraphTextureView accumulated =
            AddBloomUpsampleChain(context, pyramid_descs, levels);

        PassParameters composite_parameters;
        composite_parameters.SetFloat(
            leisure::ParameterId::Literal("intensity"), bloom_.intensity);
        composite_parameters.SetTexture(leisure::ParameterId::Literal("gBloom"),
                                        accumulated);
        return context.add_fullscreen_pass(
            "Bloom Composite", bloom_composite_pipeline_, source,
            context.default_output_desc, std::move(composite_parameters));
      });
}

void PostProcessing::AddBloomDownsampleChain(
    const PostProcessEffectBuildContext &context,
    const std::vector<RenderTextureDesc> &pyramid_descs,
    RenderGraphTextureView source,
    std::vector<RenderGraphTextureView> *levels) const {
    levels->reserve(pyramid_descs.size());
    RenderGraphTextureView downsample_source = source;
    for (size_t level = 0; level < pyramid_descs.size(); ++level) {
      const RenderTextureDesc &level_desc = pyramid_descs[level];
      const Vec2 texel_size(
          1.0f / static_cast<float>(level_desc.width),
          1.0f / static_cast<float>(level_desc.height));
      PassParameters horizontal_parameters;
      horizontal_parameters.SetVector2(
          leisure::ParameterId::Literal("texelSize"), texel_size);
      horizontal_parameters.SetVector2(
          leisure::ParameterId::Literal("direction"), Vec2(1.0f, 0.0f));
      horizontal_parameters.SetFloat(
          leisure::ParameterId::Literal("radius"), bloom_.radius);
      const std::string suffix = " Mip " + std::to_string(level);
      const RenderGraphTextureView horizontal =
          context.add_fullscreen_pass(
              "Bloom Downsample Horizontal" + suffix,
              bloom_blur_pipeline_, downsample_source, level_desc,
              std::move(horizontal_parameters));

      PassParameters vertical_parameters;
      vertical_parameters.SetVector2(
          leisure::ParameterId::Literal("texelSize"), texel_size);
      vertical_parameters.SetVector2(
          leisure::ParameterId::Literal("direction"), Vec2(0.0f, 1.0f));
      vertical_parameters.SetFloat(
          leisure::ParameterId::Literal("radius"), bloom_.radius);
      downsample_source = context.add_fullscreen_pass(
          "Bloom Downsample Vertical" + suffix, bloom_blur_pipeline_,
          horizontal, level_desc, std::move(vertical_parameters));
      levels->push_back(downsample_source);
    }

}

RenderGraphTextureView PostProcessing::AddBloomUpsampleChain(
    const PostProcessEffectBuildContext &context,
    const std::vector<RenderTextureDesc> &pyramid_descs,
    const std::vector<RenderGraphTextureView> &levels) const {
    RenderGraphTextureView accumulated = levels.back();
    for (size_t level = levels.size(); level-- > 1;) {
      const size_t target_level = level - 1;
      PassParameters upsample_parameters;
      upsample_parameters.SetFloat(
          leisure::ParameterId::Literal("intensity"), 1.0f);
      upsample_parameters.SetTexture(
          leisure::ParameterId::Literal("gBloom"), accumulated);
      accumulated = context.add_fullscreen_pass(
          "Bloom Upsample Mip " + std::to_string(target_level),
          bloom_composite_pipeline_, levels[target_level],
          pyramid_descs[target_level], std::move(upsample_parameters));
    }

    return accumulated;
}

std::unique_ptr<IPostProcessEffect> PostProcessing::BuildDepthOfFieldEffect() {
  return std::make_unique<BuiltinPostProcessEffect>(
      PostProcessEffectMetadata{
          .id = "builtin.depth_of_field",
          .name = "Depth of Field",
          .domain = PostProcessDomain::BeforeToneMap,
      },
      [this](const PostProcessEffectBuildContext &context,
             RenderGraphTextureView source) {
        if (!depth_of_field_.enabled || !context.scene_outputs ||
            !context.frame_data || !context.scene_outputs->depth.IsValid()) {
          return source;
        }
        PassParameters parameters;
        parameters.SetTexture(ParameterId::Literal("gDepth"),
                              context.scene_outputs->depth);
        parameters.SetVector2(ParameterId::Literal("texelSize"),
                              Vec2(1.0f / context.width,
                                   1.0f / context.height));
        parameters.SetFloat(ParameterId::Literal("focusDistance"),
                            std::max(depth_of_field_.focus_distance, 0.001f));
        parameters.SetFloat(ParameterId::Literal("focusRange"),
                            std::max(depth_of_field_.focus_range, 0.001f));
        parameters.SetFloat(ParameterId::Literal("aperture"),
                            std::max(depth_of_field_.aperture, 0.0f));
        parameters.SetFloat(ParameterId::Literal("maxBlurRadius"),
                            std::clamp(depth_of_field_.max_blur_radius,
                                       0.0f, 32.0f));
        const Mat4 &projection = context.frame_data->frame.projection;
        parameters.SetVector2(ParameterId::Literal("projectionZ"),
                              Vec2(projection[2][2], projection[3][2]));
        return context.add_fullscreen_pass(
            "Depth of Field", depth_of_field_pipeline_, source,
            context.default_output_desc, std::move(parameters));
      });
}

std::unique_ptr<IPostProcessEffect> PostProcessing::BuildVignetteEffect() {
  return std::make_unique<BuiltinPostProcessEffect>(
      PostProcessEffectMetadata{
          .id = "builtin.vignette",
          .name = "Vignette",
          .domain = PostProcessDomain::BeforeToneMap,
      },
      [this](const PostProcessEffectBuildContext &context,
             RenderGraphTextureView source) {
        if (!vignette_.enabled) {
          return source;
        }
        PassParameters parameters;
        parameters.SetFloat(leisure::ParameterId::Literal("intensity"),
                            vignette_.intensity);
        parameters.SetFloat(leisure::ParameterId::Literal("smoothness"),
                            vignette_.smoothness);
        parameters.SetFloat(leisure::ParameterId::Literal("roundness"),
                            vignette_.roundness);
        return context.add_fullscreen_pass("Vignette", vignette_pipeline_,
                                           source, context.default_output_desc,
                                           std::move(parameters));
      });
}

std::unique_ptr<IPostProcessEffect> PostProcessing::BuildToneMappingEffect() {
  return std::make_unique<BuiltinPostProcessEffect>(
      PostProcessEffectMetadata{
          .id = "builtin.tone_map",
          .name = "Tone Mapping",
          .domain = PostProcessDomain::ToneMap,
      },
      [this](const PostProcessEffectBuildContext &context,
             RenderGraphTextureView source) {
        PassParameters parameters;
        parameters.SetFloat(leisure::ParameterId::Literal("exposure"),
                            tone_mapping_.exposure);
        parameters.SetInt(leisure::ParameterId::Literal("enabled"),
                          tone_mapping_.enabled ? 1 : 0);
        parameters.SetInt(leisure::ParameterId::Literal("operatorType"),
                          static_cast<int32_t>(tone_mapping_.operator_type));
        return context.add_fullscreen_pass(
            "Tone Mapping", tone_mapping_pipeline_, source,
            context.default_output_desc, std::move(parameters));
      });
}

void PostProcessing::Cleanup() {
  if (renderer_) {
    renderer_->SetPostProcessing(nullptr);
    for (const auto &effect : effects_) {
      effect->Cleanup();
    }
    for (TechniqueHandle pipeline :
         {bloom_extract_pipeline_, bloom_blur_pipeline_,
          bloom_composite_pipeline_, depth_of_field_pipeline_,
          vignette_pipeline_,
          tone_mapping_pipeline_}) {
      if (pipeline != INVALID_TECHNIQUE) {
        renderer_->DestroyTechnique(pipeline);
      }
    }
    for (ShaderModuleHandle shader :
         {bloom_extract_fragment_, bloom_blur_fragment_,
          bloom_composite_fragment_, depth_of_field_fragment_,
          vignette_fragment_, tone_mapping_fragment_,
          fullscreen_vertex_}) {
      if (shader != INVALID_SHADER_MODULE) {
        renderer_->DestroyShaderModule(shader);
      }
    }
  }

  history_.Cleanup();
  renderer_ = nullptr;
  effects_.clear();
  fullscreen_vertex_ = INVALID_SHADER_MODULE;
  bloom_extract_fragment_ = INVALID_SHADER_MODULE;
  bloom_blur_fragment_ = INVALID_SHADER_MODULE;
  bloom_composite_fragment_ = INVALID_SHADER_MODULE;
  depth_of_field_fragment_ = INVALID_SHADER_MODULE;
  vignette_fragment_ = INVALID_SHADER_MODULE;
  tone_mapping_fragment_ = INVALID_SHADER_MODULE;
  bloom_extract_pipeline_ = INVALID_TECHNIQUE;
  bloom_blur_pipeline_ = INVALID_TECHNIQUE;
  bloom_composite_pipeline_ = INVALID_TECHNIQUE;
  depth_of_field_pipeline_ = INVALID_TECHNIQUE;
  vignette_pipeline_ = INVALID_TECHNIQUE;
  tone_mapping_pipeline_ = INVALID_TECHNIQUE;
  color_attachment_format_ = RHIFormat::R16G16B16A16_SFLOAT;
}

TechniqueHandle
PostProcessing::CreateFullscreenTechnique(ShaderModuleHandle fragment_shader) {
  if (fullscreen_vertex_ == INVALID_SHADER_MODULE ||
      fragment_shader == INVALID_SHADER_MODULE) {
    return INVALID_TECHNIQUE;
  }
  GraphicsPipelineDesc desc;
  desc.vertex_shader = fullscreen_vertex_;
  desc.fragment_shader = fragment_shader;
  desc.cull_mode = CullMode::None;
  desc.color_attachment_format = color_attachment_format_;
  desc.depth_attachment_format = RHIFormat::Undefined;
  desc.depth_test_enable = false;
  desc.depth_write_enable = false;
  return renderer_->CreateGraphicsTechnique(desc);
}

bool PostProcessing::AddEffect(std::unique_ptr<IPostProcessEffect> effect) {
  if (!renderer_ || !effect || effect->Metadata().id.empty()) {
    return false;
  }
  if (effect->Metadata().placement ==
          PostProcessPlacement::BeforeTransparentPriority &&
      effect->Metadata().domain != PostProcessDomain::HDR) {
    LOG_ERROR("Transparent-boundary post-process effects must use the HDR "
              "domain");
    return false;
  }
  const std::string &id = effect->Metadata().id;
  if (std::any_of(effects_.begin(), effects_.end(),
                  [&id](const auto &existing) {
                    return existing->Metadata().id == id;
                  })) {
    return false;
  }
  if (!effect->Initialize(renderer_, fullscreen_vertex_,
                          color_attachment_format_)) {
    return false;
  }
  effects_.push_back(std::move(effect));
  return true;
}

IPostProcessEffect *PostProcessing::FindEffect(std::string_view id) {
  const auto found = std::find_if(
      effects_.begin(), effects_.end(), [id](const auto &effect) {
        return effect && effect->Metadata().id == id;
      });
  return found == effects_.end() ? nullptr : found->get();
}

const IPostProcessEffect *PostProcessing::FindEffect(std::string_view id) const {
  const auto found = std::find_if(
      effects_.begin(), effects_.end(), [id](const auto &effect) {
        return effect && effect->Metadata().id == id;
      });
  return found == effects_.end() ? nullptr : found->get();
}

RenderGraphTextureView PostProcessing::AddFullscreenPass(
    RenderGraph &graph, const std::string &name, TechniqueHandle pipeline,
    RenderGraphTextureView input, RenderGraphTextureView output,
    PassParameters parameters, uint32_t image_index) {
  parameters.SetTexture(leisure::ParameterId::Literal("gSource"), input);
  std::vector<TextureHandle> reads;
  reads.reserve(parameters.GetTexturesById().size());
  for (const auto &[id, texture] : parameters.GetTexturesById()) {
    (void)id;
    reads.push_back(texture);
  }
  struct FullscreenPassData {
    RenderGraphTextureView output;
    std::vector<std::pair<ParameterId, RenderGraphTextureView>> graph_textures;
    std::vector<std::pair<ParameterId, RenderGraphBufferView>> graph_buffers;
  };
  // Function argument evaluation order is not guaranteed. Snapshot graph
  // dependencies before moving the execution parameters into the pass lambda;
  // otherwise MSVC may evaluate the move first and erase the producer chain.
  auto graph_textures = parameters.GetGraphTexturesById();
  auto graph_buffers = parameters.GetGraphBuffersById();
  // Persistent storage bindings also participate in graph hazards and state
  // transitions. Keeping only graph-local buffers here leaves external density
  // or simulation buffers undeclared even though the fullscreen shader reads them.
  auto persistent_buffers = parameters.GetBuffersById();
  PassParameters execution_parameters = std::move(parameters);
  const FullscreenPassData pass_data = graph.AddPass<FullscreenPassData>(
      name,
      [reads = std::move(reads), output,
       graph_textures = std::move(graph_textures),
       graph_buffers = std::move(graph_buffers),
       persistent_buffers = std::move(persistent_buffers)](
          RenderGraphPassBuilder &builder, FullscreenPassData &data) {
        data.graph_textures.reserve(graph_textures.size());
        for (const auto &[parameter_id, texture] : graph_textures) {
          data.graph_textures.emplace_back(parameter_id,
                                           builder.ReadSampledTexture(texture));
        }
        data.graph_buffers.reserve(graph_buffers.size());
        for (const auto &[parameter_id, buffer] : graph_buffers) {
          data.graph_buffers.emplace_back(parameter_id,
                                          builder.ReadStorageBuffer(buffer));
        }
        for (TextureHandle texture : reads) {
          builder.ReadSampledTexture(texture);
        }
        for (const auto& [parameter_id, binding] : persistent_buffers) {
          (void)parameter_id;
          builder.ReadStorageBuffer(binding.buffer,
                                    {binding.offset, binding.range});
        }
        const RenderGraphAttachmentOps target_ops =
            RenderGraphAttachmentOps::DontCareStore();
        data.output = builder.WriteColor(output, target_ops);
      },
      [this, pipeline, parameters = std::move(execution_parameters),
       image_index](const FullscreenPassData &data,
                    const RenderGraphContext &context) mutable {
        for (const auto &[parameter_id, texture] : data.graph_textures) {
          parameters.SetTexture(parameter_id, context.ResolveTexture(texture));
        }
        for (const auto &[parameter_id, buffer] : data.graph_buffers) {
          parameters.ShaderParameterBlock::SetBuffer(
              parameter_id, context.ResolveBuffer(buffer), buffer.range.offset,
              buffer.range.size);
        }
        FullscreenPassDesc desc;
        desc.technique = pipeline;
        desc.color_target = context.ResolveTexture(data.output);
        desc.parameters = parameters;
        desc.color_attachment_ops = context.GetAttachmentOps(
            data.output.IsImported()
                ? RenderGraphResource::Texture(data.output.imported_texture)
                : RenderGraphResource::TransientTexture(data.output.texture),
            RenderGraphTextureAccess::ColorAttachment,
            RenderGraphAttachmentOps::DontCareStore());
        return renderer_->RenderFullscreenPass(context.command_buffer,
                                               image_index, desc);
      });
  return pass_data.output;
}

DisplayRenderGraphOutput PostProcessing::AddRenderGraphPasses(
    RenderGraph &graph, uint32_t image_index, const RenderFrameData &frame_data,
    const SceneRenderGraphOutputs &scene_outputs) {
  return AddRenderGraphPasses(graph, image_index, frame_data, scene_outputs, false);
}
DisplayRenderGraphOutput PostProcessing::AddRenderGraphPasses(
    RenderGraph &graph, uint32_t image_index, const RenderFrameData &frame_data,
    const SceneRenderGraphOutputs &scene_outputs, bool physical_exposure) {
  (void)frame_data;
  if (!renderer_ || !enabled_ || !scene_outputs.IsValid()) {
    return {};
  }

  const uint32_t width = std::max(1u, renderer_->GetRenderWidth());
  const uint32_t height = std::max(1u, renderer_->GetRenderHeight());
  RenderTextureDesc color_desc;
  color_desc.width = width;
  color_desc.height = height;
  color_desc.format = RHIFormat::R16G16B16A16_SFLOAT;
  auto add_fullscreen = [&](const std::string &name, TechniqueHandle pipeline,
                            RenderGraphTextureView input,
                            const RenderTextureDesc &desc,
                            PassParameters parameters) {
    return AddFullscreenPass(graph, name, pipeline, input,
                             {.texture=graph.CreateTexture(desc)}, std::move(parameters),
                             image_index);
  };

  RenderGraphTextureView current = scene_outputs.color_hdr;

  auto run_effect_domain = [&](PostProcessDomain domain,
                               RenderGraphTextureView source,
                               const RenderTextureDesc &output_desc) {
    std::vector<IPostProcessEffect *> domain_effects;
    std::vector<PostProcessEffectMetadata> metadata;
    for (const auto &effect : effects_) {
      if (effect->IsEnabled() && effect->Metadata().placement == PostProcessPlacement::AfterScene &&
          effect->Metadata().domain == domain &&
          (!physical_exposure || effect->Metadata().id != "builtin.depth_of_field")) {
        domain_effects.push_back(effect.get());
        metadata.push_back(effect->Metadata());
      }
    }
    std::vector<size_t> order;
    std::string order_error;
    if (!BuildPostProcessEffectOrder(metadata, domain, &order, &order_error)) {
      LOG_ERROR("{}", order_error);
      return RenderGraphTextureView{};
    }

    PostProcessEffectBuildContext context;
    context.graph = &graph;
    context.scene_outputs = &scene_outputs;
    context.frame_data = &frame_data;
    context.width = width;
    context.height = height;
    context.view_id = scene_outputs.view_id;
    context.history = physical_exposure ? nullptr : &history_;
    context.default_output_desc = output_desc;
    context.add_fullscreen_pass_to = [&](const std::string &name,
                                         TechniqueHandle pipeline,
                                         RenderGraphTextureView input,
                                         RenderGraphTextureView output,
                                         PassParameters parameters) {
      return AddFullscreenPass(graph, name, pipeline, input, output,
                               std::move(parameters), image_index);
    };
    context.add_fullscreen_pass = [&](const std::string &name,
                                      TechniqueHandle pipeline,
                                      RenderGraphTextureView input,
                                      const RenderTextureDesc &desc,
                                      PassParameters parameters) {
      return add_fullscreen(name, pipeline, input, desc, std::move(parameters));
    };
    for (size_t effect_index : order) {
      IPostProcessEffect *effect = domain_effects[effect_index];
      source = effect->Build(context, source);
      if (!source.IsValid()) {
        return RenderGraphTextureView{};
      }
    }
    return source;
  };

  current = run_effect_domain(PostProcessDomain::HDR, current, color_desc);
  if (!current.IsValid()) {
    return {};
  }

  current =
      run_effect_domain(PostProcessDomain::BeforeToneMap, current, color_desc);
  if (!current.IsValid()) {
    return {};
  }

  RenderTextureDesc display_desc = color_desc;
  // Tone mapping emits linear display light. Store it with the sRGB transfer
  // curve so dark tones retain precision. Sampling this attachment decodes
  // it back to linear light for post effects and swapchain presentation.
  display_desc.format = RHIFormat::R8G8B8A8_SRGB;
  RenderGraphTextureView display_color =
      run_effect_domain(PostProcessDomain::ToneMap, current, display_desc);
  if (!display_color.IsValid()) {
    return {};
  }
  display_color = run_effect_domain(PostProcessDomain::AfterToneMap,
                                    display_color, display_desc);
  return {.color = display_color};
}

std::vector<int32_t>
PostProcessing::ActiveTransparentBoundaryPriorities() const {
  if (!renderer_ || !enabled_) {
    return {};
  }
  std::vector<PostProcessEffectMetadata> active;
  active.reserve(effects_.size());
  for (const auto &effect : effects_) {
    if (effect && effect->IsEnabled()) {
      active.push_back(effect->Metadata());
    }
  }
  return BuildPostProcessTransparentBoundaryPriorities(active);
}

RenderGraphTextureView
PostProcessing::AddTransparentBoundaryRenderGraphPasses(
    RenderGraph &graph, uint32_t image_index,
    const RenderFrameData &frame_data,
    const SceneRenderGraphOutputs &scene_outputs,
    int32_t transparent_priority) {
  return AddTransparentBoundaryRenderGraphPasses(graph, image_index, frame_data, scene_outputs,
                                                 transparent_priority, false);
}
RenderGraphTextureView PostProcessing::AddTransparentBoundaryRenderGraphPasses(
    RenderGraph &graph, uint32_t image_index, const RenderFrameData &frame_data,
    const SceneRenderGraphOutputs &scene_outputs, int32_t transparent_priority,
    bool physical_exposure) {
  if (!renderer_ || !enabled_ || !scene_outputs.IsValid()) {
    return {};
  }

  std::vector<IPostProcessEffect *> boundary_effects;
  std::vector<PostProcessEffectMetadata> metadata;
  for (const auto &effect : effects_) {
    if (!effect || !effect->IsEnabled()) {
      continue;
    }
    const PostProcessEffectMetadata &effect_metadata = effect->Metadata();
    if (effect_metadata.placement !=
            PostProcessPlacement::BeforeTransparentPriority ||
        effect_metadata.transparent_priority != transparent_priority) {
      continue;
    }
    boundary_effects.push_back(effect.get());
    metadata.push_back(effect_metadata);
  }
  if (boundary_effects.empty()) {
    return scene_outputs.color_hdr;
  }

  std::vector<size_t> order;
  std::string order_error;
  if (!BuildPostProcessEffectOrder(metadata, PostProcessDomain::HDR, &order,
                                   &order_error)) {
    LOG_ERROR("{}", order_error);
    return {};
  }

  const uint32_t width = std::max(1u, renderer_->GetRenderWidth());
  const uint32_t height = std::max(1u, renderer_->GetRenderHeight());
  RenderTextureDesc color_desc;
  color_desc.width = width;
  color_desc.height = height;
  color_desc.format = RHIFormat::R16G16B16A16_SFLOAT;

  PostProcessEffectBuildContext context;
  context.graph = &graph;
  context.scene_outputs = &scene_outputs;
  context.frame_data = &frame_data;
  context.width = width;
  context.height = height;
  context.view_id = scene_outputs.view_id;
  context.history = physical_exposure ? nullptr : &history_;
  context.default_output_desc = color_desc;
  context.add_fullscreen_pass =
      [&](const std::string &name, TechniqueHandle pipeline,
          RenderGraphTextureView input, const RenderTextureDesc &desc,
          PassParameters parameters) {
        return AddFullscreenPass(graph, name, pipeline, input,
                                 {.texture=graph.CreateTexture(desc)},
                                 std::move(parameters), image_index);
      };

  context.add_fullscreen_pass_to =
      [&](const std::string &name, TechniqueHandle pipeline,
          RenderGraphTextureView input, RenderGraphTextureView output,
          PassParameters parameters) {
        return AddFullscreenPass(graph, name, pipeline, input, output,
                                 std::move(parameters), image_index);
      };

  RenderGraphTextureView current = scene_outputs.color_hdr;
  for (size_t effect_index : order) {
    current = boundary_effects[effect_index]->Build(context, current);
    if (!current.IsValid()) {
      return {};
    }
  }
  return current;
}

} // namespace leisure
