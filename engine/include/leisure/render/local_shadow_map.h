#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "leisure/core/layer.h"
#include "leisure/render/handles.h"

namespace leisure {

class IRHICommandBuffer;
class IRHIDevice;
class IRHISampler;
class IRHITexture;
class IRenderer;
class MaterialParameters;
class RenderGraph;
struct RenderFrameData;

constexpr uint32_t kMaxLocalShadowLayers = 32;

struct LocalShadowConfig {
    bool enabled = true;
    uint32_t resolution = 1024;
    uint32_t max_layers = kMaxLocalShadowLayers;
    float near_plane = 0.05f;
    float default_bias = 0.0015f;
    LayerMask caster_layer_mask = kAllLayers;
};

class LocalShadowMap {
public:
    LocalShadowMap() = default;
    ~LocalShadowMap();

    bool Initialize(IRHIDevice* device, IRenderer* renderer,
                    const std::string& depth_vertex_shader,
                    const LocalShadowConfig& config = {},
                    uint32_t frames_in_flight = 3);
    void Cleanup();

    void Update(const RenderFrameData& frame_data, uint32_t frame_index = 0);
    bool Render(IRHICommandBuffer* command_buffer,
                const RenderFrameData& frame_data);
    bool AddRenderGraphPasses(RenderGraph& graph,
                              const RenderFrameData& frame_data);
    void ApplyToMaterial(MaterialParameters* material) const;

    TextureHandle GetTextureHandle() const { return texture_handle_; }
    BufferHandle GetDataBufferHandle() const {
        return current_data_buffer_handle_;
    }
    uint32_t GetRenderedLayerCount() const { return rendered_layer_count_; }

    LocalShadowConfig& GetConfig() { return config_; }
    const LocalShadowConfig& GetConfig() const { return config_; }

private:
    struct alignas(16) GPUData {
        glm::mat4 light_view_proj[kMaxLocalShadowLayers];
        glm::vec4 shadow_params[kMaxLocalShadowLayers];
        glm::ivec4 options = glm::ivec4(0);
    };

    bool AddShadowView(const glm::mat4& light_view_proj,
                       float far_plane, float bias);

    IRHIDevice* device_ = nullptr;
    IRenderer* renderer_ = nullptr;
    LocalShadowConfig config_;
    std::unique_ptr<IRHITexture> depth_texture_;
    std::unique_ptr<IRHISampler> depth_sampler_;
    ShaderHandle depth_shader_ = INVALID_SHADER;
    PipelineHandle depth_pipeline_ = INVALID_PIPELINE;
    TextureHandle texture_handle_ = INVALID_TEXTURE;
    std::vector<BufferHandle> data_buffer_handles_;
    BufferHandle current_data_buffer_handle_ = INVALID_BUFFER;
    GPUData gpu_data_;
    uint32_t rendered_layer_count_ = 0;
};

}  // namespace leisure
