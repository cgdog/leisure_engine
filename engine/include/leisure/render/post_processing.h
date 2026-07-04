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

struct BloomSettings {
    bool enabled = true;
    float threshold = 1.0f;
    float soft_knee = 0.5f;
    float intensity = 0.8f;
    float radius = 1.0f;
    float resolution_scale = 1.0f;
};

struct VignetteSettings {
    bool enabled = true;
    float intensity = 0.35f;
    float smoothness = 0.45f;
    float roundness = 1.0f;
};

enum class ToneMappingOperator : int32_t {
    Reinhard = 0,
    Aces = 1,
};

struct ToneMappingSettings {
    bool enabled = true;
    float exposure = 1.0f;
    ToneMappingOperator operator_type = ToneMappingOperator::Aces;
};

using PostProcessEffectHandle = uint32_t;
constexpr PostProcessEffectHandle INVALID_POST_PROCESS_EFFECT = 0xFFFFFFFF;

struct CustomPostProcessDesc {
    std::string name;
    std::string fragment_shader;
    bool enabled = true;
    MaterialParameters parameters;
};

class PostProcessing {
public:
    PostProcessing() = default;
    ~PostProcessing();

    bool Initialize(IRenderer* renderer, const std::string& shader_directory);
    void Cleanup();

    void SetEnabled(bool enabled) { enabled_ = enabled; }
    bool IsEnabled() const { return enabled_; }

    BloomSettings& Bloom() { return bloom_; }
    const BloomSettings& Bloom() const { return bloom_; }
    VignetteSettings& Vignette() { return vignette_; }
    const VignetteSettings& Vignette() const { return vignette_; }
    ToneMappingSettings& ToneMapping() { return tone_mapping_; }
    const ToneMappingSettings& ToneMapping() const { return tone_mapping_; }

    PostProcessEffectHandle AddCustomEffect(
        const CustomPostProcessDesc& desc);
    bool SetCustomEffectEnabled(
        PostProcessEffectHandle effect, bool enabled);
    bool IsCustomEffectEnabled(
        PostProcessEffectHandle effect) const;
    MaterialParameters* GetCustomEffectParameters(
        PostProcessEffectHandle effect);

    bool AddRenderGraphPasses(
        RenderGraph& graph, uint32_t image_index,
        const RenderFrameData& frame_data);

private:
    struct CustomEffect {
        std::string name;
        bool enabled = true;
        ShaderHandle fragment_shader = INVALID_SHADER;
        PipelineHandle pipeline = INVALID_PIPELINE;
        MaterialParameters parameters;
    };

    bool EnsureRenderTextures(uint32_t width, uint32_t height);
    PipelineHandle CreateFullscreenPipeline(ShaderHandle fragment_shader);
    TextureHandle AlternateTarget(TextureHandle input) const;
    void AddFullscreenPass(
        RenderGraph& graph, const std::string& name,
        PipelineHandle pipeline, TextureHandle input,
        TextureHandle output, MaterialParameters parameters,
        uint32_t image_index, bool present);

    IRenderer* renderer_ = nullptr;
    std::string shader_directory_;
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

    ShaderHandle fullscreen_vertex_ = INVALID_SHADER;
    ShaderHandle bloom_extract_fragment_ = INVALID_SHADER;
    ShaderHandle bloom_blur_fragment_ = INVALID_SHADER;
    ShaderHandle bloom_composite_fragment_ = INVALID_SHADER;
    ShaderHandle vignette_fragment_ = INVALID_SHADER;
    ShaderHandle tone_mapping_fragment_ = INVALID_SHADER;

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
