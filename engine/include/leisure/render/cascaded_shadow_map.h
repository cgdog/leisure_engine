#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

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
                    uint32_t frames_in_flight = 3);
    void Cleanup();

    void Update(const glm::mat4& view_matrix,
                float vertical_fov_radians,
                float aspect_ratio,
                float near_plane,
                float far_plane,
                const glm::vec3& light_direction,
                uint32_t frame_index = 0);
    bool Render(IRHICommandBuffer* command_buffer,
                const RenderFrameData& frame_data);
    bool AddRenderGraphPasses(
        RenderGraph& graph, const RenderFrameData& frame_data);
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
        glm::mat4 light_view_proj[kMaxShadowCascades];
        glm::mat4 view_matrix = glm::mat4(1.0f);
        glm::vec4 cascade_splits = glm::vec4(0.0f);
        glm::vec4 shadow_params = glm::vec4(0.0f);
        glm::ivec4 shadow_options = glm::ivec4(0);
    };

    IRHIDevice* device_ = nullptr;
    IRenderer* renderer_ = nullptr;
    CascadedShadowConfig config_;
    std::unique_ptr<IRHITexture> depth_texture_;
    std::unique_ptr<IRHISampler> depth_sampler_;
    ShaderHandle depth_shader_ = INVALID_SHADER;
    PipelineHandle depth_pipeline_ = INVALID_PIPELINE;
    TextureHandle texture_handle_ = INVALID_TEXTURE;
    std::vector<BufferHandle> data_buffer_handles_;
    BufferHandle current_data_buffer_handle_ = INVALID_BUFFER;
    std::array<glm::mat4, kMaxShadowCascades> light_view_proj_{};
    std::array<float, kMaxShadowCascades> cascade_splits_{};
    GPUData gpu_data_;
    bool depth_layers_initialized_ = false;
};

}  // namespace leisure
