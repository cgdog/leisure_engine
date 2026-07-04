#include "leisure/render/deferred_rendering.h"

#include "leisure/render/frame_data.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"
#include "leisure/render/renderer.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include <leisure/math/math.h>

namespace leisure {

DeferredRendering::~DeferredRendering() {
    Cleanup();
}

bool DeferredRendering::Initialize(
    IRenderer* renderer, const std::string& shader_directory) {
    Cleanup();
    if (!renderer) return false;
    renderer_ = renderer;
    shader_directory_ = shader_directory;

    const std::filesystem::path root(shader_directory_);
    geometry_vertex_ = renderer_->LoadShader(
        (root / "pbr.vert.slang").string(), "main");
    geometry_fragment_ = renderer_->LoadShader(
        (root / "deferred_gbuffer.frag.slang").string(), "main");
    fullscreen_vertex_ = renderer_->LoadShader(
        (root / "post_processing/fullscreen.vert.slang").string(), "main");
    lighting_fragment_ = renderer_->LoadShader(
        (root / "deferred_lighting.frag.slang").string(), "main");

    if (geometry_vertex_ == INVALID_SHADER ||
        geometry_fragment_ == INVALID_SHADER ||
        fullscreen_vertex_ == INVALID_SHADER ||
        lighting_fragment_ == INVALID_SHADER ||
        !EnsureRenderTextures(
            std::max(1u, renderer_->GetRenderWidth()),
            std::max(1u, renderer_->GetRenderHeight()))) {
        Cleanup();
        return false;
    }

    TextureInfo gbuffer_info;
    if (!renderer_->GetTextureInfo(gbuffer_albedo_, &gbuffer_info)) {
        Cleanup();
        return false;
    }

    GraphicsPipelineDesc geometry_desc;
    geometry_desc.vertex_shader = geometry_vertex_;
    geometry_desc.fragment_shader = geometry_fragment_;
    geometry_desc.color_attachment_format =
        ToPipelineAttachmentFormat(gbuffer_info.format);
    geometry_desc.color_attachment_count = 3;
    geometry_desc.depth_attachment_format = Format::D32_SFLOAT;
    geometry_pipeline_ = renderer_->CreateGraphicsPipeline(geometry_desc);

    GraphicsPipelineDesc lighting_desc;
    lighting_desc.vertex_shader = fullscreen_vertex_;
    lighting_desc.fragment_shader = lighting_fragment_;
    lighting_desc.depth_test_enable = false;
    lighting_desc.depth_write_enable = false;
    lighting_pipeline_ = renderer_->CreateGraphicsPipeline(lighting_desc);

    return geometry_pipeline_ != INVALID_PIPELINE &&
        lighting_pipeline_ != INVALID_PIPELINE;
}

void DeferredRendering::Cleanup() {
    if (renderer_) {
        if (geometry_pipeline_ != INVALID_PIPELINE) {
            renderer_->DestroyPipeline(geometry_pipeline_);
        }
        if (lighting_pipeline_ != INVALID_PIPELINE) {
            renderer_->DestroyPipeline(lighting_pipeline_);
        }
        if (geometry_vertex_ != INVALID_SHADER) {
            renderer_->DestroyShader(geometry_vertex_);
        }
        if (geometry_fragment_ != INVALID_SHADER) {
            renderer_->DestroyShader(geometry_fragment_);
        }
        if (fullscreen_vertex_ != INVALID_SHADER) {
            renderer_->DestroyShader(fullscreen_vertex_);
        }
        if (lighting_fragment_ != INVALID_SHADER) {
            renderer_->DestroyShader(lighting_fragment_);
        }
        if (gbuffer_albedo_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(gbuffer_albedo_);
        }
        if (gbuffer_normal_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(gbuffer_normal_);
        }
        if (gbuffer_material_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(gbuffer_material_);
        }
        if (gbuffer_depth_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(gbuffer_depth_);
        }
    }
    geometry_pipeline_ = INVALID_PIPELINE;
    lighting_pipeline_ = INVALID_PIPELINE;
    geometry_vertex_ = INVALID_SHADER;
    geometry_fragment_ = INVALID_SHADER;
    fullscreen_vertex_ = INVALID_SHADER;
    lighting_fragment_ = INVALID_SHADER;
    gbuffer_albedo_ = INVALID_TEXTURE;
    gbuffer_normal_ = INVALID_TEXTURE;
    gbuffer_material_ = INVALID_TEXTURE;
    gbuffer_depth_ = INVALID_TEXTURE;
    width_ = 0;
    height_ = 0;
    renderer_ = nullptr;
}

bool DeferredRendering::EnsureRenderTextures(uint32_t width, uint32_t height) {
    if (!renderer_) return false;
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width_ == width && height_ == height &&
        gbuffer_albedo_ != INVALID_TEXTURE &&
        gbuffer_normal_ != INVALID_TEXTURE &&
        gbuffer_material_ != INVALID_TEXTURE &&
        gbuffer_depth_ != INVALID_TEXTURE) {
        return true;
    }

    RenderTextureDesc color_desc;
    color_desc.width = width;
    color_desc.height = height;
    color_desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
    color_desc.sampled = true;
    RenderTextureDesc depth_desc = color_desc;
    depth_desc.format = RHITextureFormat::D32_SFLOAT;
    depth_desc.filter = RHISamplerFilter::Nearest;

    auto recreate = [&](TextureHandle* handle,
                        const RenderTextureDesc& desc) {
        if (*handle == INVALID_TEXTURE) {
            *handle = renderer_->CreateRenderTexture(desc);
            return *handle != INVALID_TEXTURE;
        }
        return renderer_->ResizeRenderTexture(*handle, desc.width, desc.height);
    };

    width_ = width;
    height_ = height;
    return recreate(&gbuffer_albedo_, color_desc) &&
        recreate(&gbuffer_normal_, color_desc) &&
        recreate(&gbuffer_material_, color_desc) &&
        recreate(&gbuffer_depth_, depth_desc);
}

bool DeferredRendering::AddRenderGraphPasses(
    RenderGraph& graph, uint32_t image_index,
    const RenderFrameData& frame_data) {
    if (!renderer_ || !enabled_ ||
        !EnsureRenderTextures(
            std::max(1u, renderer_->GetRenderWidth()),
            std::max(1u, renderer_->GetRenderHeight()))) {
        return false;
    }

    graph.AddPass(
        "Deferred GBuffer",
        [&](RenderGraphPassBuilder& builder) {
            for (const DrawCall& draw : frame_data.draws) {
                for (const auto& [name, texture] :
                     draw.material.GetTextures()) {
                    (void)name;
                    builder.ReadTexture(texture);
                }
            }
            const RenderGraphAttachmentOps clear_color_ops =
                RenderGraphAttachmentOps::ClearColorStore(
                    frame_data.clear_color.r, frame_data.clear_color.g,
                    frame_data.clear_color.b, frame_data.clear_color.a);
            builder.WriteColor(gbuffer_albedo_, clear_color_ops);
            builder.WriteColor(gbuffer_normal_, clear_color_ops);
            builder.WriteColor(gbuffer_material_, clear_color_ops);
            builder.WriteDepth(
                gbuffer_depth_,
                RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        },
        [this, image_index, &frame_data](
            const RenderGraphContext& context) {
            MRTSceneRenderPassDesc desc;
            desc.color_targets = {
                gbuffer_albedo_, gbuffer_normal_, gbuffer_material_,
            };
            desc.depth_target = gbuffer_depth_;
            desc.clear_color = frame_data.clear_color;
            desc.color_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Texture(gbuffer_albedo_),
                RenderGraphTextureAccess::ColorAttachment,
                RenderGraphAttachmentOps::ClearColorStore(
                    frame_data.clear_color.r, frame_data.clear_color.g,
                    frame_data.clear_color.b, frame_data.clear_color.a));
            desc.depth_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Texture(gbuffer_depth_),
                RenderGraphTextureAccess::DepthAttachment,
                RenderGraphAttachmentOps::ClearDepthStore(1.0f));
            return renderer_->RenderScenePassMRT(
                context.command_buffer, image_index, desc);
        });

    graph.AddPass(
        "Deferred Lighting",
        [&](RenderGraphPassBuilder& builder) {
            builder.ReadTexture(gbuffer_albedo_);
            builder.ReadTexture(gbuffer_normal_);
            builder.ReadTexture(gbuffer_material_);
            builder.ReadTexture(gbuffer_depth_);
            for (const auto& [name, texture] :
                 lighting_parameters_.GetTextures()) {
                (void)name;
                builder.ReadTexture(texture);
            }
            builder.WriteBackbuffer(RenderGraphAttachmentOps::DontCareStore());
        },
        [this, image_index, &frame_data](
            const RenderGraphContext& context) {
            MaterialParameters parameters = lighting_parameters_;
            parameters.SetTexture("gGBufferAlbedo", gbuffer_albedo_);
            parameters.SetTexture("gGBufferNormal", gbuffer_normal_);
            parameters.SetTexture("gGBufferMaterial", gbuffer_material_);
            parameters.SetTexture("gDepth", gbuffer_depth_);
            parameters.SetMatrix4(
                "inverseViewProjMatrix",
                Inverse(frame_data.frame.view_proj));
            parameters.SetVector3("cameraPos", frame_data.frame.camera_pos);
            parameters.SetVector2(
                "screenSize",
                Vec2(static_cast<float>(width_),
                          static_cast<float>(height_)));

            FullscreenPassDesc desc;
            desc.pipeline = lighting_pipeline_;
            desc.color_target = BACKBUFFER_TEXTURE;
            desc.material = std::move(parameters);
            desc.color_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Backbuffer(),
                RenderGraphTextureAccess::ColorAttachment,
                RenderGraphAttachmentOps::DontCareStore());
            desc.render_overlay = true;
            return renderer_->RenderFullscreenPass(
                context.command_buffer, image_index, desc);
        });

    return true;
}

}  // namespace leisure
