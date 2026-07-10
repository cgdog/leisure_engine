#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "leisure/render/handles.h"
#include "leisure/render/material.h"
#include "leisure/rhi/rhi_constants.h"

namespace leisure {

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
};

/** Edge-darkening post-process settings. */
struct VignetteSettings {
    bool enabled = true;
    float intensity = 0.35f;
    float smoothness = 0.45f;
    float roundness = 1.0f;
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

/** Opaque identifier for a custom effect owned by PostProcessing. */
using PostProcessEffectHandle = uint32_t;
/** Invalid custom effect handle. */
constexpr PostProcessEffectHandle INVALID_POST_PROCESS_EFFECT = 0xFFFFFFFF;

/** Source shader, initial state, and parameters for a custom effect. */
struct CustomPostProcessDesc {
    /** Human-readable RenderGraph pass name. */
    std::string name;
    /** Logical Slang fragment-shader resource identifier. */
    std::string fragment_shader;
    /** Initial effect enabled state. */
    bool enabled = true;
    /** Initial material parameters copied into the effect. */
    MaterialParameters parameters;
};

/** Engine HDR post-processing chain with built-in and custom effects. */
class PostProcessing {
public:
    /** Creates an uninitialized post-processing chain. */
    PostProcessing() = default;
    /** Releases owned render textures, shaders, and pipelines. */
    ~PostProcessing();

    /** Loads built-in `engine://` shaders and creates fullscreen pipelines. */
    bool Initialize(IRenderer* renderer);
    /** Releases all renderer resources. */
    void Cleanup();

    void SetEnabled(bool enabled) { enabled_ = enabled; }
    bool IsEnabled() const { return enabled_; }

    /** Returns mutable/read-only built-in effect settings. */
    BloomSettings& Bloom() { return bloom_; }
    const BloomSettings& Bloom() const { return bloom_; }
    VignetteSettings& Vignette() { return vignette_; }
    const VignetteSettings& Vignette() const { return vignette_; }
    ToneMappingSettings& ToneMapping() { return tone_mapping_; }
    const ToneMappingSettings& ToneMapping() const { return tone_mapping_; }

    /** Loads and appends a custom fullscreen effect. */
    PostProcessEffectHandle AddCustomEffect(
        const CustomPostProcessDesc& desc);
    /** Enables or disables an existing custom effect. */
    bool SetCustomEffectEnabled(
        PostProcessEffectHandle effect, bool enabled);
    bool IsCustomEffectEnabled(
        PostProcessEffectHandle effect) const;
    /** Returns mutable parameters for an effect, or nullptr. */
    MaterialParameters* GetCustomEffectParameters(
        PostProcessEffectHandle effect);

    /** Adds HDR scene, enabled effects, and final presentation passes. */
    bool AddRenderGraphPasses(
        RenderGraph& graph, uint32_t image_index,
        const RenderFrameData& frame_data);

private:
    struct CustomEffect {
        std::string name;
        bool enabled = true;
        ShaderModuleHandle fragment_shader = INVALID_SHADER_MODULE;
        PipelineHandle pipeline = INVALID_PIPELINE;
        MaterialParameters parameters;
    };

    bool EnsureRenderTextures(uint32_t width, uint32_t height);
    PipelineHandle CreateFullscreenPipeline(ShaderModuleHandle fragment_shader);
    TextureHandle AlternateTarget(TextureHandle input) const;
    void AddFullscreenPass(
        RenderGraph& graph, const std::string& name,
        PipelineHandle pipeline, TextureHandle input,
        TextureHandle output, MaterialParameters parameters,
        uint32_t image_index, bool present);

    IRenderer* renderer_ = nullptr;
    bool enabled_ = true;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    uint32_t bloom_width_ = 0;
    uint32_t bloom_height_ = 0;
    RHIFormat color_attachment_format_ = Format::R16G16B16A16_SFLOAT;

    TextureHandle scene_color_ = INVALID_TEXTURE;
    TextureHandle scene_depth_ = INVALID_TEXTURE;
    TextureHandle ping_ = INVALID_TEXTURE;
    TextureHandle pong_ = INVALID_TEXTURE;

    ShaderModuleHandle fullscreen_vertex_ = INVALID_SHADER_MODULE;
    ShaderModuleHandle bloom_extract_fragment_ = INVALID_SHADER_MODULE;
    ShaderModuleHandle bloom_blur_fragment_ = INVALID_SHADER_MODULE;
    ShaderModuleHandle bloom_composite_fragment_ = INVALID_SHADER_MODULE;
    ShaderModuleHandle vignette_fragment_ = INVALID_SHADER_MODULE;
    ShaderModuleHandle tone_mapping_fragment_ = INVALID_SHADER_MODULE;

    PipelineHandle bloom_extract_pipeline_ = INVALID_PIPELINE;
    PipelineHandle bloom_blur_pipeline_ = INVALID_PIPELINE;
    PipelineHandle bloom_composite_pipeline_ = INVALID_PIPELINE;
    PipelineHandle vignette_pipeline_ = INVALID_PIPELINE;
    PipelineHandle tone_mapping_pipeline_ = INVALID_PIPELINE;

    BloomSettings bloom_;
    VignetteSettings vignette_;
    ToneMappingSettings tone_mapping_;
    std::vector<CustomEffect> custom_effects_;
};

}  // namespace leisure
