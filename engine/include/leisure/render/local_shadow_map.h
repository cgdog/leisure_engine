#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/core/layer.h"
#include "leisure/render/handles.h"
#include "leisure/render/renderer.h"

namespace leisure {

class IRHICommandBuffer;
class IRHIDevice;
class IRHISampler;
class IRHITexture;
class IRenderer;
class Material;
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
    void ApplyToMaterial(Material* material) const;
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
        Mat4 light_view_proj[kMaxLocalShadowLayers];
        Vec4 shadow_params[kMaxLocalShadowLayers];
        IVec4 options = IVec4(0);
    };

    bool AddShadowView(const Mat4& light_view_proj,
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
    std::vector<DrawCall> graph_shadow_draws_;
    std::vector<DrawCall> graph_empty_draws_;
};

}  // namespace leisure
