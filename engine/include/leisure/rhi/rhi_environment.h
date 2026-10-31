#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "leisure/rhi/rhi_texture.h"

namespace leisure {

class IRHIDevice;

/** GPU textures and samplers produced by environment-map IBL baking. */
struct RHIEnvironmentIBLBakeResult {
    /** Environment cube map, sampler, and face size. */
    std::unique_ptr<IRHITexture> skybox_texture;
    std::unique_ptr<IRHISampler> skybox_sampler;
    uint32_t skybox_size = 0;

    /** Diffuse irradiance cube map, sampler, and face size. */
    std::unique_ptr<IRHITexture> irradiance_texture;
    std::unique_ptr<IRHISampler> irradiance_sampler;
    uint32_t irradiance_size = 0;

    /** Prefiltered specular cube map, sampler, size, and mip count. */
    std::unique_ptr<IRHITexture> prefiltered_texture;
    std::unique_ptr<IRHISampler> prefiltered_sampler;
    uint32_t prefiltered_size = 0;
    uint32_t prefiltered_mip_levels = 0;

    /** Split-sum BRDF lookup texture, sampler, and size. */
    std::unique_ptr<IRHITexture> brdf_lut_texture;
    std::unique_ptr<IRHISampler> brdf_lut_sampler;
    uint32_t brdf_lut_size = 0;
};

/**
 * Uploads an HDR equirectangular image and bakes all IBL textures.
 *
 * @param device Device that owns the generated textures.
 * @param engine_shader_directory UTF-8 physical engine shader directory
 * resolved by the resource layer before entering the backend.
 * @param hdr_data Decoded floating-point RGBA source pixels.
 * @param hdr_width Source width in pixels.
 * @param hdr_height Source height in pixels.
 * @param env_cube_size Requested environment cube face size.
 * @param out_result Receives all generated textures and samplers.
 */
bool BakeEnvironmentIBL(IRHIDevice* device,
                        const std::string& engine_shader_directory,
                        const float* hdr_data,
                        int hdr_width,
                        int hdr_height,
                        uint32_t env_cube_size,
                        RHIEnvironmentIBLBakeResult* out_result);

} // namespace leisure
