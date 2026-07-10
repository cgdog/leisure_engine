#pragma once

#include "leisure/rhi/rhi_environment.h"

#include <cstdint>
#include <string>

namespace leisure {

bool BakeEnvironmentIBLWithMetal(IRHIDevice* device,
                                 const std::string& engine_shader_directory,
                                 const float* hdr_data,
                                 int hdr_width,
                                 int hdr_height,
                                 uint32_t env_cube_size,
                                 RHIEnvironmentIBLBakeResult* out_result);

}  // namespace leisure
