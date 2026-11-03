#pragma once

#include "leisure/math/math.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace leisure {

/** Color interpretation of the trained SH values. */
enum class GaussianColorMode : uint32_t {
  EngineLinear,    ///< Decode evaluated sRGB before blending into linear HDR.
  ReferenceEncoded ///< Blend trained values, then decode the composite back to HDR.
};

/** Strict GraphDeco PLY import contract. Settings participate in cache
 * identity. */
struct GaussianImportSettings {
  Mat3 source_to_engine_basis =
      Mat3(1.0f);                ///< Orthogonal basis; reflections allowed.
  float unit_scale = 1.0f;       ///< Positive source-to-engine scale.
  Vec3 translation = Vec3(0.0f); ///< Engine-space offset after conversion.
  uint32_t max_gaussians =
      4'000'000; ///< Reject larger declarations before allocation.
  uint64_t max_decoded_bytes = 1ull
                               << 30; ///< CPU decoded geometry plus SH budget.
  float max_scale = 10000.0f;         ///< Maximum imported standard deviation.
};

/** Immutable 48-byte GPU geometry layout, in engine-local coordinates. */
struct GaussianGeometry {
  Vec4 center_opacity; ///< Center xyz and sigmoid opacity.
  Vec4 covariance0;    ///< Covariance xx, xy, xz, yy.
  Vec4 covariance1;    ///< Covariance yz, zz and two reserved zeros.
};
static_assert(sizeof(GaussianGeometry) == 48);

/** Prepared CPU asset. SH is tightly packed [point][basis][RGB], padded to
 * float4. */
struct GaussianAssetData {
  std::vector<GaussianGeometry> geometry; ///< Decoded geometry.
  std::vector<float> sh;  ///< SH coefficients in source direction basis.
  uint32_t sh_degree = 0; ///< Supported range 0 through 3.
  uint32_t sh_stride = 4; ///< Float count per point (4, 12, 28, 48).
  Mat3 source_to_engine_basis =
      Mat3(1);               ///< Direction conversion retained for SH.
  Vec3 bounds_min = Vec3(0); ///< Conservative six-sigma local bounds.
  Vec3 bounds_max = Vec3(0); ///< Conservative six-sigma local bounds.
};

/** Explicit import result. Failure never publishes partially decoded data. */
struct GaussianLoadResult {
  GaussianAssetData data; ///< Prepared data on success.
  std::string error; ///< Resource, vertex and property diagnostic on failure.
  explicit operator bool() const { return error.empty(); }
};

/** Loads uncompressed ASCII or binary-little-endian GraphDeco PLY without RHI
 * use. */
GaussianLoadResult LoadGaussianPly(const std::filesystem::path &path,
                                   const GaussianImportSettings &settings = {});
/** Stable exact settings identity used by the render asset cache. */
std::string GaussianImportKey(const GaussianImportSettings &settings);

} // namespace leisure
