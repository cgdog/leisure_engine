#pragma once

#include <string>
#include <string_view>

#include "leisure/math/math.h"
#include "leisure/render/render_texture.h"

namespace leisure::render_detail {

inline Vec4 TextureSamplingRegionToUvTransform(
    const TextureSamplingRegion& region) {
    return Vec4(
        region.u_offset, region.v_offset, region.u_scale, region.v_scale);
}

inline Vec4 IdentityTextureSamplingUvTransform() {
    return Vec4(0.0f, 0.0f, 1.0f, 1.0f);
}

inline std::string TextureSamplingUvTransformParameterName(
    std::string_view texture_binding_name) {
    std::string parameter_name(texture_binding_name);
    parameter_name += "UvTransform";
    return parameter_name;
}

}  // namespace leisure::render_detail
