#include "leisure/render/post_processing.h"

#include <algorithm>
#include <filesystem>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

#include "leisure/render/frame_data.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_constants.h"

namespace leisure {
namespace {

std::string ShaderPath(
    const std::string& directory, const std::string& filename) {
    return (std::filesystem::path(directory) / filename).string();
}

}  // namespace

PostProcessing::~PostProcessing() {
    Cleanup();
}

bool PostProcessing::Initialize(
    IRenderer* renderer, const std::string& shader_directory) {
    Cleanup();
    if (!renderer) {
        return false;
    }
    renderer_ = renderer;
    shader_directory_ = shader_directory;

    fullscreen_vertex_ = renderer_->LoadShader(
        ShaderPath(shader_directory_, "fullscreen.vert.slang"), "main");
    bloom_extract_fragment_ = renderer_->LoadShader(
        ShaderPath(shader_directory_, "bloom_extract.frag.slang"), "main");
    bloom_blur_fragment_ = renderer_->LoadShader(
        ShaderPath(shader_directory_, "bloom_blur.frag.slang"), "main");
    bloom_composite_fragment_ = renderer_->LoadShader(
        ShaderPath(shader_directory_, "bloom_composite.frag.slang"), "main");
    vignette_fragment_ = renderer_->LoadShader(
        ShaderPath(shader_directory_, "vignette.frag.slang"), "main");
    tone_mapping_fragment_ = renderer_->LoadShader(
        ShaderPath(shader_directory_, "tone_mapping.frag.slang"), "main");

    if (fullscreen_vertex_ == INVALID_SHADER ||
        !EnsureRenderTextures(
            std::max(1u, renderer_->GetRenderWidth()),
            std::max(1u, renderer_->GetRenderHeight()))) {
        LOG_ERROR("Failed to initialize post processing");
        Cleanup();
        return false;
    }

    bloom_extract_pipeline_ =
        CreateFullscreenPipeline(bloom_extract_fragment_);
    bloom_blur_pipeline_ =
        CreateFullscreenPipeline(bloom_blur_fragment_);
    bloom_composite_pipeline_ =
        CreateFullscreenPipeline(bloom_composite_fragment_);
    vignette_pipeline_ =
        CreateFullscreenPipeline(vignette_fragment_);
    tone_mapping_pipeline_ =
        CreateFullscreenPipeline(tone_mapping_fragment_);

    if (bloom_extract_pipeline_ == INVALID_PIPELINE ||
        bloom_blur_pipeline_ == INVALID_PIPELINE ||
        bloom_composite_pipeline_ == INVALID_PIPELINE ||
        vignette_pipeline_ == INVALID_PIPELINE ||
        tone_mapping_pipeline_ == INVALID_PIPELINE) {
        LOG_ERROR("Failed to initialize post processing");
        Cleanup();
        return false;
    }
    renderer_->SetPostProcessing(this);
    return true;
}

void PostProcessing::Cleanup() {
    if (renderer_) {
        renderer_->SetPostProcessing(nullptr);
        for (CustomEffect& effect : custom_effects_) {
            if (effect.pipeline != INVALID_PIPELINE) {
                renderer_->DestroyPipeline(effect.pipeline);
            }
            if (effect.fragment_shader != INVALID_SHADER) {
                renderer_->DestroyShader(effect.fragment_shader);
            }
        }
        for (PipelineHandle pipeline : {
                 bloom_extract_pipeline_, bloom_blur_pipeline_,
                 bloom_composite_pipeline_, vignette_pipeline_,
                 tone_mapping_pipeline_}) {
            if (pipeline != INVALID_PIPELINE) {
                renderer_->DestroyPipeline(pipeline);
            }
        }
        for (ShaderHandle shader : {
                 bloom_extract_fragment_, bloom_blur_fragment_,
                 bloom_composite_fragment_, vignette_fragment_,
                 tone_mapping_fragment_, fullscreen_vertex_}) {
            if (shader != INVALID_SHADER) {
                renderer_->DestroyShader(shader);
            }
        }
        for (TextureHandle texture : {
                 scene_color_, scene_depth_, ping_, pong_}) {
            if (texture != INVALID_TEXTURE) {
                renderer_->DestroyTexture(texture);
            }
        }
    }

    renderer_ = nullptr;
    custom_effects_.clear();
    scene_color_ = INVALID_TEXTURE;
    scene_depth_ = INVALID_TEXTURE;
    ping_ = INVALID_TEXTURE;
    pong_ = INVALID_TEXTURE;
    fullscreen_vertex_ = INVALID_SHADER;
    bloom_extract_fragment_ = INVALID_SHADER;
    bloom_blur_fragment_ = INVALID_SHADER;
    bloom_composite_fragment_ = INVALID_SHADER;
    vignette_fragment_ = INVALID_SHADER;
    tone_mapping_fragment_ = INVALID_SHADER;
    bloom_extract_pipeline_ = INVALID_PIPELINE;
    bloom_blur_pipeline_ = INVALID_PIPELINE;
    bloom_composite_pipeline_ = INVALID_PIPELINE;
    vignette_pipeline_ = INVALID_PIPELINE;
    tone_mapping_pipeline_ = INVALID_PIPELINE;
    width_ = 0;
    height_ = 0;
    bloom_width_ = 0;
    bloom_height_ = 0;
    color_attachment_format_ = Format::R16G16B16A16_SFLOAT;
}

PipelineHandle PostProcessing::CreateFullscreenPipeline(
    ShaderHandle fragment_shader) {
    if (fullscreen_vertex_ == INVALID_SHADER ||
        fragment_shader == INVALID_SHADER) {
        return INVALID_PIPELINE;
    }
    GraphicsPipelineDesc desc;
    desc.vertex_shader = fullscreen_vertex_;
    desc.fragment_shader = fragment_shader;
    desc.cull_mode = CullMode::None;
    desc.color_attachment_format = color_attachment_format_;
    desc.depth_attachment_format = RHIFormat::Undefined;
    desc.depth_test_enable = false;
    desc.depth_write_enable = false;
    return renderer_->CreateGraphicsPipeline(desc);
}

bool PostProcessing::EnsureRenderTextures(
    uint32_t width, uint32_t height) {
    const float bloom_scale =
        std::clamp(bloom_.resolution_scale, 0.25f, 1.0f);
    const uint32_t bloom_width = std::max(
        1u,
        static_cast<uint32_t>(
            static_cast<float>(width) * bloom_scale + 0.5f));
    const uint32_t bloom_height = std::max(
        1u,
        static_cast<uint32_t>(
            static_cast<float>(height) * bloom_scale + 0.5f));
    if (width_ == width && height_ == height &&
        bloom_width_ == bloom_width && bloom_height_ == bloom_height &&
        scene_color_ != INVALID_TEXTURE) {
        return true;
    }
    if (scene_color_ == INVALID_TEXTURE) {
        RenderTextureDesc color_desc;
        color_desc.width = width;
        color_desc.height = height;
        color_desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
        scene_color_ = renderer_->CreateRenderTexture(color_desc);

        RenderTextureDesc bloom_desc = color_desc;
        bloom_desc.width = bloom_width;
        bloom_desc.height = bloom_height;
        ping_ = renderer_->CreateRenderTexture(bloom_desc);
        pong_ = renderer_->CreateRenderTexture(bloom_desc);

        RenderTextureDesc depth_desc;
        depth_desc.width = width;
        depth_desc.height = height;
        depth_desc.format = RHITextureFormat::D32_SFLOAT;
        depth_desc.filter = RHISamplerFilter::Nearest;
        scene_depth_ = renderer_->CreateRenderTexture(depth_desc);
    } else {
        if (!renderer_->ResizeRenderTexture(scene_color_, width, height) ||
            !renderer_->ResizeRenderTexture(scene_depth_, width, height) ||
            !renderer_->ResizeRenderTexture(ping_, bloom_width, bloom_height) ||
            !renderer_->ResizeRenderTexture(pong_, bloom_width, bloom_height)) {
            return false;
        }
    }
    width_ = width;
    height_ = height;
    bloom_width_ = bloom_width;
    bloom_height_ = bloom_height;
    TextureInfo color_info;
    if (!renderer_->GetTextureInfo(scene_color_, &color_info)) {
        return false;
    }
    color_attachment_format_ =
        ToPipelineAttachmentFormat(color_info.format);
    return scene_color_ != INVALID_TEXTURE &&
        scene_depth_ != INVALID_TEXTURE &&
        ping_ != INVALID_TEXTURE && pong_ != INVALID_TEXTURE;
}

PostProcessEffectHandle PostProcessing::AddCustomEffect(
    const CustomPostProcessDesc& desc) {
    if (!renderer_ || desc.fragment_shader.empty()) {
        return INVALID_POST_PROCESS_EFFECT;
    }
    CustomEffect effect;
    effect.name = desc.name.empty() ? "Custom Post Process" : desc.name;
    effect.enabled = desc.enabled;
    effect.parameters = desc.parameters;
    effect.fragment_shader =
        renderer_->LoadShader(desc.fragment_shader, "main");
    effect.pipeline = CreateFullscreenPipeline(effect.fragment_shader);
    if (effect.fragment_shader == INVALID_SHADER ||
        effect.pipeline == INVALID_PIPELINE) {
        if (effect.pipeline != INVALID_PIPELINE) {
            renderer_->DestroyPipeline(effect.pipeline);
        }
        if (effect.fragment_shader != INVALID_SHADER) {
            renderer_->DestroyShader(effect.fragment_shader);
        }
        return INVALID_POST_PROCESS_EFFECT;
    }
    custom_effects_.push_back(std::move(effect));
    return static_cast<PostProcessEffectHandle>(
        custom_effects_.size() - 1);
}

bool PostProcessing::SetCustomEffectEnabled(
    PostProcessEffectHandle effect, bool enabled) {
    if (effect >= custom_effects_.size()) {
        return false;
    }
    custom_effects_[effect].enabled = enabled;
    return true;
}

bool PostProcessing::IsCustomEffectEnabled(
    PostProcessEffectHandle effect) const {
    return effect < custom_effects_.size() &&
        custom_effects_[effect].enabled;
}

MaterialParameters* PostProcessing::GetCustomEffectParameters(
    PostProcessEffectHandle effect) {
    return effect < custom_effects_.size() ?
        &custom_effects_[effect].parameters : nullptr;
}

TextureHandle PostProcessing::AlternateTarget(TextureHandle input) const {
    return input == ping_ ? pong_ : ping_;
}

void PostProcessing::AddFullscreenPass(
    RenderGraph& graph, const std::string& name,
    PipelineHandle pipeline, TextureHandle input,
    TextureHandle output, MaterialParameters parameters,
    uint32_t image_index, bool present) {
    parameters.SetTexture("gSource", input);
    std::vector<TextureHandle> reads;
    reads.reserve(parameters.GetTextures().size());
    for (const auto& [name, texture] : parameters.GetTextures()) {
        (void)name;
        reads.push_back(texture);
    }
    graph.AddPass(
        name,
        [reads = std::move(reads), output, present](
            RenderGraphPassBuilder& builder) {
            for (TextureHandle texture : reads) {
                builder.ReadTexture(texture);
            }
            const RenderGraphAttachmentOps target_ops =
                RenderGraphAttachmentOps::DontCareStore();
            if (present) {
                builder.WriteBackbuffer(target_ops);
            } else {
                builder.WriteColor(output, target_ops);
            }
        },
        [this, pipeline, output, parameters = std::move(parameters),
         image_index, present](const RenderGraphContext& context) {
            FullscreenPassDesc desc;
            desc.pipeline = pipeline;
            desc.color_target = present ?
                BACKBUFFER_TEXTURE : output;
            desc.material = parameters;
            desc.color_attachment_ops = context.GetAttachmentOps(
                present ? RenderGraphResource::Backbuffer() :
                    RenderGraphResource::Texture(output),
                RenderGraphTextureAccess::ColorAttachment,
                RenderGraphAttachmentOps::DontCareStore());
            desc.render_overlay = present;
            return renderer_->RenderFullscreenPass(
                context.command_buffer, image_index, desc);
        });
}

bool PostProcessing::AddRenderGraphPasses(
    RenderGraph& graph, uint32_t image_index,
    const RenderFrameData& frame_data) {
    if (!renderer_ || !enabled_ ||
        !EnsureRenderTextures(
            std::max(1u, renderer_->GetRenderWidth()),
            std::max(1u, renderer_->GetRenderHeight()))) {
        return false;
    }

    graph.AddPass(
        "HDR Scene",
        [&](RenderGraphPassBuilder& builder) {
            for (const DrawCall& draw : frame_data.draws) {
                for (const auto& [name, texture] :
                     draw.material.GetTextures()) {
                    (void)name;
                    builder.ReadTexture(texture);
                }
            }
            builder.ReadTexture(frame_data.environment.skybox);
            builder.ReadTexture(frame_data.environment.irradiance);
            builder.ReadTexture(frame_data.environment.prefiltered);
            builder.ReadTexture(frame_data.environment.brdf_lut);
            builder.WriteColor(
                scene_color_,
                RenderGraphAttachmentOps::ClearColorStore(
                    frame_data.clear_color.r, frame_data.clear_color.g,
                    frame_data.clear_color.b, frame_data.clear_color.a));
            builder.WriteDepth(
                scene_depth_,
                RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        },
        [this, image_index, &frame_data](
            const RenderGraphContext& context) {
            SceneRenderPassDesc desc;
            desc.color_target = scene_color_;
            desc.depth_target = scene_depth_;
            desc.clear_color = frame_data.clear_color;
            desc.color_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Texture(scene_color_),
                RenderGraphTextureAccess::ColorAttachment,
                RenderGraphAttachmentOps::ClearColorStore(
                    frame_data.clear_color.r, frame_data.clear_color.g,
                    frame_data.clear_color.b, frame_data.clear_color.a));
            desc.depth_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Texture(scene_depth_),
                RenderGraphTextureAccess::DepthAttachment,
                RenderGraphAttachmentOps::ClearDepthStore(1.0f));
            return renderer_->RenderScenePass(
                context.command_buffer, image_index, desc);
        });

    TextureHandle current = scene_color_;
    if (bloom_.enabled) {
        MaterialParameters extract;
        extract.SetFloat("threshold", bloom_.threshold);
        extract.SetFloat("softKnee", bloom_.soft_knee);
        AddFullscreenPass(
            graph, "Bloom Extract", bloom_extract_pipeline_,
            current, ping_, std::move(extract), image_index, false);

        MaterialParameters blur_horizontal;
        blur_horizontal.SetVector2(
            "texelSize", Vec2(
                1.0f / static_cast<float>(bloom_width_),
                1.0f / static_cast<float>(bloom_height_)));
        blur_horizontal.SetVector2("direction", Vec2(1.0f, 0.0f));
        blur_horizontal.SetFloat("radius", bloom_.radius);
        AddFullscreenPass(
            graph, "Bloom Blur Horizontal", bloom_blur_pipeline_,
            ping_, pong_, std::move(blur_horizontal),
            image_index, false);

        MaterialParameters blur_vertical;
        blur_vertical.SetVector2(
            "texelSize", Vec2(
                1.0f / static_cast<float>(bloom_width_),
                1.0f / static_cast<float>(bloom_height_)));
        blur_vertical.SetVector2("direction", Vec2(0.0f, 1.0f));
        blur_vertical.SetFloat("radius", bloom_.radius);
        AddFullscreenPass(
            graph, "Bloom Blur Vertical", bloom_blur_pipeline_,
            pong_, ping_, std::move(blur_vertical),
            image_index, false);

        MaterialParameters composite;
        composite.SetTexture("gBloom", ping_);
        composite.SetFloat("intensity", bloom_.intensity);
        AddFullscreenPass(
            graph, "Bloom Composite", bloom_composite_pipeline_,
            scene_color_, pong_, std::move(composite),
            image_index, false);
        current = pong_;
    }

    for (CustomEffect& effect : custom_effects_) {
        if (!effect.enabled) {
            continue;
        }
        const TextureHandle output = AlternateTarget(current);
        AddFullscreenPass(
            graph, effect.name, effect.pipeline, current, output,
            effect.parameters, image_index, false);
        current = output;
    }

    if (vignette_.enabled) {
        const TextureHandle output = AlternateTarget(current);
        MaterialParameters parameters;
        parameters.SetFloat("intensity", vignette_.intensity);
        parameters.SetFloat("smoothness", vignette_.smoothness);
        parameters.SetFloat("roundness", vignette_.roundness);
        AddFullscreenPass(
            graph, "Vignette", vignette_pipeline_, current, output,
            std::move(parameters), image_index, false);
        current = output;
    }

    MaterialParameters tone_mapping;
    tone_mapping.SetFloat("exposure", tone_mapping_.exposure);
    tone_mapping.SetInt("enabled", tone_mapping_.enabled ? 1 : 0);
    tone_mapping.SetInt(
        "operatorType",
        static_cast<int32_t>(tone_mapping_.operator_type));
    AddFullscreenPass(
        graph, "Tone Mapping / Present", tone_mapping_pipeline_,
        current, BACKBUFFER_TEXTURE, std::move(tone_mapping),
        image_index, true);
    return true;
}

}  // namespace leisure
