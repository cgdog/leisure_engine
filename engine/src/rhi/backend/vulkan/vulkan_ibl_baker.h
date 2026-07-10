#pragma once

#include "leisure/rhi/rhi_texture.h"

#include <cstdint>
#include <memory>
#include <string>

namespace leisure {

class IRHIDevice;

struct VulkanIBLBakeResult {
    std::unique_ptr<IRHITexture> skybox_texture;
    std::unique_ptr<IRHISampler> skybox_sampler;
    uint32_t skybox_size = 0;

    std::unique_ptr<IRHITexture> irradiance_texture;
    std::unique_ptr<IRHISampler> irradiance_sampler;
    uint32_t irradiance_size = 0;

    std::unique_ptr<IRHITexture> prefiltered_texture;
    std::unique_ptr<IRHISampler> prefiltered_sampler;
    uint32_t prefiltered_size = 0;
    uint32_t prefiltered_mip_levels = 0;

    std::unique_ptr<IRHITexture> brdf_lut_texture;
    std::unique_ptr<IRHISampler> brdf_lut_sampler;
    uint32_t brdf_lut_size = 0;
};

bool BakeEnvironmentIBLWithVulkan(IRHIDevice* device,
                                  const std::string& engine_shader_directory,
                                  const float* hdr_data,
                                  int hdr_width,
                                  int hdr_height,
                                  uint32_t env_cube_size,
                                  VulkanIBLBakeResult* out_result);

} // namespace leisure
