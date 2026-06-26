#pragma once

#include <cstdint>
#include <string>

#include "leisure/render/handles.h"
#include "leisure/render/material.h"

namespace leisure {

class IRenderer;
class RenderGraph;
struct RenderFrameData;

class DeferredRendering {
public:
    DeferredRendering() = default;
    ~DeferredRendering();

    bool Initialize(IRenderer* renderer, const std::string& shader_directory);
    void Cleanup();

    void SetEnabled(bool enabled) { enabled_ = enabled; }
    bool IsEnabled() const { return enabled_; }

    PipelineHandle GetGeometryPipeline() const {
        return geometry_pipeline_;
    }

    MaterialParameters& LightingParameters() {
        return lighting_parameters_;
    }
    const MaterialParameters& LightingParameters() const {
        return lighting_parameters_;
    }

    bool AddRenderGraphPasses(RenderGraph& graph, uint32_t image_index,
                              const RenderFrameData& frame_data);

private:
    bool EnsureRenderTextures(uint32_t width, uint32_t height);

    IRenderer* renderer_ = nullptr;
    std::string shader_directory_;
    bool enabled_ = true;
    uint32_t width_ = 0;
    uint32_t height_ = 0;

    TextureHandle gbuffer_albedo_ = INVALID_TEXTURE;
    TextureHandle gbuffer_normal_ = INVALID_TEXTURE;
    TextureHandle gbuffer_material_ = INVALID_TEXTURE;
    TextureHandle gbuffer_depth_ = INVALID_TEXTURE;

    ShaderHandle geometry_vertex_ = INVALID_SHADER;
    ShaderHandle geometry_fragment_ = INVALID_SHADER;
    ShaderHandle fullscreen_vertex_ = INVALID_SHADER;
    ShaderHandle lighting_fragment_ = INVALID_SHADER;

    PipelineHandle geometry_pipeline_ = INVALID_PIPELINE;
    PipelineHandle lighting_pipeline_ = INVALID_PIPELINE;
    MaterialParameters lighting_parameters_;
};

}  // namespace leisure
