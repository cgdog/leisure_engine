#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/render/handles.h"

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

constexpr uint32_t kMaxShadowCascades = 4;

struct CascadedShadowConfig {
    bool enabled = true;
    bool visualize_cascades = false;
    uint32_t resolution = 2048;
    uint32_t cascade_count = 4;
    float max_distance = 60.0f;
    float split_lambda = 0.75f;
    float depth_padding = 20.0f;
    float bias = 0.0012f;
    float normal_bias = 0.0025f;
};

class CascadedShadowMap {
public:
    CascadedShadowMap() = default;
    ~CascadedShadowMap();

    bool Initialize(IRHIDevice* device, IRenderer* renderer,
                    const std::string& depth_vertex_shader,
                    const CascadedShadowConfig& config = {},
                    uint32_t frames_in_flight = 3,
                    const std::string& instanced_depth_vertex_shader = {});
    void Cleanup();

    void Update(const Mat4& view_matrix,
                float vertical_fov_radians,
                float aspect_ratio,
                float near_plane,
                float far_plane,
                const Vec3& light_direction,
                uint32_t frame_index = 0);
    bool Render(IRHICommandBuffer* command_buffer,
                const RenderFrameData& frame_data);
    bool AddRenderGraphPasses(
        RenderGraph& graph, const RenderFrameData& frame_data);
    void ApplyToMaterial(Material* material) const;
    void ApplyToMaterial(MaterialParameters* material) const;

    CascadedShadowConfig& GetConfig() { return config_; }
    const CascadedShadowConfig& GetConfig() const { return config_; }
    const std::array<float, kMaxShadowCascades>& GetCascadeSplits() const {
        return cascade_splits_;
    }
    TextureHandle GetTextureHandle() const { return texture_handle_; }
    BufferHandle GetDataBufferHandle() const { return current_data_buffer_handle_; }

private:
    struct alignas(16) GPUData {
        Mat4 light_view_proj[kMaxShadowCascades];
        Mat4 view_matrix = Mat4(1.0f);
        Vec4 cascade_splits = Vec4(0.0f);
        Vec4 shadow_params = Vec4(0.0f);
        IVec4 shadow_options = IVec4(0);
    };

    IRHIDevice* device_ = nullptr;
    IRenderer* renderer_ = nullptr;
    CascadedShadowConfig config_;
    std::unique_ptr<IRHITexture> depth_texture_;
    std::unique_ptr<IRHISampler> depth_sampler_;
    ShaderHandle depth_shader_ = INVALID_SHADER;
    ShaderHandle instanced_depth_shader_ = INVALID_SHADER;
    PipelineHandle depth_pipeline_ = INVALID_PIPELINE;
    PipelineHandle instanced_depth_pipeline_ = INVALID_PIPELINE;
    TextureHandle texture_handle_ = INVALID_TEXTURE;
    std::vector<BufferHandle> data_buffer_handles_;
    BufferHandle current_data_buffer_handle_ = INVALID_BUFFER;
    std::array<Mat4, kMaxShadowCascades> light_view_proj_{};
    std::array<float, kMaxShadowCascades> cascade_splits_{};
    GPUData gpu_data_;
    bool depth_layers_initialized_ = false;
};

}  // namespace leisure
