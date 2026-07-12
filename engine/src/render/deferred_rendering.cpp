#include "leisure/render/deferred_rendering.h"

#include "leisure/render/frame_data.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"
#include "leisure/render/renderer.h"

#include <algorithm>
#include <utility>

#include <leisure/math/math.h>

namespace leisure {

DeferredRendering::~DeferredRendering() { Cleanup(); }

bool DeferredRendering::Initialize(IRenderer *renderer) {
  Cleanup();
  if (!renderer)
    return false;
  renderer_ = renderer;
  ShaderDesc geometry_desc;
  geometry_desc.name = "Builtin/DeferredGBuffer";
  geometry_desc.passes.push_back({
      .name = "GBuffer",
      .type = ShaderPassType::GBuffer,
      .vertex = {"engine://shaders/pbr.vert.slang", "main"},
      .fragment = {"engine://shaders/deferred_gbuffer.frag.slang", "main"},
  });
  geometry_shader_ = renderer_->CreateShader(geometry_desc);
  fullscreen_vertex_ = renderer_->LoadShaderModule(
      "engine://shaders/post_processing/fullscreen.vert.slang", "main");
  lighting_fragment_ = renderer_->LoadShaderModule(
      "engine://shaders/deferred_lighting.frag.slang", "main");

  if (geometry_shader_ == INVALID_SHADER ||
      fullscreen_vertex_ == INVALID_SHADER_MODULE ||
      lighting_fragment_ == INVALID_SHADER_MODULE) {
    Cleanup();
    return false;
  }

  GraphicsPipelineDesc lighting_desc;
  lighting_desc.vertex_shader = fullscreen_vertex_;
  lighting_desc.fragment_shader = lighting_fragment_;
  lighting_desc.color_attachment_format =
      Format::R16G16B16A16_SFLOAT;
  lighting_desc.color_attachment_count = 1;
  lighting_desc.depth_test_enable = false;
  lighting_desc.depth_write_enable = false;
  lighting_pipeline_ = renderer_->CreateGraphicsTechnique(lighting_desc);

  return geometry_shader_ != INVALID_SHADER &&
         lighting_pipeline_ != INVALID_TECHNIQUE;
}

void DeferredRendering::Cleanup() {
  if (renderer_) {
    if (geometry_shader_ != INVALID_SHADER) {
      renderer_->DestroyShader(geometry_shader_);
    }
    if (lighting_pipeline_ != INVALID_TECHNIQUE) {
      renderer_->DestroyTechnique(lighting_pipeline_);
    }
    if (fullscreen_vertex_ != INVALID_SHADER_MODULE) {
      renderer_->DestroyShaderModule(fullscreen_vertex_);
    }
    if (lighting_fragment_ != INVALID_SHADER_MODULE) {
      renderer_->DestroyShaderModule(lighting_fragment_);
    }
  }
  geometry_shader_ = INVALID_SHADER;
  lighting_pipeline_ = INVALID_TECHNIQUE;
  fullscreen_vertex_ = INVALID_SHADER_MODULE;
  lighting_fragment_ = INVALID_SHADER_MODULE;
  renderer_ = nullptr;
}

SceneRenderGraphOutputs
DeferredRendering::AddRenderGraphPasses(RenderGraph &graph,
                                        uint32_t image_index,
                                        const RenderFrameData &frame_data) {
  if (!renderer_ || !enabled_) {
    return {};
  }

  const uint32_t width = std::max(1u, renderer_->GetRenderWidth());
  const uint32_t height = std::max(1u, renderer_->GetRenderHeight());
  RenderTextureDesc color_desc;
  color_desc.width = width;
  color_desc.height = height;
  color_desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
  color_desc.sampled = true;
  RenderTextureDesc depth_desc = color_desc;
  depth_desc.format = RHITextureFormat::D32_SFLOAT;
  depth_desc.filter = RHISamplerFilter::Nearest;

  const RenderGraphTextureHandle gbuffer_albedo =
      graph.CreateTexture(color_desc);
  const RenderGraphTextureHandle gbuffer_normal =
      graph.CreateTexture(color_desc);
  const RenderGraphTextureHandle gbuffer_material =
      graph.CreateTexture(color_desc);
  const RenderGraphTextureHandle gbuffer_depth =
      graph.CreateTexture(depth_desc);
  const RenderGraphTextureHandle color_hdr = graph.CreateTexture(color_desc);

  struct GBufferPassData {
    RenderGraphTextureView albedo;
    RenderGraphTextureView normal;
    RenderGraphTextureView material;
    RenderGraphTextureView depth;
  };
  const GBufferPassData gbuffer = graph.AddPass<GBufferPassData>(
      "Deferred GBuffer",
      [&, gbuffer_albedo, gbuffer_normal, gbuffer_material,
       gbuffer_depth](RenderGraphPassBuilder &builder, GBufferPassData &data) {
        for (const DrawCall &draw : frame_data.draws) {
          for (const auto &[id, texture] : draw.material.GetTexturesById()) {
            (void)id;
            builder.ReadSampledTexture(texture);
          }
        }
        const RenderGraphAttachmentOps clear_color_ops =
            RenderGraphAttachmentOps::ClearColorStore(
                frame_data.clear_color.r, frame_data.clear_color.g,
                frame_data.clear_color.b, frame_data.clear_color.a);
        data.albedo = builder.WriteColor(gbuffer_albedo, clear_color_ops);
        data.normal = builder.WriteColor(gbuffer_normal, clear_color_ops);
        data.material = builder.WriteColor(gbuffer_material, clear_color_ops);
        data.depth = builder.WriteDepth(
            gbuffer_depth, RenderGraphAttachmentOps::ClearDepthStore(1.0f));
      },
      [this, image_index, &frame_data](const GBufferPassData &data,
                                       const RenderGraphContext &context) {
        MRTSceneRenderPassDesc desc;
        desc.color_targets = {
            context.ResolveTexture(data.albedo),
            context.ResolveTexture(data.normal),
            context.ResolveTexture(data.material),
        };
        desc.depth_target = context.ResolveTexture(data.depth);
        desc.shader_pass = ShaderPassType::GBuffer;
        desc.clear_color = frame_data.clear_color;
        desc.color_attachment_ops = context.GetAttachmentOps(
            RenderGraphResource::TransientTexture(data.albedo.texture),
            RenderGraphTextureAccess::ColorAttachment,
            RenderGraphAttachmentOps::ClearColorStore(
                frame_data.clear_color.r, frame_data.clear_color.g,
                frame_data.clear_color.b, frame_data.clear_color.a));
        desc.depth_attachment_ops = context.GetAttachmentOps(
            RenderGraphResource::TransientTexture(data.depth.texture),
            RenderGraphTextureAccess::DepthWrite,
            RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        return renderer_->RenderScenePassMRT(context.command_buffer,
                                             image_index, desc);
      });

  struct LightingPassData {
    RenderGraphTextureView albedo;
    RenderGraphTextureView normal;
    RenderGraphTextureView material;
    RenderGraphTextureView depth;
    RenderGraphTextureView color;
  };
  const LightingPassData lighting = graph.AddPass<LightingPassData>(
      "Deferred Lighting",
      [&, color_hdr](RenderGraphPassBuilder &builder, LightingPassData &data) {
        data.albedo = builder.ReadSampledTexture(gbuffer.albedo);
        data.normal = builder.ReadSampledTexture(gbuffer.normal);
        data.material = builder.ReadSampledTexture(gbuffer.material);
        data.depth = builder.ReadSampledTexture(gbuffer.depth);
        for (const auto &[id, texture] :
             lighting_parameters_.GetTexturesById()) {
          (void)id;
          builder.ReadSampledTexture(texture);
        }
        data.color = builder.WriteColor(
            color_hdr, RenderGraphAttachmentOps::DontCareStore());
      },
      [this, image_index, &frame_data, width, height](
          const LightingPassData &data, const RenderGraphContext &context) {
        PassParameters parameters = lighting_parameters_;
        parameters.SetTexture(leisure::ParameterId::Literal("gGBufferAlbedo"),
                              context.ResolveTexture(data.albedo));
        parameters.SetTexture(leisure::ParameterId::Literal("gGBufferNormal"),
                              context.ResolveTexture(data.normal));
        parameters.SetTexture(leisure::ParameterId::Literal("gGBufferMaterial"),
                              context.ResolveTexture(data.material));
        parameters.SetTexture(leisure::ParameterId::Literal("gDepth"),
                              context.ResolveTexture(data.depth));
        parameters.SetMatrix4(
            leisure::ParameterId::Literal("inverseViewProjMatrix"),
            Inverse(frame_data.frame.view_proj));
        parameters.SetVector3(leisure::ParameterId::Literal("cameraPos"),
                              frame_data.frame.camera_pos);
        parameters.SetVector2(
            leisure::ParameterId::Literal("screenSize"),
            Vec2(static_cast<float>(width), static_cast<float>(height)));

        FullscreenPassDesc desc;
        desc.technique = lighting_pipeline_;
        desc.color_target = context.ResolveTexture(data.color);
        desc.parameters = std::move(parameters);
        desc.color_attachment_ops = context.GetAttachmentOps(
            RenderGraphResource::TransientTexture(data.color.texture),
            RenderGraphTextureAccess::ColorAttachment,
            RenderGraphAttachmentOps::DontCareStore());
        return renderer_->RenderFullscreenPass(context.command_buffer,
                                               image_index, desc);
      });

  return {.color_hdr = lighting.color, .depth = gbuffer.depth};
}

} // namespace leisure
