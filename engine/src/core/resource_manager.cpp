#include "leisure/core/resource_manager.h"
#include "leisure/core/texture_mip_chain.h"
#include "core/linear_image_rgba.h"
#include "core/model_importer_registry.h"
#include "core/utf8_path.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_environment.h"
#include "leisure/rhi/rhi_factory.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>

#include <leisure/core/logger.h>
#include <leisure/math/math.h>

// stb_image from tinygltf bundle
#define STB_IMAGE_IMPLEMENTATION
#ifdef _WIN32
#define STBI_WINDOWS_UTF8
#endif
#include "stb_image.h"

// tinygltf
#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_NO_INCLUDE_STB_IMAGE
#include "tiny_gltf.h"
#include <ufbx.h>

#include <ktx.h>
#include <tinyexr.h>

namespace leisure {

std::string_view ToString(PrimitiveMeshType type) {
  switch (type) {
  case PrimitiveMeshType::Cube:
    return "cube";
  case PrimitiveMeshType::Sphere:
    return "sphere";
  case PrimitiveMeshType::Icosphere:
    return "icosphere";
  case PrimitiveMeshType::Capsule:
    return "capsule";
  case PrimitiveMeshType::Quad:
    return "quad";
  case PrimitiveMeshType::Cylinder:
    return "cylinder";
  case PrimitiveMeshType::Cone:
    return "cone";
  }
  return "unknown";
}

std::optional<PrimitiveMeshType> ParsePrimitiveMeshType(std::string_view name) {
  if (name == "cube")
    return PrimitiveMeshType::Cube;
  if (name == "sphere")
    return PrimitiveMeshType::Sphere;
  if (name == "icosphere")
    return PrimitiveMeshType::Icosphere;
  if (name == "capsule")
    return PrimitiveMeshType::Capsule;
  if (name == "quad")
    return PrimitiveMeshType::Quad;
  if (name == "cylinder")
    return PrimitiveMeshType::Cylinder;
  if (name == "cone")
    return PrimitiveMeshType::Cone;
  return std::nullopt;
}
namespace {

constexpr float kDefaultTextureAnisotropy = 8.0f;

RHITextureDataDesc DescribeRgba8TextureMipChain(
    const std::vector<TextureMipLevelRGBA8> &levels, RHIFormat format) {
  RHITextureDataDesc desc;
  if (levels.empty()) {
    return desc;
  }
  desc.width = levels.front().width;
  desc.height = levels.front().height;
  desc.layers = 1;
  desc.mip_levels = static_cast<uint32_t>(levels.size());
  desc.format = format;
  desc.usage = RHITextureUsage::Sampled;
  desc.subresources.reserve(levels.size());
  for (uint32_t mip = 0; mip < desc.mip_levels; ++mip) {
    const TextureMipLevelRGBA8 &level = levels[mip];
    desc.subresources.push_back({
        .data = level.pixels.data(),
        .data_size = level.pixels.size(),
        .width = level.width,
        .height = level.height,
        .depth = 1,
        .mip_level = mip,
        .array_layer = 0,
    });
  }
  return desc;
}

std::unique_ptr<IRHITexture> CreateRgba8TextureFromMipChain(
    IRHIDevice *device, const std::vector<TextureMipLevelRGBA8> &levels,
    RHIFormat format,
    uint32_t *out_mip_levels) {
  if (out_mip_levels) {
    *out_mip_levels = 0;
  }
  if (levels.empty()) {
    return nullptr;
  }

  RHITextureDataDesc desc =
      DescribeRgba8TextureMipChain(levels, format);
  std::unique_ptr<IRHITexture> texture = CreateRHITexture(device, desc);
  if (texture && out_mip_levels) {
    *out_mip_levels = desc.mip_levels;
  }
  return texture;
}

std::unique_ptr<IRHITexture> CreateRgba8TextureWithMipChain(
    IRHIDevice *device, const uint8_t *pixels, size_t data_size,
    uint32_t width, uint32_t height, RHIFormat format,
    TextureMipSemantic semantic,
    uint32_t *out_mip_levels) {
  const std::vector<TextureMipLevelRGBA8> levels = BuildTextureMipChainRGBA8(
      pixels, data_size, width, height, semantic);
  return CreateRgba8TextureFromMipChain(device, levels, format,
                                        out_mip_levels);
}

std::string LowercaseExtension(const std::string &path) {
  const std::filesystem::path fs_path = PathFromUtf8(path);
  std::string extension = PathToUtf8(fs_path.extension());
  std::transform(
      extension.begin(), extension.end(), extension.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension;
}

std::string AppendResourcePathDiagnostics(const std::string &message,
                                          const ResourceLocation &location) {
  return message + " (" + ResourceLocator::Describe(location) + ")";
}

void ExpandBounds(ResourceBounds *bounds, const Vec3 &point) {
  if (!bounds) {
    return;
  }
  if (!bounds->valid) {
    bounds->min = point;
    bounds->max = point;
    bounds->valid = true;
    return;
  }
  bounds->min = Min(bounds->min, point);
  bounds->max = Max(bounds->max, point);
}

std::array<Vec3, 8> BoundsCorners(const ResourceBounds &bounds) {
  return {
      Vec3(bounds.min.x, bounds.min.y, bounds.min.z),
      Vec3(bounds.max.x, bounds.min.y, bounds.min.z),
      Vec3(bounds.min.x, bounds.max.y, bounds.min.z),
      Vec3(bounds.max.x, bounds.max.y, bounds.min.z),
      Vec3(bounds.min.x, bounds.min.y, bounds.max.z),
      Vec3(bounds.max.x, bounds.min.y, bounds.max.z),
      Vec3(bounds.min.x, bounds.max.y, bounds.max.z),
      Vec3(bounds.max.x, bounds.max.y, bounds.max.z),
  };
}

void MergeTransformedBounds(ResourceBounds *bounds,
                            const ResourceBounds &source,
                            const Mat4 &transform) {
  if (!bounds || !source.valid) {
    return;
  }
  for (const Vec3 &corner : BoundsCorners(source)) {
    ExpandBounds(bounds, Vec3(transform * Vec4(corner, 1.0f)));
  }
}

Mat4 UFBXMatrixToMat4(const ufbx_matrix &matrix) {
  Mat4 result(1.0f);
  result[0] =
      Vec4(static_cast<float>(matrix.m00), static_cast<float>(matrix.m10),
           static_cast<float>(matrix.m20), 0.0f);
  result[1] =
      Vec4(static_cast<float>(matrix.m01), static_cast<float>(matrix.m11),
           static_cast<float>(matrix.m21), 0.0f);
  result[2] =
      Vec4(static_cast<float>(matrix.m02), static_cast<float>(matrix.m12),
           static_cast<float>(matrix.m22), 0.0f);
  result[3] =
      Vec4(static_cast<float>(matrix.m03), static_cast<float>(matrix.m13),
           static_cast<float>(matrix.m23), 1.0f);
  return result;
}

bool LoadFloatImageRGBA(const std::string &path, std::vector<float> *out_pixels,
                        int *out_width, int *out_height) {
  if (!out_pixels || !out_width || !out_height) {
    return false;
  }

  const std::string extension = LowercaseExtension(path);
  if (extension == ".exr") {
    float *exr_pixels = nullptr;
    const char *exr_error = nullptr;
    int width = 0;
    int height = 0;
    const int result =
        LoadEXR(&exr_pixels, &width, &height, path.c_str(), &exr_error);
    if (result != TINYEXR_SUCCESS || !exr_pixels) {
      LOG_ERROR("Failed to load EXR: {} - {}", path,
                exr_error ? exr_error : "unknown error");
      if (exr_error) {
        FreeEXRErrorMessage(exr_error);
      }
      return false;
    }

    out_pixels->assign(exr_pixels,
                       exr_pixels + static_cast<size_t>(width) * height * 4);
    std::free(exr_pixels);
    *out_width = width;
    *out_height = height;
    return true;
  }

  int channels = 0;
  // Avoid applying the same transfer with a power operation to each channel.
  // Check the encoded format so a mislabeled Radiance image keeps its range.
  if (extension != ".hdr" && !stbi_is_hdr(path.c_str())) {
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> ldr_pixels(
        stbi_load(path.c_str(), out_width, out_height, &channels, 4),
        &stbi_image_free);
    if (!ldr_pixels) {
      LOG_ERROR("Failed to load HDR image: {} - {}", path, stbi_failure_reason());
      return false;
    }
    const auto count = static_cast<size_t>(*out_width) * *out_height * 4;
    *out_pixels = detail::LinearizeLdrImageRgba({ldr_pixels.get(), count});
    return true;
  }
  float *hdr_pixels =
      stbi_loadf(path.c_str(), out_width, out_height, &channels, 4);
  if (!hdr_pixels) {
    LOG_ERROR("Failed to load HDR image: {} - {}", path, stbi_failure_reason());
    return false;
  }

  out_pixels->assign(hdr_pixels, hdr_pixels + static_cast<size_t>(*out_width) *
                                                  *out_height * 4);
  stbi_image_free(hdr_pixels);
  return true;
}

// KTX2 stores texture format identifiers using VkFormat numbers.
// Keep those file-format values explicit instead of coupling
// RHIFormat's public enum values to Vulkan.
constexpr uint32_t kVkFormatR8Unorm = 9;
constexpr uint32_t kVkFormatR8G8B8A8Unorm = 37;
constexpr uint32_t kVkFormatR8G8B8A8Srgb = 43;
constexpr uint32_t kVkFormatB8G8R8A8Unorm = 44;
constexpr uint32_t kVkFormatB8G8R8A8Srgb = 50;
constexpr uint32_t kVkFormatR16G16Sfloat = 83;
constexpr uint32_t kVkFormatR16G16B16A16Sfloat = 97;
constexpr uint32_t kVkFormatR32G32B32A32Sfloat = 109;
constexpr uint32_t kVkFormatBc1RgbUnormBlock = 131;
constexpr uint32_t kVkFormatBc1RgbSrgbBlock = 132;
constexpr uint32_t kVkFormatBc1RgbaUnormBlock = 133;
constexpr uint32_t kVkFormatBc1RgbaSrgbBlock = 134;
constexpr uint32_t kVkFormatBc2UnormBlock = 135;
constexpr uint32_t kVkFormatBc2SrgbBlock = 136;
constexpr uint32_t kVkFormatBc3UnormBlock = 137;
constexpr uint32_t kVkFormatBc3SrgbBlock = 138;
constexpr uint32_t kVkFormatBc4UnormBlock = 139;
constexpr uint32_t kVkFormatBc5UnormBlock = 141;
constexpr uint32_t kVkFormatBc6hUfloatBlock = 143;
constexpr uint32_t kVkFormatBc6hSfloatBlock = 144;
constexpr uint32_t kVkFormatBc7UnormBlock = 145;
constexpr uint32_t kVkFormatBc7SrgbBlock = 146;
constexpr uint32_t kVkFormatEtc2R8G8B8UnormBlock = 147;
constexpr uint32_t kVkFormatEtc2R8G8B8SrgbBlock = 148;
constexpr uint32_t kVkFormatEtc2R8G8B8A8UnormBlock = 151;
constexpr uint32_t kVkFormatEtc2R8G8B8A8SrgbBlock = 152;
constexpr uint32_t kVkFormatAstc4x4UnormBlock = 157;
constexpr uint32_t kVkFormatAstc4x4SrgbBlock = 158;

bool TryVkUncompressedTextureFormat(uint32_t vk_format, RHIFormat *out) {
  switch (vk_format) {
  case kVkFormatR8Unorm:
    *out = RHIFormat::R8_UNORM;
    return true;
  case kVkFormatR8G8B8A8Unorm:
    *out = RHIFormat::R8G8B8A8_UNORM;
    return true;
  case kVkFormatR8G8B8A8Srgb:
    *out = RHIFormat::R8G8B8A8_SRGB;
    return true;
  case kVkFormatB8G8R8A8Unorm:
    *out = RHIFormat::B8G8R8A8_UNORM;
    return true;
  case kVkFormatB8G8R8A8Srgb:
    *out = RHIFormat::B8G8R8A8_SRGB;
    return true;
  case kVkFormatR16G16B16A16Sfloat:
    *out = RHIFormat::R16G16B16A16_SFLOAT;
    return true;
  case kVkFormatR16G16Sfloat:
    *out = RHIFormat::R16G16_SFLOAT;
    return true;
  case kVkFormatR32G32B32A32Sfloat:
    *out = RHIFormat::R32G32B32A32_SFLOAT;
    return true;
  default:
    return false;
  }
}

bool TryVkBcTextureFormat(uint32_t vk_format, RHIFormat *out) {
  switch (vk_format) {
  case kVkFormatBc1RgbUnormBlock:
    *out = RHIFormat::BC1_RGB_UNORM_BLOCK;
    return true;
  case kVkFormatBc1RgbSrgbBlock:
    *out = RHIFormat::BC1_RGB_SRGB_BLOCK;
    return true;
  case kVkFormatBc1RgbaUnormBlock:
    *out = RHIFormat::BC1_RGBA_UNORM_BLOCK;
    return true;
  case kVkFormatBc1RgbaSrgbBlock:
    *out = RHIFormat::BC1_RGBA_SRGB_BLOCK;
    return true;
  case kVkFormatBc2UnormBlock:
    *out = RHIFormat::BC2_UNORM_BLOCK;
    return true;
  case kVkFormatBc2SrgbBlock:
    *out = RHIFormat::BC2_SRGB_BLOCK;
    return true;
  case kVkFormatBc3UnormBlock:
    *out = RHIFormat::BC3_UNORM_BLOCK;
    return true;
  case kVkFormatBc3SrgbBlock:
    *out = RHIFormat::BC3_SRGB_BLOCK;
    return true;
  case kVkFormatBc4UnormBlock:
    *out = RHIFormat::BC4_UNORM_BLOCK;
    return true;
  case kVkFormatBc5UnormBlock:
    *out = RHIFormat::BC5_UNORM_BLOCK;
    return true;
  case kVkFormatBc6hUfloatBlock:
    *out = RHIFormat::BC6H_UFLOAT_BLOCK;
    return true;
  case kVkFormatBc6hSfloatBlock:
    *out = RHIFormat::BC6H_SFLOAT_BLOCK;
    return true;
  case kVkFormatBc7UnormBlock:
    *out = RHIFormat::BC7_UNORM_BLOCK;
    return true;
  case kVkFormatBc7SrgbBlock:
    *out = RHIFormat::BC7_SRGB_BLOCK;
    return true;
  default:
    return false;
  }
}

bool TryVkEtc2TextureFormat(uint32_t vk_format, RHIFormat *out) {
  switch (vk_format) {
  case kVkFormatEtc2R8G8B8UnormBlock:
    *out = RHIFormat::ETC2_R8G8B8_UNORM_BLOCK;
    return true;
  case kVkFormatEtc2R8G8B8SrgbBlock:
    *out = RHIFormat::ETC2_R8G8B8_SRGB_BLOCK;
    return true;
  case kVkFormatEtc2R8G8B8A8UnormBlock:
    *out = RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK;
    return true;
  case kVkFormatEtc2R8G8B8A8SrgbBlock:
    *out = RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK;
    return true;
  default:
    return false;
  }
}

bool TryVkAstcTextureFormat(uint32_t vk_format, RHIFormat *out) {
  switch (vk_format) {
  case kVkFormatAstc4x4UnormBlock:
    *out = RHIFormat::ASTC_4x4_UNORM_BLOCK;
    return true;
  case kVkFormatAstc4x4SrgbBlock:
    *out = RHIFormat::ASTC_4x4_SRGB_BLOCK;
    return true;
  default:
    return false;
  }
}

bool TextureFormatFromVkFormat(uint32_t vk_format, RHIFormat *out) {
  if (!out) {
    return false;
  }
  return TryVkUncompressedTextureFormat(vk_format, out) ||
         TryVkBcTextureFormat(vk_format, out) ||
         TryVkEtc2TextureFormat(vk_format, out) ||
         TryVkAstcTextureFormat(vk_format, out);
}

bool LinearEquivalentTextureFormat(RHIFormat format,
                                   RHIFormat *out) {
  if (!out) {
    return false;
  }
  switch (format) {
  case RHIFormat::R8G8B8A8_SRGB:
    *out = RHIFormat::R8G8B8A8_UNORM;
    return true;
  case RHIFormat::B8G8R8A8_SRGB:
    *out = RHIFormat::B8G8R8A8_UNORM;
    return true;
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
    *out = RHIFormat::BC1_RGB_UNORM_BLOCK;
    return true;
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
    *out = RHIFormat::BC1_RGBA_UNORM_BLOCK;
    return true;
  case RHIFormat::BC2_SRGB_BLOCK:
    *out = RHIFormat::BC2_UNORM_BLOCK;
    return true;
  case RHIFormat::BC3_SRGB_BLOCK:
    *out = RHIFormat::BC3_UNORM_BLOCK;
    return true;
  case RHIFormat::BC7_SRGB_BLOCK:
    *out = RHIFormat::BC7_UNORM_BLOCK;
    return true;
  case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
    *out = RHIFormat::ETC2_R8G8B8_UNORM_BLOCK;
    return true;
  case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
    *out = RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK;
    return true;
  case RHIFormat::ASTC_4x4_SRGB_BLOCK:
    *out = RHIFormat::ASTC_4x4_UNORM_BLOCK;
    return true;
  default:
    return false;
  }
}

bool SupportsKTX2TranscodeOutput(const IRHIDevice *device,
                                 RHIFormat linear,
                                 RHIFormat srgb) {
  if (!device) {
    return false;
  }
  return ResourceManager::ChooseKTX2UploadFormat(device, linear).supported &&
         ResourceManager::ChooseKTX2UploadFormat(device, srgb).supported;
}

constexpr RHITextureFormatFeatureFlags RequiredTextureUploadFeatures() {
  return TextureFormatFeature(RHITextureFormatFeature::Sampled) |
         TextureFormatFeature(RHITextureFormatFeature::TransferDst);
}

std::string DescribeTextureFormatFeatureState(const IRHIDevice *device,
                                              RHIFormat format) {
  const RHITextureFormatFeatureFlags features =
      device ? device->GetTextureFormatFeatures(format) : 0u;
  return std::string(RHIFormatName(format)) + "=" +
         RHITextureFormatFeatureFlagsToString(features);
}

std::string DescribeTextureUploadFormatChoice(
    const IRHIDevice *device,
    const ResourceManager::TextureUploadFormatChoice &choice) {
  return "requested format " +
         std::string(RHIFormatName(choice.requested_format)) +
         ", selected format " + RHIFormatName(choice.selected_format) +
         ", required features " +
         RHITextureFormatFeatureFlagsToString(RequiredTextureUploadFeatures()) +
         ", selected features " +
         RHITextureFormatFeatureFlagsToString(
             device ? device->GetTextureFormatFeatures(choice.selected_format)
                    : 0u);
}

std::string DescribeRGBA32KTXFallbackFeatureState(const IRHIDevice *device) {
  return "required features " +
         RHITextureFormatFeatureFlagsToString(RequiredTextureUploadFeatures()) +
         ", " +
         DescribeTextureFormatFeatureState(device,
                                           RHIFormat::R8G8B8A8_UNORM) +
         ", " +
         DescribeTextureFormatFeatureState(device,
                                           RHIFormat::R8G8B8A8_SRGB);
}

ktx_transcode_fmt_e
ToKTXTranscodeFormat(ResourceManager::KTX2TranscodeTarget target) {
  switch (target) {
  case ResourceManager::KTX2TranscodeTarget::ASTC_4x4_RGBA:
    return KTX_TTF_ASTC_4x4_RGBA;
  case ResourceManager::KTX2TranscodeTarget::ETC2_RGBA:
    return KTX_TTF_ETC2_RGBA;
  case ResourceManager::KTX2TranscodeTarget::BC7_RGBA:
    return KTX_TTF_BC7_RGBA;
  case ResourceManager::KTX2TranscodeTarget::BC3_RGBA:
    return KTX_TTF_BC3_RGBA;
  case ResourceManager::KTX2TranscodeTarget::RGBA32:
  default:
    return KTX_TTF_RGBA32;
  }
}

uint16_t Float32ToFloat16Bits(float value) {
  uint32_t bits = 0;
  static_assert(sizeof(bits) == sizeof(value));
  std::memcpy(&bits, &value, sizeof(bits));

  const uint32_t sign = (bits >> 16u) & 0x8000u;
  const uint32_t exponent = (bits >> 23u) & 0xffu;
  uint32_t mantissa = bits & 0x7fffffu;

  if (exponent == 0xffu) {
    return static_cast<uint16_t>(sign | (mantissa == 0u ? 0x7c00u : 0x7e00u));
  }

  int32_t half_exponent = static_cast<int32_t>(exponent) - 127 + 15;
  if (half_exponent >= 31) {
    return static_cast<uint16_t>(sign | 0x7c00u);
  }
  if (half_exponent <= 0) {
    if (half_exponent < -10) {
      return static_cast<uint16_t>(sign);
    }
    mantissa |= 0x800000u;
    const uint32_t shift = static_cast<uint32_t>(14 - half_exponent);
    uint32_t rounded = mantissa >> shift;
    if (((mantissa >> (shift - 1u)) & 1u) != 0u) {
      ++rounded;
    }
    return static_cast<uint16_t>(sign | rounded);
  }

  mantissa += 0x1000u;
  if ((mantissa & 0x800000u) != 0u) {
    mantissa = 0u;
    ++half_exponent;
    if (half_exponent >= 31) {
      return static_cast<uint16_t>(sign | 0x7c00u);
    }
  }

  return static_cast<uint16_t>(
      sign | (static_cast<uint32_t>(half_exponent) << 10u) | (mantissa >> 13u));
}

std::vector<uint16_t>
ConvertFloatRGBA32ToFloatRGBA16(const std::vector<float> &pixels) {
  std::vector<uint16_t> result;
  result.reserve(pixels.size());
  for (float value : pixels) {
    result.push_back(Float32ToFloat16Bits(value));
  }
  return result;
}

size_t ComponentSize(int component_type) {
  switch (component_type) {
  case TINYGLTF_COMPONENT_TYPE_BYTE:
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
    return sizeof(uint8_t);
  case TINYGLTF_COMPONENT_TYPE_SHORT:
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
    return sizeof(uint16_t);
  case TINYGLTF_COMPONENT_TYPE_INT:
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
  case TINYGLTF_COMPONENT_TYPE_FLOAT:
    return sizeof(uint32_t);
  case TINYGLTF_COMPONENT_TYPE_DOUBLE:
    return sizeof(double);
  default:
    return 0;
  }
}

const uint8_t *AccessorData(const tinygltf::Model &gltf,
                            const tinygltf::Accessor &accessor) {
  if (accessor.bufferView < 0 ||
      accessor.bufferView >= static_cast<int>(gltf.bufferViews.size())) {
    return nullptr;
  }
  const auto &buffer_view = gltf.bufferViews[accessor.bufferView];
  if (buffer_view.buffer < 0 ||
      buffer_view.buffer >= static_cast<int>(gltf.buffers.size())) {
    return nullptr;
  }
  const auto &buffer = gltf.buffers[buffer_view.buffer];
  if (accessor.byteOffset >
      std::numeric_limits<size_t>::max() - buffer_view.byteOffset) {
    return nullptr;
  }
  const size_t offset = buffer_view.byteOffset + accessor.byteOffset;
  const size_t component_size = ComponentSize(accessor.componentType);
  const int component_count = tinygltf::GetNumComponentsInType(accessor.type);
  if (component_size == 0 || component_count <= 0 ||
      offset > buffer.data.size()) {
    return nullptr;
  }

  const size_t element_size = component_size * component_count;
  const int byte_stride = accessor.ByteStride(buffer_view);
  const size_t stride =
      byte_stride > 0 ? static_cast<size_t>(byte_stride) : element_size;
  if (stride < element_size) {
    return nullptr;
  }

  // Validate the complete accessor range here. Import code can then use the
  // returned view without repeating fragile pointer arithmetic checks.
  size_t required_size = 0;
  if (accessor.count > 0) {
    if (accessor.count - 1 >
        (std::numeric_limits<size_t>::max() - element_size) / stride) {
      return nullptr;
    }
    required_size = (accessor.count - 1) * stride + element_size;
  }
  if (required_size > buffer.data.size() - offset ||
      accessor.byteOffset > buffer_view.byteLength ||
      required_size > buffer_view.byteLength - accessor.byteOffset) {
    return nullptr;
  }
  return buffer.data.data() + offset;
}

size_t AccessorStride(const tinygltf::Model &gltf,
                      const tinygltf::Accessor &accessor) {
  if (accessor.bufferView < 0 ||
      accessor.bufferView >= static_cast<int>(gltf.bufferViews.size())) {
    return 0;
  }
  const auto &buffer_view = gltf.bufferViews[accessor.bufferView];
  const int stride = accessor.ByteStride(buffer_view);
  if (stride > 0) {
    return static_cast<size_t>(stride);
  }
  return ComponentSize(accessor.componentType) *
         static_cast<size_t>(tinygltf::GetNumComponentsInType(accessor.type));
}

template <typename T> T ReadUnaligned(const uint8_t *data) {
  T value{};
  std::memcpy(&value, data, sizeof(T));
  return value;
}

float ReadFloatComponent(const uint8_t *data, int component_type,
                         bool normalized) {
  switch (component_type) {
  case TINYGLTF_COMPONENT_TYPE_FLOAT:
    return ReadUnaligned<float>(data);
  case TINYGLTF_COMPONENT_TYPE_DOUBLE:
    return static_cast<float>(ReadUnaligned<double>(data));
  case TINYGLTF_COMPONENT_TYPE_BYTE: {
    const int8_t value = ReadUnaligned<int8_t>(data);
    return normalized ? std::max(-1.0f, value / 127.0f)
                      : static_cast<float>(value);
  }
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: {
    const uint8_t value = *data;
    return normalized ? value / 255.0f : static_cast<float>(value);
  }
  case TINYGLTF_COMPONENT_TYPE_SHORT: {
    const int16_t value = ReadUnaligned<int16_t>(data);
    return normalized ? std::max(-1.0f, value / 32767.0f)
                      : static_cast<float>(value);
  }
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
    const uint16_t value = ReadUnaligned<uint16_t>(data);
    return normalized ? value / 65535.0f : static_cast<float>(value);
  }
  case TINYGLTF_COMPONENT_TYPE_INT:
    return static_cast<float>(ReadUnaligned<int32_t>(data));
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
    return static_cast<float>(ReadUnaligned<uint32_t>(data));
  default:
    return 0.0f;
  }
}

uint32_t ReadUnsignedComponent(const uint8_t *data, int component_type) {
  switch (component_type) {
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
    return *data;
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
    return ReadUnaligned<uint16_t>(data);
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
    return ReadUnaligned<uint32_t>(data);
  default:
    return 0;
  }
}

struct GltfAccessorView {
  const tinygltf::Accessor *accessor = nullptr;
  const uint8_t *data = nullptr;
  size_t stride = 0;

  explicit operator bool() const {
    return accessor != nullptr && data != nullptr && stride != 0;
  }

  bool HasType(int expected_type) const {
    return *this && accessor->type == expected_type;
  }

  float ReadFloat(size_t element, size_t component) const {
    return ReadFloatComponent(
        data + element * stride + component * ComponentSize(accessor->componentType),
        accessor->componentType, accessor->normalized);
  }

  uint32_t ReadUnsigned(size_t element, size_t component) const {
    return ReadUnsignedComponent(
        data + element * stride + component * ComponentSize(accessor->componentType),
        accessor->componentType);
  }
};

GltfAccessorView MakeAccessorView(const tinygltf::Model &gltf,
                                  int accessor_index) {
  if (accessor_index < 0 ||
      accessor_index >= static_cast<int>(gltf.accessors.size())) {
    return {};
  }
  const auto &accessor = gltf.accessors[accessor_index];
  return GltfAccessorView{&accessor, AccessorData(gltf, accessor),
                          AccessorStride(gltf, accessor)};
}

GltfAccessorView FindAttributeView(const tinygltf::Model &gltf,
                                   const tinygltf::Primitive &primitive,
                                   const char *semantic) {
  const auto attribute = primitive.attributes.find(semantic);
  return attribute == primitive.attributes.end()
             ? GltfAccessorView{}
             : MakeAccessorView(gltf, attribute->second);
}

bool ReadScalarAccessor(const tinygltf::Model &gltf,
                        const tinygltf::Accessor &accessor,
                        std::vector<float> *values) {
  if (!values || accessor.type != TINYGLTF_TYPE_SCALAR) {
    return false;
  }
  const uint8_t *data = AccessorData(gltf, accessor);
  const size_t stride = AccessorStride(gltf, accessor);
  if (!data || stride == 0) {
    return false;
  }
  values->resize(accessor.count);
  for (size_t i = 0; i < accessor.count; ++i) {
    (*values)[i] = ReadFloatComponent(data + i * stride, accessor.componentType,
                                      accessor.normalized);
  }
  return true;
}

bool ReadVectorAccessor(const tinygltf::Model &gltf,
                        const tinygltf::Accessor &accessor,
                        std::vector<Vec4> *values) {
  if (!values) {
    return false;
  }
  const int component_count = tinygltf::GetNumComponentsInType(accessor.type);
  if (component_count < 2 || component_count > 4) {
    return false;
  }
  const uint8_t *data = AccessorData(gltf, accessor);
  const size_t stride = AccessorStride(gltf, accessor);
  const size_t component_size = ComponentSize(accessor.componentType);
  if (!data || stride == 0 || component_size == 0) {
    return false;
  }
  values->resize(accessor.count, Vec4(0.0f));
  for (size_t i = 0; i < accessor.count; ++i) {
    for (int component = 0; component < component_count; ++component) {
      (*values)[i][component] =
          ReadFloatComponent(data + i * stride + component * component_size,
                             accessor.componentType, accessor.normalized);
    }
  }
  return true;
}

bool ReadMatrixAccessor(const tinygltf::Model &gltf,
                        const tinygltf::Accessor &accessor,
                        std::vector<Mat4> *values) {
  if (!values || accessor.type != TINYGLTF_TYPE_MAT4 ||
      accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT) {
    return false;
  }
  const uint8_t *data = AccessorData(gltf, accessor);
  const size_t stride = AccessorStride(gltf, accessor);
  if (!data || stride == 0) {
    return false;
  }
  values->resize(accessor.count, Mat4(1.0f));
  for (size_t i = 0; i < accessor.count; ++i) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) {
        (*values)[i][column][row] = ReadUnaligned<float>(
            data + i * stride + (column * 4 + row) * sizeof(float));
      }
    }
  }
  return true;
}

ModelNodeTransform ReadNodeTransform(const tinygltf::Node &node) {
  ModelNodeTransform transform;
  if (node.matrix.size() == 16) {
    transform.uses_matrix = true;
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) {
        transform.matrix[column][row] =
            static_cast<float>(node.matrix[column * 4 + row]);
      }
    }
    return transform;
  }
  if (node.translation.size() == 3) {
    transform.translation = Vec3(static_cast<float>(node.translation[0]),
                                 static_cast<float>(node.translation[1]),
                                 static_cast<float>(node.translation[2]));
  }
  if (node.rotation.size() == 4) {
    transform.rotation = Quat(static_cast<float>(node.rotation[3]),
                              static_cast<float>(node.rotation[0]),
                              static_cast<float>(node.rotation[1]),
                              static_cast<float>(node.rotation[2]));
  }
  if (node.scale.size() == 3) {
    transform.scale = Vec3(static_cast<float>(node.scale[0]),
                           static_cast<float>(node.scale[1]),
                           static_cast<float>(node.scale[2]));
  }
  return transform;
}

} // namespace

ResourceManager::ResourceManager(IRHIDevice *device,
                                 const ResourceLocator &locator)
    : device_(device), locator_(&locator) {

  // CPU-only staging managers intentionally have no RHI device. Their model
  // import path defers every texture and sampler publish to the owning live
  // manager, so creating a default sampler here would be both invalid and
  // misleading in diagnostics.
  if (device_) {
    RHISamplerDesc sampler_desc;
    sampler_desc.min_filter = RHISamplerFilter::Linear;
    sampler_desc.mag_filter = RHISamplerFilter::Linear;
    sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
    sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
    sampler_desc.max_anisotropy = 1.0f;
    default_sampler_ = CreateRHISampler(device_, sampler_desc);
  }

  LOG_INFO("ResourceManager initialized");
}

ResourceManager::~ResourceManager() {
  ClearCache();
  default_sampler_.reset();
  LOG_INFO("ResourceManager destroyed");
}

uint32_t ResourceManager::AllocateResourceGeneration() {
  const uint32_t generation = next_resource_generation_++;
  if (next_resource_generation_ == 0) {
    next_resource_generation_ = 1;
  }
  return generation == 0 ? AllocateResourceGeneration() : generation;
}

TextureResourceHandle
ResourceManager::StoreTextureResource(const std::string &cache_key,
                                      std::unique_ptr<Texture> texture) {
  if (!texture) {
    return {};
  }

  ResourceSlot<Texture> slot;
  slot.resource = std::move(texture);
  slot.generation = AllocateResourceGeneration();

  TextureResourceHandle handle;
  handle.id.index = static_cast<uint32_t>(texture_slots_.size());
  handle.id.generation = slot.generation;
  texture_slots_.push_back(std::move(slot));
  textures_[cache_key] = handle;
  return handle;
}

MeshResourceHandle
ResourceManager::StoreMeshResource(const std::string &cache_key,
                                   std::unique_ptr<Mesh> mesh) {
  if (!mesh) {
    return {};
  }

  ResourceSlot<Mesh> slot;
  slot.resource = std::move(mesh);
  slot.generation = AllocateResourceGeneration();

  MeshResourceHandle handle;
  handle.id.index = static_cast<uint32_t>(mesh_slots_.size());
  handle.id.generation = slot.generation;
  mesh_slots_.push_back(std::move(slot));
  meshes_[cache_key] = handle;
  return handle;
}

ModelResourceHandle
ResourceManager::StoreModelResource(const std::string &cache_key,
                                    std::unique_ptr<ModelResource> model) {
  if (!model) {
    return {};
  }

  ResourceSlot<ModelResource> slot;
  slot.resource = std::move(model);
  slot.generation = AllocateResourceGeneration();

  ModelResourceHandle handle;
  handle.id.index = static_cast<uint32_t>(model_slots_.size());
  handle.id.generation = slot.generation;
  model_slots_.push_back(std::move(slot));
  models_[cache_key] = handle;
  return handle;
}

EnvironmentMapResourceHandle ResourceManager::StoreEnvironmentMapResource(
    const std::string &cache_key, std::unique_ptr<EnvironmentMap> environment) {
  if (!environment) {
    return {};
  }

  ResourceSlot<EnvironmentMap> slot;
  slot.resource = std::move(environment);
  slot.generation = AllocateResourceGeneration();

  EnvironmentMapResourceHandle handle;
  handle.id.index = static_cast<uint32_t>(environment_map_slots_.size());
  handle.id.generation = slot.generation;
  environment_map_slots_.push_back(std::move(slot));
  environment_maps_[cache_key] = handle;
  return handle;
}

Texture *ResourceManager::GetTexture(TextureResourceHandle handle) {
  return const_cast<Texture *>(std::as_const(*this).GetTexture(handle));
}

const Texture *ResourceManager::GetTexture(TextureResourceHandle handle) const {
  if (!handle.IsValid() || handle.id.index >= texture_slots_.size()) {
    return nullptr;
  }
  const ResourceSlot<Texture> &slot = texture_slots_[handle.id.index];
  if (slot.generation != handle.id.generation) {
    return nullptr;
  }
  return slot.resource.get();
}

Mesh *ResourceManager::GetMesh(MeshResourceHandle handle) {
  return const_cast<Mesh *>(std::as_const(*this).GetMesh(handle));
}

const Mesh *ResourceManager::GetMesh(MeshResourceHandle handle) const {
  if (!handle.IsValid() || handle.id.index >= mesh_slots_.size()) {
    return nullptr;
  }
  const ResourceSlot<Mesh> &slot = mesh_slots_[handle.id.index];
  if (slot.generation != handle.id.generation) {
    return nullptr;
  }
  return slot.resource.get();
}

ModelResource *ResourceManager::GetModel(ModelResourceHandle handle) {
  return const_cast<ModelResource *>(std::as_const(*this).GetModel(handle));
}

const ModelResource *
ResourceManager::GetModel(ModelResourceHandle handle) const {
  if (!handle.IsValid() || handle.id.index >= model_slots_.size()) {
    return nullptr;
  }
  const ResourceSlot<ModelResource> &slot = model_slots_[handle.id.index];
  if (slot.generation != handle.id.generation) {
    return nullptr;
  }
  return slot.resource.get();
}

EnvironmentMap *
ResourceManager::GetEnvironmentMap(EnvironmentMapResourceHandle handle) {
  return const_cast<EnvironmentMap *>(
      std::as_const(*this).GetEnvironmentMap(handle));
}

const EnvironmentMap *
ResourceManager::GetEnvironmentMap(EnvironmentMapResourceHandle handle) const {
  if (!handle.IsValid() || handle.id.index >= environment_map_slots_.size()) {
    return nullptr;
  }
  const ResourceSlot<EnvironmentMap> &slot =
      environment_map_slots_[handle.id.index];
  if (slot.generation != handle.id.generation) {
    return nullptr;
  }
  return slot.resource.get();
}

TextureResourceHandle ResourceManager::LoadTexture(const std::string &path) {
  return LoadTexture(path, TextureMipSemantic::Srgb);
}

std::string
ResourceManager::BuildTextureCacheKey(const std::string &resolved_path,
                                      bool srgb) {
  return BuildTextureCacheKey(
      resolved_path, srgb ? TextureMipSemantic::Srgb
                          : TextureMipSemantic::Linear);
}

std::string ResourceManager::BuildTextureCacheKey(
    const std::string &resolved_path, TextureMipSemantic semantic) {
  switch (semantic) {
  case TextureMipSemantic::Srgb:
    return resolved_path + "#srgb";
  case TextureMipSemantic::NormalMap:
    return resolved_path + "#normal";
  case TextureMipSemantic::Linear:
    return resolved_path + "#linear";
  }
  return resolved_path + "#linear";
}

ResourceManager::TextureUploadFormatChoice
ResourceManager::ChooseTextureUploadFormat(const IRHIDevice *device,
                                           bool srgb) {
  TextureUploadFormatChoice choice;
  choice.requested_format =
      srgb ? RHIFormat::R8G8B8A8_SRGB : RHIFormat::R8G8B8A8_UNORM;
  choice.selected_format = choice.requested_format;
  if (!device) {
    return choice;
  }

  const RHITextureFormatFeatureFlags required = RequiredTextureUploadFeatures();
  std::vector<RHIFormat> candidates{choice.requested_format};
  if (srgb) {
    candidates.push_back(RHIFormat::R8G8B8A8_UNORM);
  }

  const RHIFormat selected = ChooseSupportedTextureFormat(
      *device, candidates, required, choice.requested_format);
  choice.selected_format = selected;
  choice.supported = HasTextureFormatFeatures(
      device->GetTextureFormatFeatures(selected), required);
  choice.used_fallback =
      choice.supported && choice.selected_format != choice.requested_format;
  return choice;
}

ResourceManager::TextureUploadFormatChoice
ResourceManager::ChooseFloatTextureUploadFormat(const IRHIDevice *device) {
  TextureUploadFormatChoice choice;
  choice.requested_format = RHIFormat::R32G32B32A32_SFLOAT;
  choice.selected_format = choice.requested_format;
  if (!device) {
    return choice;
  }

  const RHITextureFormatFeatureFlags required = RequiredTextureUploadFeatures();
  const RHIFormat selected =
      ChooseSupportedTextureFormat(*device,
                                   {RHIFormat::R32G32B32A32_SFLOAT,
                                    RHIFormat::R16G16B16A16_SFLOAT},
                                   required, choice.requested_format);
  choice.selected_format = selected;
  choice.supported = HasTextureFormatFeatures(
      device->GetTextureFormatFeatures(selected), required);
  choice.used_fallback =
      choice.supported && choice.selected_format != choice.requested_format;
  return choice;
}

ResourceManager::TextureUploadFormatChoice
ResourceManager::ChooseKTX2UploadFormat(const IRHIDevice *device,
                                        RHIFormat file_format) {
  TextureUploadFormatChoice choice;
  choice.requested_format = file_format;
  choice.selected_format = file_format;
  if (!device) {
    return choice;
  }

  const RHITextureFormatFeatureFlags required = RequiredTextureUploadFeatures();
  std::vector<RHIFormat> candidates{file_format};
  RHIFormat linear_fallback = file_format;
  if (LinearEquivalentTextureFormat(file_format, &linear_fallback)) {
    candidates.push_back(linear_fallback);
  }

  const RHIFormat selected =
      ChooseSupportedTextureFormat(*device, candidates, required, file_format);
  choice.selected_format = selected;
  choice.supported = HasTextureFormatFeatures(
      device->GetTextureFormatFeatures(selected), required);
  choice.used_fallback =
      choice.supported && choice.selected_format != choice.requested_format;
  return choice;
}

ResourceManager::KTX2TranscodeTargetChoice
ResourceManager::ChooseKTX2TranscodeTarget(const IRHIDevice *device) {
  if (SupportsKTX2TranscodeOutput(device,
                                  RHIFormat::ASTC_4x4_UNORM_BLOCK,
                                  RHIFormat::ASTC_4x4_SRGB_BLOCK)) {
    return {KTX2TranscodeTarget::ASTC_4x4_RGBA, "ASTC_4x4_RGBA", true, true};
  }
  if (SupportsKTX2TranscodeOutput(device,
                                  RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK,
                                  RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK)) {
    return {KTX2TranscodeTarget::ETC2_RGBA, "ETC2_RGBA", true, true};
  }
  if (SupportsKTX2TranscodeOutput(device, RHIFormat::BC7_UNORM_BLOCK,
                                  RHIFormat::BC7_SRGB_BLOCK)) {
    return {KTX2TranscodeTarget::BC7_RGBA, "BC7_RGBA", true, true};
  }
  if (SupportsKTX2TranscodeOutput(device, RHIFormat::BC3_UNORM_BLOCK,
                                  RHIFormat::BC3_SRGB_BLOCK)) {
    return {KTX2TranscodeTarget::BC3_RGBA, "BC3_RGBA", true, true};
  }
  if (SupportsKTX2TranscodeOutput(device, RHIFormat::R8G8B8A8_UNORM,
                                  RHIFormat::R8G8B8A8_SRGB)) {
    return {KTX2TranscodeTarget::RGBA32, "RGBA32", false, true};
  }
  return {};
}

TextureResourceHandle ResourceManager::LoadTexture(const std::string &path,
                                                   bool srgb) {
  return LoadTexture(path, srgb ? TextureMipSemantic::Srgb
                                : TextureMipSemantic::Linear);
}

TextureResourceHandle ResourceManager::LoadTexture(
    const std::string &path, TextureMipSemantic semantic) {
  ClearLastError();
  const ResourceLocation resolution = Locate(path);
  if (!resolution.IsValid()) {
    SetLastError(ResourceLocator::Describe(resolution));
    return {};
  }
  const std::string resolved_path = PathToUtf8(resolution.physical_path);
  const std::string cache_key = BuildTextureCacheKey(resolved_path, semantic);

  // Check cache first
  auto it = textures_.find(cache_key);
  if (it != textures_.end()) {
    LOG_DEBUG("Texture cache hit: {}", cache_key);
    return it->second;
  }

  // Load from file
  auto texture = LoadTextureFromFile(resolved_path, semantic);
  if (texture) {
    LOG_INFO("Texture loaded and cached: {} ({}x{}, {} channels, {})",
             resolved_path, texture->GetInfo().width, texture->GetInfo().height,
             texture->GetInfo().channels,
             semantic == TextureMipSemantic::Srgb
                 ? "sRGB"
                 : semantic == TextureMipSemantic::NormalMap ? "normal"
                                                              : "linear");
    return StoreTextureResource(cache_key, std::move(texture));
  } else {
    if (last_error_.empty()) {
      SetLastError("Failed to load texture: " + resolved_path);
    }
    SetLastError(AppendResourcePathDiagnostics(last_error_, resolution));
    LOG_ERROR("Failed to load texture: {}", resolved_path);
  }

  return {};
}

MeshResourceHandle ResourceManager::LoadMesh(const std::string &path) {
  ClearLastError();
  const ResourceLocation resolution = Locate(path);
  if (!resolution.IsValid()) {
    SetLastError(ResourceLocator::Describe(resolution));
    return {};
  }
  const std::string resolved_path = PathToUtf8(resolution.physical_path);

  // Check cache first
  auto it = meshes_.find(resolved_path);
  if (it != meshes_.end()) {
    LOG_DEBUG("Mesh cache hit: {}", resolved_path);
    return it->second;
  }

  // Load from file
  auto mesh = LoadMeshFromFile(resolved_path);
  if (mesh && mesh->IsLoaded()) {
    LOG_INFO("Mesh loaded and cached: {} ({} vertices, {} indices)",
             resolved_path, mesh->GetVertexCount(), mesh->GetIndexCount());
    return StoreMeshResource(resolved_path, std::move(mesh));
  } else {
    if (last_error_.empty()) {
      SetLastError("Failed to load mesh: " + resolved_path);
    }
    SetLastError(AppendResourcePathDiagnostics(last_error_, resolution));
    LOG_ERROR("Failed to load mesh: {}", resolved_path);
    return {};
  }
}

namespace {

template <typename Node, typename Mesh, typename RootIndex, typename Bounds>
void ImportFilmboxNodes(const ufbx_scene* scene, std::vector<Node>& nodes,
                        std::vector<RootIndex>& scene_root_nodes,
                        const std::vector<Mesh>& meshes, Bounds& bounds) {
  nodes.resize(scene->nodes.count);
  for (const ufbx_node *source : scene->nodes) {
    if (!source || source->typed_id >= nodes.size()) {
      continue;
    }
    auto &node = nodes[source->typed_id];
    node.name.assign(source->name.data, source->name.length);
    node.parent_index =
        source->parent ? static_cast<int32_t>(source->parent->typed_id) : -1;
    node.mesh_index =
        source->mesh ? static_cast<int32_t>(source->mesh->typed_id) : -1;
    if (source->mesh && source->mesh->skin_deformers.count > 0 &&
        source->mesh->skin_deformers.data[0]) {
      node.skin_index =
          static_cast<int32_t>(source->mesh->skin_deformers.data[0]->typed_id);
    }
    const ufbx_transform &transform = source->local_transform;
    node.transform.translation =
        Vec3(static_cast<float>(transform.translation.x),
             static_cast<float>(transform.translation.y),
             static_cast<float>(transform.translation.z));
    node.transform.rotation = Quat(static_cast<float>(transform.rotation.w),
                                   static_cast<float>(transform.rotation.x),
                                   static_cast<float>(transform.rotation.y),
                                   static_cast<float>(transform.rotation.z));
    node.transform.scale = Vec3(static_cast<float>(transform.scale.x),
                                static_cast<float>(transform.scale.y),
                                static_cast<float>(transform.scale.z));
    for (const ufbx_node *child : source->children) {
      node.children.push_back(child->typed_id);
    }
    if (node.parent_index < 0) {
      scene_root_nodes.push_back(source->typed_id);
    }
  }

  for (const auto &node : nodes) {
    if (node.mesh_index >= 0 &&
        node.mesh_index < static_cast<int32_t>(meshes.size())) {
      MergeTransformedBounds(&bounds,
                             meshes[node.mesh_index].GetBounds(),
                             node.transform.ToMatrix());
    }
  }
}

template <typename Animations, typename Diagnostics>
void ImportFilmboxAnimations(const ufbx_scene* scene, Animations& animations,
                             Diagnostics& diagnostics) {
  for (const ufbx_anim_stack *stack : scene->anim_stacks) {
    if (!stack || !stack->anim) {
      continue;
    }
    ufbx_bake_opts bake_options{};
    bake_options.trim_start_time = true;
    bake_options.resample_rate = 30.0;
    bake_options.key_reduction_enabled = true;
    bake_options.key_reduction_rotation = true;
    ufbx_error bake_error{};
    ufbx_baked_anim *baked =
        ufbx_bake_anim(scene, stack->anim, &bake_options, &bake_error);
    if (!baked) {
      char buffer[1024]{};
      ufbx_format_error(buffer, sizeof(buffer), &bake_error);
      diagnostics.push_back({
          .kind = "animation",
          .source_index = static_cast<int32_t>(stack->typed_id),
          .detail = std::string("Failed to bake FBX animation: ") + buffer,
      });
      continue;
    }

    ModelAnimationClip clip;
    clip.name.assign(stack->name.data, stack->name.length);
    clip.duration = static_cast<float>(baked->playback_duration);
    auto append_vec3_channel = [&](const ufbx_baked_node &node,
                                   const ufbx_baked_vec3_list &keys,
                                   ModelAnimationPath path_kind) {
      if (keys.count == 0) {
        return;
      }
      ModelAnimationChannel channel;
      channel.node_index = node.typed_id;
      channel.path = path_kind;
      channel.interpolation = AnimationInterpolation::Linear;
      channel.times.reserve(keys.count);
      channel.values.reserve(keys.count);
      for (const ufbx_baked_vec3 &key : keys) {
        channel.times.push_back(static_cast<float>(key.time));
        channel.values.emplace_back(static_cast<float>(key.value.x),
                                    static_cast<float>(key.value.y),
                                    static_cast<float>(key.value.z), 0.0f);
      }
      clip.channels.push_back(std::move(channel));
    };
    for (const ufbx_baked_node &node : baked->nodes) {
      append_vec3_channel(node, node.translation_keys,
                          ModelAnimationPath::Translation);
      if (node.rotation_keys.count > 0) {
        ModelAnimationChannel channel;
        channel.node_index = node.typed_id;
        channel.path = ModelAnimationPath::Rotation;
        channel.interpolation = AnimationInterpolation::Linear;
        channel.times.reserve(node.rotation_keys.count);
        channel.values.reserve(node.rotation_keys.count);
        for (const ufbx_baked_quat &key : node.rotation_keys) {
          channel.times.push_back(static_cast<float>(key.time));
          channel.values.emplace_back(
              static_cast<float>(key.value.x), static_cast<float>(key.value.y),
              static_cast<float>(key.value.z), static_cast<float>(key.value.w));
        }
        clip.channels.push_back(std::move(channel));
      }
      append_vec3_channel(node, node.scale_keys, ModelAnimationPath::Scale);
    }
    ufbx_free_baked_anim(baked);
    if (!clip.channels.empty()) {
      animations.push_back(std::move(clip));
    }
  }
}

}  // namespace

void ResourceManager::ImportFilmboxMeshes(const ufbx_scene *scene,
                                           std::vector<Mesh> &meshes) {
  meshes.resize(scene->meshes.count);
  for (const ufbx_mesh *source : scene->meshes) {
    if (!source || source->typed_id >= meshes.size() ||
        !source->vertex_position.exists) {
      continue;
    }
    Mesh &mesh = meshes[source->typed_id];
    const size_t material_count = std::max<size_t>(source->materials.count, 1);
    std::vector<uint32_t> triangle_indices(
        std::max<size_t>(source->max_face_triangles * 3, 3));
    for (size_t material_slot = 0; material_slot < material_count;
         ++material_slot) {
      SubMesh submesh;
      submesh.index_offset = static_cast<uint32_t>(mesh.indices_.size());
      submesh.vertex_offset = static_cast<uint32_t>(mesh.vertices_.size());
      submesh.name = "material_" + std::to_string(material_slot);
      if (material_slot < source->materials.count &&
          source->materials.data[material_slot]) {
        submesh.material_index = static_cast<int32_t>(
            source->materials.data[material_slot]->typed_id);
      }

      for (size_t face_index = 0; face_index < source->faces.count;
           ++face_index) {
        const uint32_t face_material =
            source->face_material.count > face_index
                ? source->face_material.data[face_index]
                : 0;
        if (face_material != material_slot) {
          continue;
        }
        const ufbx_face face = source->faces.data[face_index];
        const uint32_t triangle_count = ufbx_triangulate_face(
            triangle_indices.data(), triangle_indices.size(), source, face);
        for (uint32_t corner = 0; corner < triangle_count * 3; ++corner) {
          const uint32_t source_index = triangle_indices[corner];
          const ufbx_vec3 p =
              ufbx_get_vertex_vec3(&source->vertex_position, source_index);
          const ufbx_vec3 n =
              ufbx_get_vertex_vec3(&source->vertex_normal, source_index);
          const ufbx_vec2 uv =
              source->vertex_uv.exists
                  ? ufbx_get_vertex_vec2(&source->vertex_uv, source_index)
                  : ufbx_vec2{};
          ufbx_vec3 tangent{};
          tangent.x = 1.0;
          if (source->vertex_tangent.exists) {
            tangent =
                ufbx_get_vertex_vec3(&source->vertex_tangent, source_index);
          }
          Mesh::Vertex vertex{};
          vertex.position[0] = static_cast<float>(p.x);
          vertex.position[1] = static_cast<float>(p.y);
          vertex.position[2] = static_cast<float>(p.z);
          vertex.normal[0] = static_cast<float>(n.x);
          vertex.normal[1] = static_cast<float>(n.y);
          vertex.normal[2] = static_cast<float>(n.z);
          vertex.uv[0] = static_cast<float>(uv.x);
          vertex.uv[1] = 1.0f - static_cast<float>(uv.y);
          vertex.tangent[0] = static_cast<float>(tangent.x);
          vertex.tangent[1] = static_cast<float>(tangent.y);
          vertex.tangent[2] = static_cast<float>(tangent.z);
          vertex.tangent[3] = 1.0f;
          if (source->skin_deformers.count > 0) {
            const ufbx_skin_deformer *skin = source->skin_deformers.data[0];
            const uint32_t logical_vertex =
                source->vertex_indices.data[source_index];
            if (skin && logical_vertex < skin->vertices.count) {
              const ufbx_skin_vertex weights =
                  skin->vertices.data[logical_vertex];
              const uint32_t influence_count =
                  std::min<uint32_t>(weights.num_weights, 4);
              float weight_sum = 0.0f;
              for (uint32_t influence = 0; influence < influence_count;
                   ++influence) {
                const ufbx_skin_weight source_weight =
                    skin->weights.data[weights.weight_begin + influence];
                vertex.joints[influence] = source_weight.cluster_index;
                vertex.weights[influence] =
                    static_cast<float>(source_weight.weight);
                weight_sum += vertex.weights[influence];
              }
              if (weight_sum > 0.0f) {
                for (uint32_t influence = 0; influence < influence_count;
                     ++influence) {
                  vertex.weights[influence] /= weight_sum;
                }
              }
            }
          }
          mesh.vertices_.push_back(vertex);
          mesh.indices_.push_back(
              static_cast<uint32_t>(mesh.vertices_.size() - 1));
          ExpandBounds(
              &mesh.bounds_,
              Vec3(vertex.position[0], vertex.position[1], vertex.position[2]));
        }
      }
      submesh.index_count =
          static_cast<uint32_t>(mesh.indices_.size()) - submesh.index_offset;
      if (submesh.index_count > 0) {
        mesh.sub_meshes_.push_back(std::move(submesh));
      }
    }
    mesh.loaded_ = !mesh.indices_.empty();
  }
}

void ResourceManager::ImportFilmboxSkins(const ufbx_scene *scene,
                                         std::vector<ModelSkin> &skins) {
  skins.resize(scene->skin_deformers.count);
  for (const ufbx_skin_deformer *source : scene->skin_deformers) {
    if (!source || source->typed_id >= skins.size()) {
      continue;
    }
    ModelSkin &skin = skins[source->typed_id];
    skin.name.assign(source->name.data, source->name.length);
    skin.joints.reserve(source->clusters.count);
    skin.inverse_bind_matrices.reserve(source->clusters.count);
    for (const ufbx_skin_cluster *cluster : source->clusters) {
      if (!cluster || !cluster->bone_node) {
        continue;
      }
      skin.joints.push_back(cluster->bone_node->typed_id);
      skin.inverse_bind_matrices.push_back(
      UFBXMatrixToMat4(cluster->geometry_to_bone));
      if (skin.skeleton_root < 0) {
        const ufbx_node *root = cluster->bone_node;
        while (root->parent && !root->parent->is_root) {
          root = root->parent;
        }
        skin.skeleton_root = static_cast<int32_t>(root->typed_id);
      }
    }
  }
}

void ResourceManager::BindFilmboxNodeMaterialSlots(
    const ufbx_scene *scene, std::vector<Mesh> &meshes) {
  // FBX materials are instance-scoped. The canonical model mesh currently
  // stores one material layout, so use the first node instance as the source
  // when the mesh-level material list did not provide a binding.
  for (const ufbx_node *source_node : scene->nodes) {
    if (!source_node || !source_node->mesh ||
    source_node->mesh->typed_id >= meshes.size()) {
      continue;
    }
    Mesh &mesh = meshes[source_node->mesh->typed_id];
    const size_t count =
    std::min(mesh.sub_meshes_.size(), source_node->materials.count);
    for (size_t material_slot = 0; material_slot < count; ++material_slot) {
      if (mesh.sub_meshes_[material_slot].material_index < 0 &&
      source_node->materials.data[material_slot]) {
        mesh.sub_meshes_[material_slot].material_index = static_cast<int32_t>(
        source_node->materials.data[material_slot]->typed_id);
      }
    }
  }
}

std::unique_ptr<ModelResource>
ResourceManager::ImportFilmboxModel(const std::string &path,
                                    const ResourceLocation &source_location) {
  ufbx_load_opts options{};
  options.generate_missing_normals = true;
  options.ignore_missing_external_files = true;
  options.use_blender_pbr_material = true;
  options.target_axes = ufbx_axes_right_handed_y_up;
  options.target_unit_meters = 1.0;
  options.space_conversion = UFBX_SPACE_CONVERSION_ADJUST_TRANSFORMS;
  options.geometry_transform_handling =
      UFBX_GEOMETRY_TRANSFORM_HANDLING_HELPER_NODES;

  ufbx_error error{};
  ufbx_scene *scene = ufbx_load_file(path.c_str(), &options, &error);
  if (!scene) {
    char buffer[1024]{};
    ufbx_format_error(buffer, sizeof(buffer), &error);
    SetLastError("FBX parse failed for '" + path + "': " + buffer);
    return nullptr;
  }
  struct SceneGuard {
    ufbx_scene *scene;
    ~SceneGuard() { ufbx_free_scene(scene); }
  } guard{scene};

  auto model = std::make_unique<ModelResource>();
  model->path_ = path;

  std::unordered_map<std::string, TextureResourceHandle> fbx_textures;
  auto load_fbx_texture = [&](const ufbx_material_map &map,
                              TextureMipSemantic semantic,
                              const char *usage) -> const Texture * {
    if (!map.texture) {
      return nullptr;
    }
    const ufbx_texture *source_texture = map.texture;
    if (source_texture->type != UFBX_TEXTURE_FILE &&
        source_texture->file_textures.count > 0) {
      source_texture = source_texture->file_textures.data[0];
    }
    if (!source_texture || source_texture->type != UFBX_TEXTURE_FILE) {
      model->subresource_diagnostics_.push_back({
          .kind = "texture",
          .source_index =
              map.texture ? static_cast<int32_t>(map.texture->typed_id) : -1,
          .detail = std::string("Unsupported FBX texture type for ") + usage,
      });
      return nullptr;
    }
    std::string filename(source_texture->filename.data,
                         source_texture->filename.length);
    std::string logical_filename(source_texture->relative_filename.data,
                                 source_texture->relative_filename.length);
    if (filename.empty()) {
      filename = logical_filename;
    }
    std::replace(filename.begin(), filename.end(), '\\', '/');
    std::replace(logical_filename.begin(), logical_filename.end(), '\\', '/');
    std::filesystem::path resolved = PathFromUtf8(filename);
    if (!resolved.is_absolute()) {
      resolved = PathFromUtf8(path).parent_path() / resolved;
    }
    resolved = resolved.lexically_normal();
    if (!std::filesystem::exists(resolved) &&
        source_texture->content.size > 0) {
      const std::string embedded_key = BuildTextureCacheKey(
          path + "#embedded-texture-" +
              std::to_string(source_texture->typed_id),
          semantic);
      auto cached_resource = textures_.find(embedded_key);
      TextureResourceHandle handle;
      if (cached_resource != textures_.end()) {
        handle = cached_resource->second;
      } else {
        std::unique_ptr<Texture> embedded = LoadTextureFromMemory(
            static_cast<const uint8_t *>(source_texture->content.data),
            source_texture->content.size, embedded_key, semantic);
        if (embedded) {
          handle = StoreTextureResource(embedded_key, std::move(embedded));
        }
      }
      const Texture *texture = GetTexture(handle);
      if (!texture) {
        model->subresource_diagnostics_.push_back({
            .kind = "texture",
            .source_index = static_cast<int32_t>(source_texture->typed_id),
            .uri = filename,
            .detail = std::string("Failed to decode embedded FBX ") + usage +
                      " texture: " + GetLastError(),
        });
        ClearLastError();
        return nullptr;
      }
      fbx_textures.emplace(embedded_key, handle);
      model->textures_.push_back(handle);
      return texture;
    }
    const std::string cache_key =
        BuildTextureCacheKey(PathToUtf8(resolved), semantic);
    auto cached = fbx_textures.find(cache_key);
    if (cached != fbx_textures.end()) {
      return GetTexture(cached->second);
    }
    const std::filesystem::path logical_path =
        source_location.relative_path.parent_path() /
        PathFromUtf8(logical_filename.empty() ? filename : logical_filename);
    const std::string texture_identifier =
        source_location.scheme + "://" + GenericPathToUtf8(logical_path);
    const TextureResourceHandle handle =
        LoadTexture(texture_identifier, semantic);
    const Texture *texture = GetTexture(handle);
    if (!texture) {
      model->subresource_diagnostics_.push_back({
          .kind = "texture",
          .source_index = static_cast<int32_t>(source_texture->typed_id),
          .uri = filename,
          .resolved_path = PathToUtf8(resolved),
          .detail = std::string("Failed to load FBX ") + usage +
                    " texture: " + GetLastError(),
      });
      ClearLastError();
      return nullptr;
    }
    fbx_textures.emplace(cache_key, handle);
    model->textures_.push_back(handle);
    return texture;
  };

  model->materials_.reserve(scene->materials.count);
  for (const ufbx_material *source : scene->materials) {
    Material material;
    const ufbx_material_map &base = source->pbr.base_color;
    const ufbx_material_map &metallic = source->pbr.metalness;
    const ufbx_material_map &roughness = source->pbr.roughness;
    const Vec4 base_color(static_cast<float>(base.value_vec4.x),
                          static_cast<float>(base.value_vec4.y),
                          static_cast<float>(base.value_vec4.z),
                          base.value_components >= 4
                              ? static_cast<float>(base.value_vec4.w)
                              : 1.0f);
    material.SetVector4(ParameterId::Literal("baseColorFactor"), base_color);
    material.SetFloat(
        ParameterId::Literal("metallicFactor"),
        metallic.has_value ? static_cast<float>(metallic.value_real) : 0.0f);
    material.SetFloat(
        ParameterId::Literal("roughnessFactor"),
        roughness.has_value ? static_cast<float>(roughness.value_real) : 0.8f);
    material.SetFloat(ParameterId::Literal("occlusionStrength"), 1.0f);
    material.SetFloat(ParameterId::Literal("emissiveStrength"), 0.0f);
    material.SetInt(ParameterId::Literal("useAlbedoTexture"), 0);
    material.SetInt(ParameterId::Literal("useNormalTexture"), 0);
    material.SetInt(ParameterId::Literal("useMetallicRoughnessTexture"), 0);
    material.SetInt(ParameterId::Literal("useOcclusionTexture"), 0);
    material.SetInt(ParameterId::Literal("useEmissiveTexture"), 0);

    const ufbx_material_map &base_texture_map = source->pbr.base_color.texture
                                                    ? source->pbr.base_color
                                                    : source->fbx.diffuse_color;
    if (const Texture *texture =
            load_fbx_texture(base_texture_map, TextureMipSemantic::Srgb,
                             "base color")) {
      material.SetTexturePath("gAlbedoMap", texture->GetPath());
      material.SetInt(ParameterId::Literal("useAlbedoTexture"), 1);
    }
    const ufbx_material_map &normal_texture_map =
        source->pbr.normal_map.texture
            ? source->pbr.normal_map
            : (source->fbx.normal_map.texture ? source->fbx.normal_map
                                              : source->fbx.bump);
    if (const Texture *texture =
            load_fbx_texture(normal_texture_map,
                             TextureMipSemantic::NormalMap, "normal")) {
      material.SetTexturePath("gNormalMap", texture->GetPath());
      material.SetInt(ParameterId::Literal("useNormalTexture"), 1);
    }
    const ufbx_material_map &emissive_texture_map =
        source->pbr.emission_color.texture ? source->pbr.emission_color
                                           : source->fbx.emission_color;
    if (const Texture *texture =
            load_fbx_texture(emissive_texture_map, TextureMipSemantic::Srgb,
                             "emissive")) {
      material.SetTexturePath("gEmissiveMap", texture->GetPath());
      material.SetInt(ParameterId::Literal("useEmissiveTexture"), 1);
      material.SetFloat(ParameterId::Literal("emissiveStrength"), 1.0f);
    }
    if (const Texture *texture = load_fbx_texture(
            source->pbr.ambient_occlusion, TextureMipSemantic::Linear,
            "ambient occlusion")) {
      material.SetTexturePath("gOcclusionMap", texture->GetPath());
      material.SetInt(ParameterId::Literal("useOcclusionTexture"), 1);
    }
    const ufbx_texture *metallic_texture = source->pbr.metalness.texture;
    const ufbx_texture *roughness_texture = source->pbr.roughness.texture;
    if (metallic_texture && metallic_texture == roughness_texture) {
      if (const Texture *texture = load_fbx_texture(
              source->pbr.metalness, TextureMipSemantic::Linear,
              "metallic-roughness")) {
        material.SetTexturePath("gMetallicRoughnessMap", texture->GetPath());
        material.SetInt(ParameterId::Literal("useMetallicRoughnessTexture"), 1);
      }
    } else if (metallic_texture || roughness_texture) {
      model->subresource_diagnostics_.push_back({
          .kind = "material",
          .source_index = static_cast<int32_t>(source->typed_id),
          .detail = "Separate FBX metallic and roughness textures cannot be "
                    "bound to the packed metallic-roughness shader input",
      });
    }
    model->materials_.push_back(std::move(material));
  }

  ImportFilmboxSkins(scene, model->skins_);

  ImportFilmboxMeshes(scene, model->meshes_);
  BindFilmboxNodeMaterialSlots(scene, model->meshes_);

  ImportFilmboxNodes(scene, model->nodes_, model->scene_root_nodes_,
                     model->meshes_, model->bounds_);

  ImportFilmboxAnimations(scene, model->animations_,
                          model->subresource_diagnostics_);

  model->loaded_ = !model->meshes_.empty() && !model->nodes_.empty();
  if (!model->loaded_) {
    SetLastError("FBX contains no loadable model data: '" + path + "'");
    return nullptr;
  }
  return model;
}

struct ResourceManager::KhronosTextureImport {
  std::vector<std::unique_ptr<Texture>> textures;
  std::vector<std::string> cache_keys;
  std::unordered_map<std::string, int> indices_by_cache_key;
  std::vector<int> source_to_pending;
};

namespace {

std::vector<TextureMipSemantic> ResolveTextureMipSemantics(
    const tinygltf::Model& gltf) {
  std::vector<TextureMipSemantic> texture_semantics(
      gltf.textures.size(), TextureMipSemantic::Linear);
  for (const auto &gltf_mat : gltf.materials) {
    auto find_texture_index = [&](const char *name) {
      int tex_idx = -1;
      auto value_it = gltf_mat.values.find(name);
      if (value_it != gltf_mat.values.end()) {
        tex_idx = value_it->second.TextureIndex();
      } else {
        auto additional_it = gltf_mat.additionalValues.find(name);
        if (additional_it != gltf_mat.additionalValues.end()) {
          tex_idx = additional_it->second.TextureIndex();
        }
      }
      return tex_idx;
    };
    auto mark_srgb = [&](const char *name) {
      const int tex_idx = find_texture_index(name);
      if (tex_idx >= 0 &&
          tex_idx < static_cast<int>(texture_semantics.size()) &&
          texture_semantics[tex_idx] != TextureMipSemantic::NormalMap) {
        texture_semantics[tex_idx] = TextureMipSemantic::Srgb;
      }
    };
    mark_srgb("baseColorTexture");
    mark_srgb("emissiveTexture");
    const int normal_index = find_texture_index("normalTexture");
    if (normal_index >= 0 &&
        normal_index < static_cast<int>(texture_semantics.size())) {
      texture_semantics[normal_index] = TextureMipSemantic::NormalMap;
    }
  }
  return texture_semantics;
}

}  // namespace

namespace {

void ConvertEmbeddedImageToRgba(const tinygltf::Image& image, int& width,
                                 int& height,
                                 std::vector<uint8_t>& pixel_data) {
  width = static_cast<int>(image.width);
  height = static_cast<int>(image.height);
  int channels = static_cast<int>(image.component);
  if (channels == 0)
    channels = 4;

  // Always convert to RGBA for GPU upload consistency
  if (channels == 4) {
    pixel_data.assign(image.image.begin(), image.image.end());
  } else {
    // Expand 1/2/3-channel data to RGBA
    pixel_data.resize(static_cast<size_t>(width) * height * 4, 255);
    for (size_t pixel_index = 0;
         pixel_index < static_cast<size_t>(width) * height;
         ++pixel_index) {
      for (int c = 0; c < channels; ++c) {
        pixel_data[pixel_index * 4 + c] =
            image.image[pixel_index * channels + c];
      }
    }
  }
}

template <typename TexturePtr, typename Textures, typename CacheKeys,
          typename IndexMap>
int AppendPendingKhronosTexture(TexturePtr texture, const std::string& cache_key,
                                Textures& textures, CacheKeys& cache_keys,
                                IndexMap& indices) {
  const auto pending = indices.find(cache_key);
  if (pending != indices.end()) {
    return pending->second;
  }
  const int pending_index = static_cast<int>(textures.size());
  indices.emplace(cache_key, pending_index);
  cache_keys.push_back(cache_key);
  textures.push_back(std::move(texture));
  return pending_index;
}

}  // namespace

std::unique_ptr<Texture> ResourceManager::ImportEmbeddedKhronosTexture(
    const tinygltf::Image &image, size_t texture_index,
    const std::string &resolved_path, TextureMipSemantic semantic,
    int32_t image_idx, ModelResource *model) {
  std::unique_ptr<Texture> texture;
  // Embedded image — copy data out to ensure pointer stability
  // (image.image is inside tinygltf::Model and may be relocated)
  int width = 0;
  int height = 0;
  std::vector<uint8_t> pixel_data;
  ConvertEmbeddedImageToRgba(image, width, height, pixel_data);

  texture = std::make_unique<Texture>();
  texture->path_ =
      resolved_path + "::texture_" + std::to_string(texture_index);
  texture->info_.width = static_cast<uint32_t>(width);
  texture->info_.height = static_cast<uint32_t>(height);
  texture->info_.channels = 4; // Always RGBA on GPU

  // Base-color and emissive textures are sRGB. Normal, metallic-roughness,
  // and occlusion textures store linear data and must not be decoded.
  texture->mip_semantic_ = semantic;
  if (defer_gpu_uploads_) {
    texture->prepared_mips_ = BuildTextureMipChainRGBA8(
        pixel_data.data(), pixel_data.size(), texture->info_.width,
        texture->info_.height, semantic);
    texture->info_.mip_levels =
        static_cast<uint32_t>(texture->prepared_mips_.size());
    texture->loaded_ = !texture->prepared_mips_.empty();
  } else {
    const bool srgb = semantic == TextureMipSemantic::Srgb;
    const TextureUploadFormatChoice upload_format =
        ChooseTextureUploadFormat(device_, srgb);
    if (!upload_format.supported) {
      const std::string detail =
          "No sampled uploadable R8G8B8A8 texture format is "
          "supported for embedded glTF image '" +
          texture->path_ + "' (" +
          DescribeTextureUploadFormatChoice(device_, upload_format) + ")";
      SetLastError(detail);
      model->subresource_diagnostics_.push_back(ModelSubresourceDiagnostic{
          .kind = "image", .source_index = image_idx, .uri = image.uri,
          .resolved_path = texture->path_, .detail = detail});
      LOG_ERROR("No sampled uploadable R8G8B8A8 texture format is "
                "supported for embedded glTF image {} ({})",
                texture->path_,
                DescribeTextureUploadFormatChoice(device_, upload_format));
      return nullptr;
    }
    if (upload_format.used_fallback) {
      LOG_WARN("Falling back embedded glTF texture upload format for {} "
               "from {} to {}",
               texture->path_,
               RHIFormatName(upload_format.requested_format),
               RHIFormatName(upload_format.selected_format));
    }

    texture->rhi_texture_ = CreateRgba8TextureWithMipChain(
        device_, pixel_data.data(), pixel_data.size(), texture->info_.width,
        texture->info_.height, upload_format.selected_format, semantic,
        &texture->info_.mip_levels);

    texture->rhi_sampler_ =
        CreateDefaultTextureSampler(texture->info_.mip_levels);

    texture->loaded_ = texture->rhi_texture_ && texture->rhi_sampler_;
    if (!texture->loaded_) {
      const std::string detail =
          "Failed to create GPU texture for embedded glTF image: " +
          texture->path_;
      SetLastError(detail);
      model->subresource_diagnostics_.push_back(ModelSubresourceDiagnostic{
          .kind = "image", .source_index = image_idx, .uri = image.uri,
          .resolved_path = texture->path_, .detail = detail});
      LOG_ERROR("Failed to create GPU texture for embedded glTF image: {}",
                texture->path_);
    }
  }
  return texture;
}

void ResourceManager::ImportKhronosTextures(
    const tinygltf::Model &gltf, const std::string &resolved_path,
    const ResourceLocation &resolution, ModelResource *model,
    KhronosTextureImport *texture_import) {
  if (!model || !texture_import) {
    return;
  }
  auto add_subresource_diagnostic =
      [model](std::string kind, int32_t source_index, std::string uri,
              std::string resolved_subresource_path, std::string detail) {
        model->subresource_diagnostics_.push_back(ModelSubresourceDiagnostic{
            .kind = std::move(kind),
            .source_index = source_index,
            .uri = std::move(uri),
            .resolved_path = std::move(resolved_subresource_path),
            .detail = std::move(detail),
        });
      };
  // ========== Load textures ==========
  const std::vector<TextureMipSemantic> texture_semantics =
      ResolveTextureMipSemantics(gltf);

  auto &pending_textures = texture_import->textures;
  auto &pending_texture_cache_keys = texture_import->cache_keys;
  auto &pending_texture_indices = texture_import->indices_by_cache_key;
  auto &gltf_tex_to_pending = texture_import->source_to_pending;
  gltf_tex_to_pending.assign(gltf.textures.size(), -1);

  for (size_t i = 0; i < gltf.textures.size(); ++i) {
    const auto &gltf_tex = gltf.textures[i];
    int image_idx = gltf_tex.source;

    if (image_idx < 0 || image_idx >= static_cast<int>(gltf.images.size())) {
      std::string detail = "glTF texture " + std::to_string(i) +
                           " has invalid image source " +
                           std::to_string(image_idx);
      add_subresource_diagnostic("texture", static_cast<int32_t>(i), "", "",
                                 detail);
      LOG_WARN("{}", detail);
      continue;
    }

    const auto &image = gltf.images[image_idx];

    std::unique_ptr<Texture> texture;
    if (!image.uri.empty() && !image.image.empty()) {
      // TinyGLTF retains an external image URI after decoding that image into
      // `image.image`. This is its normal successful-load representation, not
      // two conflicting sources.
      LOG_DEBUG("glTF image '{}' decoded to in-memory pixels", image.uri);
    }

    if (!image.image.empty()) {
      texture = ImportEmbeddedKhronosTexture(
          image, i, resolved_path, texture_semantics[i], image_idx, model);
    } else if (!image.uri.empty()) {
      // External image file
      const std::filesystem::path texture_relative =
          resolution.relative_path.parent_path() / PathFromUtf8(image.uri);
      const std::string texture_identifier =
          resolution.scheme + "://" + GenericPathToUtf8(texture_relative);
      const ResourceLocation texture_location = Locate(texture_identifier);
      if (!texture_location.IsValid()) {
        const std::string detail = ResourceLocator::Describe(texture_location);
        add_subresource_diagnostic("image", image_idx, image.uri, {}, detail);
        LOG_WARN("glTF image {} was rejected: {}", image_idx, detail);
        continue;
      }
      const std::string tex_path = PathToUtf8(texture_location.physical_path);
      texture = LoadTextureFromFile(tex_path, texture_semantics[i]);
      if (!texture || !texture->IsLoaded()) {
        const std::string detail =
            last_error_.empty()
                ? "Failed to load external glTF image: " + tex_path
                : last_error_;
        add_subresource_diagnostic("image", image_idx, image.uri, tex_path,
                                   detail);
        LOG_WARN("glTF image {} failed to load: {}", image_idx, detail);
      }
    } else {
      const std::string detail = "glTF image " + std::to_string(image_idx) +
                                 " has no URI or embedded data";
      add_subresource_diagnostic("image", image_idx, "", "", detail);
      LOG_WARN("{}", detail);
    }

    if (texture && texture->IsLoaded()) {
      const std::string cache_key =
          BuildTextureCacheKey(texture->GetPath(), texture_semantics[i]);
      gltf_tex_to_pending[i] = AppendPendingKhronosTexture(
          std::move(texture), cache_key, pending_textures,
          pending_texture_cache_keys, pending_texture_indices);
      LOG_DEBUG("glTF texture loaded: texture[{}] -> pending[{}]", i,
                gltf_tex_to_pending[i]);
    }
  }
}

namespace {

template <typename Textures>
const std::string *ResolveKhronosTexturePath(
    const Textures &textures, int gltf_texture_index) {
  if (gltf_texture_index < 0 ||
      gltf_texture_index >=
          static_cast<int>(textures.source_to_pending.size())) {
    return nullptr;
  }
  const int pending_index = textures.source_to_pending[gltf_texture_index];
  if (pending_index < 0 ||
      pending_index >= static_cast<int>(textures.textures.size()) ||
      !textures.textures[pending_index]) {
    return nullptr;
  }
  return &textures.textures[pending_index]->GetPath();
}

MaterialAlphaMode ConfigureKhronosMaterialAlpha(
    Material &material, const tinygltf::Material &gltf_mat) {
  MaterialAlphaMode alpha_mode = MaterialAlphaMode::Opaque;
  if (gltf_mat.alphaMode == "MASK") {
    alpha_mode = MaterialAlphaMode::Mask;
  } else if (gltf_mat.alphaMode == "BLEND") {
    alpha_mode = MaterialAlphaMode::Blend;
  }
  material.SetAlphaMode(alpha_mode);
  material.SetAlphaCutoff(static_cast<float>(gltf_mat.alphaCutoff));
  material.SetDoubleSided(gltf_mat.doubleSided);
  RenderState &render_state = material.GetRenderState();
  if (alpha_mode == MaterialAlphaMode::Blend) {
    render_state.render_queue = RenderQueue::Transparent;
    render_state.blend_enable = true;
    render_state.depth_write_enable = false;
    render_state.source_color_blend_factor = BlendFactor::SourceAlpha;
    render_state.destination_color_blend_factor =
        BlendFactor::OneMinusSourceAlpha;
    render_state.source_alpha_blend_factor = BlendFactor::One;
    render_state.destination_alpha_blend_factor =
        BlendFactor::OneMinusSourceAlpha;
  }
    return alpha_mode;
}

struct KhronosMaterialFactors {
  Vec4 base_color = Vec4(1.0f);
  float metallic = 1.0f;
  float roughness = 1.0f;
  float occlusion_strength = 1.0f;
  float emissive_strength = 0.0f;
};

KhronosMaterialFactors ReadKhronosMaterialFactors(
    const tinygltf::Material &gltf_mat) {
  KhronosMaterialFactors factors;
  if (const auto it = gltf_mat.values.find("baseColorFactor");
      it != gltf_mat.values.end()) {
    const auto &v = it->second;
    factors.base_color = Vec4(static_cast<float>(v.ColorFactor()[0]),
                              static_cast<float>(v.ColorFactor()[1]),
                              static_cast<float>(v.ColorFactor()[2]),
                              static_cast<float>(v.ColorFactor()[3]));
  }
  if (const auto it = gltf_mat.values.find("metallicFactor");
      it != gltf_mat.values.end()) {
    factors.metallic = static_cast<float>(it->second.Factor());
  }
  if (const auto it = gltf_mat.values.find("roughnessFactor");
      it != gltf_mat.values.end()) {
    factors.roughness = static_cast<float>(it->second.Factor());
  }
  if (const auto it = gltf_mat.additionalValues.find("emissiveFactor");
      it != gltf_mat.additionalValues.end()) {
    const auto &v = it->second;
    const Vec3 emissive_factor = Vec3(static_cast<float>(v.ColorFactor()[0]),
                                      static_cast<float>(v.ColorFactor()[1]),
                                      static_cast<float>(v.ColorFactor()[2]));
    factors.emissive_strength = std::max(
        emissive_factor.r, std::max(emissive_factor.g, emissive_factor.b));
  }
  return factors;
}

template <typename Textures>
void BindKhronosMaterialTextures(Material &material,
                                 const tinygltf::Material &gltf_mat,
                                 const Textures &textures) {
  const auto get_texture_path = [&](int gltf_texture_index) {
    return ResolveKhronosTexturePath(textures, gltf_texture_index);
  };
  // Base color texture
  if (gltf_mat.values.find("baseColorTexture") != gltf_mat.values.end()) {
    int tex_idx = gltf_mat.values.at("baseColorTexture").TextureIndex();
    if (const std::string *texture_path = get_texture_path(tex_idx)) {
      material.SetTexturePath("gAlbedoMap", *texture_path);
      material.SetInt(leisure::ParameterId::Literal("useAlbedoTexture"), 1);
    }
  }

  // Metallic-roughness texture
  if (gltf_mat.values.find("metallicRoughnessTexture") !=
      gltf_mat.values.end()) {
    int tex_idx =
        gltf_mat.values.at("metallicRoughnessTexture").TextureIndex();
    if (const std::string *texture_path = get_texture_path(tex_idx)) {
      material.SetTexturePath("gMetallicRoughnessMap", *texture_path);
      material.SetInt(
          leisure::ParameterId::Literal("useMetallicRoughnessTexture"), 1);
    }
  }

  // Normal texture
  if (gltf_mat.additionalValues.find("normalTexture") !=
      gltf_mat.additionalValues.end()) {
    int tex_idx =
        gltf_mat.additionalValues.at("normalTexture").TextureIndex();
    if (const std::string *texture_path = get_texture_path(tex_idx)) {
      material.SetTexturePath("gNormalMap", *texture_path);
      material.SetInt(leisure::ParameterId::Literal("useNormalTexture"), 1);
    }
  }

  // Occlusion texture
  if (gltf_mat.additionalValues.find("occlusionTexture") !=
      gltf_mat.additionalValues.end()) {
    int tex_idx =
        gltf_mat.additionalValues.at("occlusionTexture").TextureIndex();
    if (const std::string *texture_path = get_texture_path(tex_idx)) {
      material.SetTexturePath("gOcclusionMap", *texture_path);
      material.SetInt(leisure::ParameterId::Literal("useOcclusionTexture"),
                      1);
    }
  }

  // Emissive texture
  if (gltf_mat.additionalValues.find("emissiveTexture") !=
      gltf_mat.additionalValues.end()) {
    int tex_idx =
        gltf_mat.additionalValues.at("emissiveTexture").TextureIndex();
    if (const std::string *texture_path = get_texture_path(tex_idx)) {
      material.SetTexturePath("gEmissiveMap", *texture_path);
      material.SetInt(leisure::ParameterId::Literal("useEmissiveTexture"), 1);
    }
  }
}

void FinalizeKhronosMaterial(Material &material,
                             const KhronosMaterialFactors &factors,
                             MaterialAlphaMode alpha_mode) {
  material.SetVector4(leisure::ParameterId::Literal("baseColorFactor"),
                      factors.base_color);
  material.SetFloat(leisure::ParameterId::Literal("metallicFactor"),
                    factors.metallic);
  material.SetFloat(leisure::ParameterId::Literal("roughnessFactor"),
                    factors.roughness);
  material.SetFloat(leisure::ParameterId::Literal("occlusionStrength"),
                    factors.occlusion_strength);
  material.SetFloat(leisure::ParameterId::Literal("emissiveStrength"),
                    factors.emissive_strength);
  material.SetFloat(leisure::ParameterId::Literal("iblIntensity"), 1.0f);
  material.SetInt(leisure::ParameterId::Literal("useIBL"), 0);
  material.SetInt(leisure::ParameterId::Literal("alphaPacked"),
                  PackMaterialAlphaState(alpha_mode,
                                         material.GetAlphaCutoff()));
}

}  // namespace

void ResourceManager::ImportKhronosMaterials(
    const tinygltf::Model &gltf, const std::string &resolved_path,
    const KhronosTextureImport &textures, ModelResource *model) {
  for (size_t i = 0; i < gltf.materials.size(); ++i) {
    const auto &gltf_mat = gltf.materials[i];
    Material material;
    material.path_ = resolved_path + "::material_" + std::to_string(i);
    material.name_ =
        gltf_mat.name.empty() ? "material_" + std::to_string(i) : gltf_mat.name;

    const MaterialAlphaMode alpha_mode =
        ConfigureKhronosMaterialAlpha(material, gltf_mat);
    const KhronosMaterialFactors factors =
        ReadKhronosMaterialFactors(gltf_mat);
    BindKhronosMaterialTextures(material, gltf_mat, textures);
    FinalizeKhronosMaterial(material, factors, alpha_mode);

    material.loaded_ = true;
    LOG_DEBUG("glTF material loaded: {}", material.name_);
    model->materials_.push_back(std::move(material));
  }
}

namespace {

template <typename Vertex, typename Index>
void GenerateMissingVertexNormals(std::vector<Vertex>& vertices,
                                  const std::vector<Index>& indices,
                                  uint32_t base_vertex,
                                  uint32_t vertex_count,
                                  uint32_t index_count) {
  std::vector<Vec3> normal_accum(vertex_count, Vec3(0.0f));
  const uint32_t index_begin =
      static_cast<uint32_t>(indices.size()) - index_count;
  for (uint32_t i = index_begin; i + 2 < indices.size(); i += 3) {
    const uint32_t i0 = indices[i] - base_vertex;
    const uint32_t i1 = indices[i + 1] - base_vertex;
    const uint32_t i2 = indices[i + 2] - base_vertex;
    const auto &v0 = vertices[base_vertex + i0];
    const auto &v1 = vertices[base_vertex + i1];
    const auto &v2 = vertices[base_vertex + i2];
    const Vec3 p0(v0.position[0], v0.position[1], v0.position[2]);
    const Vec3 p1(v1.position[0], v1.position[1], v1.position[2]);
    const Vec3 p2(v2.position[0], v2.position[1], v2.position[2]);
    const Vec3 face_normal = Cross(p1 - p0, p2 - p0);
    normal_accum[i0] += face_normal;
    normal_accum[i1] += face_normal;
    normal_accum[i2] += face_normal;
  }
  for (uint32_t v = 0; v < vertex_count; ++v) {
    Vec3 generated_normal = normal_accum[v];
    if (Length(generated_normal) < 0.0001f) {
      generated_normal = Vec3(0.0f, 1.0f, 0.0f);
    } else {
      generated_normal = Normalize(generated_normal);
    }
    auto &vertex = vertices[base_vertex + v];
    vertex.normal[0] = generated_normal.x;
    vertex.normal[1] = generated_normal.y;
    vertex.normal[2] = generated_normal.z;
  }
}

template <typename Vertex, typename Index>
void GenerateMissingVertexTangents(std::vector<Vertex>& vertices,
                                   const std::vector<Index>& indices,
                                   uint32_t base_vertex,
                                   uint32_t vertex_count,
                                   uint32_t index_count,
                                   size_t mesh_index) {
  // Accumulate tangents per vertex
  std::vector<Vec3> tan_accum(vertex_count, Vec3(0.0f));
  std::vector<Vec3> btan_accum(vertex_count, Vec3(0.0f));

  uint32_t idx_count = index_count;
  const size_t idx_begin = indices.size() - idx_count;
  for (size_t i = idx_begin; i + 2 < indices.size(); i += 3) {
    uint32_t i0 = indices[i] - base_vertex;
    uint32_t i1 = indices[i + 1] - base_vertex;
    uint32_t i2 = indices[i + 2] - base_vertex;

    const auto &v0 = vertices[base_vertex + i0];
    const auto &v1 = vertices[base_vertex + i1];
    const auto &v2 = vertices[base_vertex + i2];

    Vec3 p0(v0.position[0], v0.position[1], v0.position[2]);
    Vec3 p1(v1.position[0], v1.position[1], v1.position[2]);
    Vec3 p2(v2.position[0], v2.position[1], v2.position[2]);

    Vec2 uv0(v0.uv[0], v0.uv[1]);
    Vec2 uv1(v1.uv[0], v1.uv[1]);
    Vec2 uv2(v2.uv[0], v2.uv[1]);

    Vec3 e1 = p1 - p0;
    Vec3 e2 = p2 - p0;
    float du1 = uv1.x - uv0.x;
    float dv1 = uv1.y - uv0.y;
    float du2 = uv2.x - uv0.x;
    float dv2 = uv2.y - uv0.y;

    float inv_det = 1.0f / (du1 * dv2 - du2 * dv1);
    if (!std::isfinite(inv_det))
      inv_det = 1.0f;

    Vec3 T = (e1 * dv2 - e2 * dv1) * inv_det;
    Vec3 B = (e2 * du1 - e1 * du2) * inv_det;

    tan_accum[i0] += T;
    tan_accum[i1] += T;
    tan_accum[i2] += T;
    btan_accum[i0] += B;
    btan_accum[i1] += B;
    btan_accum[i2] += B;
  }

  // Orthogonalize and store
  for (uint32_t v = 0; v < vertex_count; ++v) {
    auto &vert = vertices[base_vertex + v];
    Vec3 N(vert.normal[0], vert.normal[1], vert.normal[2]);

    Vec3 T = tan_accum[v];
    if (Length(T) < 0.0001f) {
      T = (std::abs(N.x) < 0.9f) ? Vec3(1, 0, 0) : Vec3(0, 0, 1);
    }
    // Gram-Schmidt orthogonalize
    T = Normalize(T - N * Dot(N, T));

    // Determine handedness
    float handedness =
        (Dot(Cross(N, T), btan_accum[v]) < 0.0f) ? -1.0f : 1.0f;

    vert.tangent[0] = T.x;
    vert.tangent[1] = T.y;
    vert.tangent[2] = T.z;
    vert.tangent[3] = handedness;
  }

  LOG_DEBUG("Generated tangents for mesh {} primitive ({} vertices)", mi,
            vertex_count);
}

}  // namespace

void ResourceManager::AppendKhronosPrimitive(
    const tinygltf::Model &gltf, const tinygltf::Primitive &prim,
    size_t mesh_index, size_t primitive_index, Mesh &mesh) {
  const auto &gltf_mesh = gltf.meshes[mesh_index];
  if (prim.mode != -1 && prim.mode != TINYGLTF_MODE_TRIANGLES) {
    LOG_DEBUG("Ignoring non-triangle glTF mesh primitive {}:{}", mesh_index, primitive_index);
    return;
  }

  SubMesh submesh;
  submesh.name = gltf_mesh.name.empty()
                     ? "prim_" + std::to_string(primitive_index)
                     : gltf_mesh.name + "_" + std::to_string(primitive_index);
  submesh.index_offset = static_cast<uint32_t>(mesh.indices_.size());
  submesh.material_index = prim.material;

  GltfAccessorView position = FindAttributeView(gltf, prim, "POSITION");
  if (!position.HasType(TINYGLTF_TYPE_VEC3) ||
      position.accessor->count > std::numeric_limits<uint32_t>::max()) {
    LOG_WARN("glTF primitive has no valid POSITION attribute, skipping");
    return;
  }
  const uint32_t vertex_count =
      static_cast<uint32_t>(position.accessor->count);

  auto optional_attribute = [&](const char *semantic, int expected_type) {
    GltfAccessorView view = FindAttributeView(gltf, prim, semantic);
    if (!view.HasType(expected_type) ||
        view.accessor->count < vertex_count) {
      return GltfAccessorView{};
    }
    return view;
  };
  const GltfAccessorView normal =
      optional_attribute("NORMAL", TINYGLTF_TYPE_VEC3);
  const GltfAccessorView texcoord =
      optional_attribute("TEXCOORD_0", TINYGLTF_TYPE_VEC2);
  const GltfAccessorView tangent =
      optional_attribute("TANGENT", TINYGLTF_TYPE_VEC4);
  const GltfAccessorView joints =
      optional_attribute("JOINTS_0", TINYGLTF_TYPE_VEC4);
  const GltfAccessorView weights =
      optional_attribute("WEIGHTS_0", TINYGLTF_TYPE_VEC4);
  const GltfAccessorView indices = MakeAccessorView(gltf, prim.indices);
  const bool has_indices = prim.indices >= 0;
  const bool supported_index_type =
      indices &&
      (indices.accessor->componentType ==
           TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE ||
       indices.accessor->componentType ==
           TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT ||
       indices.accessor->componentType ==
           TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT);
  if (has_indices &&
      (!indices.HasType(TINYGLTF_TYPE_SCALAR) || !supported_index_type ||
       indices.accessor->count >
           std::numeric_limits<uint32_t>::max())) {
    LOG_WARN("glTF primitive has invalid indices, skipping");
    return;
  }
  const size_t triangle_index_count =
      has_indices ? indices.accessor->count : position.accessor->count;
  if (triangle_index_count == 0 || triangle_index_count % 3 != 0) {
    LOG_WARN("glTF triangle primitive has an invalid element count, "
             "skipping");
    return;
  }

  // Build vertices
  uint32_t base_vertex = static_cast<uint32_t>(mesh.vertices_.size());
  for (uint32_t v = 0; v < vertex_count; ++v) {
    Mesh::Vertex vertex{};

    // Position
    vertex.position[0] = position.ReadFloat(v, 0);
    vertex.position[1] = position.ReadFloat(v, 1);
    vertex.position[2] = position.ReadFloat(v, 2);
    ExpandBounds(&mesh.bounds_, Vec3(vertex.position[0], vertex.position[1],
                                     vertex.position[2]));

    // Normal
    if (normal) {
      vertex.normal[0] = normal.ReadFloat(v, 0);
      vertex.normal[1] = normal.ReadFloat(v, 1);
      vertex.normal[2] = normal.ReadFloat(v, 2);
    } else {
      vertex.normal[0] = 0.0f;
      vertex.normal[1] = 1.0f;
      vertex.normal[2] = 0.0f;
    }

    // Texcoord
    if (texcoord) {
      vertex.uv[0] = texcoord.ReadFloat(v, 0);
      vertex.uv[1] = texcoord.ReadFloat(v, 1);
    }

    // Tangent
    if (tangent) {
      vertex.tangent[0] = tangent.ReadFloat(v, 0);
      vertex.tangent[1] = tangent.ReadFloat(v, 1);
      vertex.tangent[2] = tangent.ReadFloat(v, 2);
      vertex.tangent[3] = tangent.ReadFloat(v, 3);
    } else {
      // Generate default tangent
      vertex.tangent[0] = 1.0f;
      vertex.tangent[1] = 0.0f;
      vertex.tangent[2] = 0.0f;
      vertex.tangent[3] = 1.0f;
    }

    if (joints) {
      for (size_t component = 0; component < 4; ++component) {
        vertex.joints[component] = joints.ReadUnsigned(v, component);
      }
    }

    if (weights) {
      float weight_sum = 0.0f;
      for (size_t component = 0; component < 4; ++component) {
        vertex.weights[component] = weights.ReadFloat(v, component);
        weight_sum += vertex.weights[component];
      }
      if (weight_sum > 0.0f) {
        for (float &weight : vertex.weights) {
          weight /= weight_sum;
        }
      }
    }

    mesh.vertices_.push_back(vertex);
  }

  // Indices
  if (has_indices) {
    const uint32_t index_count =
        static_cast<uint32_t>(indices.accessor->count);
    const size_t index_begin = mesh.indices_.size();
    bool valid_indices = true;
    for (uint32_t i = 0; i < index_count; ++i) {
      const uint32_t index = indices.ReadUnsigned(i, 0);
      if (index >= vertex_count) {
        valid_indices = false;
        break;
      }
      mesh.indices_.push_back(base_vertex + index);
    }
    if (!valid_indices) {
      mesh.indices_.resize(index_begin);
      mesh.vertices_.resize(base_vertex);
      LOG_WARN("glTF primitive contains an out-of-range index, skipping");
      return;
    }
    submesh.index_count = index_count;
  } else {
    // Non-indexed: generate sequential indices
    uint32_t count = vertex_count;
    for (uint32_t i = 0; i < count; ++i) {
      mesh.indices_.push_back(base_vertex + i);
    }
    submesh.index_count = count;
  }

  if (!normal) {
    GenerateMissingVertexNormals(mesh.vertices_, mesh.indices_,
                                 base_vertex, vertex_count,
                                 submesh.index_count);
  }

  // If no tangent data, compute tangents from position/normal/uv
  if (!tangent && texcoord) {
    GenerateMissingVertexTangents(mesh.vertices_, mesh.indices_,
                                  base_vertex, vertex_count,
                                  submesh.index_count, mesh_index);
  }

  submesh.vertex_offset = base_vertex;
  mesh.sub_meshes_.push_back(submesh);
}

bool ResourceManager::ImportKhronosMeshes(const tinygltf::Model &gltf,
                                           const std::string &resolved_path,
                                           ModelResource *model) {
  // ========== Load meshes ==========
  for (size_t mi = 0; mi < gltf.meshes.size(); ++mi) {
    const auto &gltf_mesh = gltf.meshes[mi];
    Mesh mesh;
    mesh.path_ = resolved_path + "::mesh_" + std::to_string(mi);

    // Collect all vertices and indices across primitives
    for (size_t pi = 0; pi < gltf_mesh.primitives.size(); ++pi) {
      AppendKhronosPrimitive(gltf, gltf_mesh.primitives[pi], mi, pi, mesh);
    }

    if (mesh.sub_meshes_.empty()) {
      LOG_WARN("glTF mesh {} has no loadable triangle primitives", mi);
      continue;
    }
    mesh.loaded_ = true;
    LOG_INFO(
        "glTF mesh loaded: {} ({} vertices, {} indices, {} primitives)",
        gltf_mesh.name.empty() ? "mesh_" + std::to_string(mi) : gltf_mesh.name,
        mesh.GetVertexCount(), mesh.GetIndexCount(), mesh.sub_meshes_.size());
    model->meshes_.push_back(std::move(mesh));
  }

  if (model->meshes_.empty()) {
    LOG_ERROR("glTF model has no meshes: {}", resolved_path);
    return {};
  }

  return true;
}

void ResourceManager::ImportKhronosSceneNodes(const tinygltf::Model &gltf,
                                               ModelResource *model) {
  // ========== Load scene nodes ==========
  model->nodes_.resize(gltf.nodes.size());
  for (size_t node_index = 0; node_index < gltf.nodes.size(); ++node_index) {
    const auto &source = gltf.nodes[node_index];
    auto &destination = model->nodes_[node_index];
    destination.name = source.name.empty()
                           ? "node_" + std::to_string(node_index)
                           : source.name;
    destination.mesh_index = source.mesh;
    destination.skin_index = source.skin;
    destination.transform = ReadNodeTransform(source);
    destination.children.reserve(source.children.size());
    for (int child : source.children) {
      if (child < 0 || child >= static_cast<int>(gltf.nodes.size())) {
        continue;
      }
      destination.children.push_back(static_cast<uint32_t>(child));
      model->nodes_[child].parent_index = static_cast<int32_t>(node_index);
    }
  }

  int scene_index = gltf.defaultScene;
  if (scene_index < 0 && !gltf.scenes.empty()) {
    scene_index = 0;
  }
  if (scene_index >= 0 && scene_index < static_cast<int>(gltf.scenes.size())) {
    for (int root_node : gltf.scenes[scene_index].nodes) {
      if (root_node >= 0 && root_node < static_cast<int>(gltf.nodes.size())) {
        model->scene_root_nodes_.push_back(static_cast<uint32_t>(root_node));
      }
    }
  }

}

void ResourceManager::ImportKhronosSkins(const tinygltf::Model &gltf,
                                         ModelResource *model) {
  // ========== Load skins ==========
  model->skins_.reserve(gltf.skins.size());
  for (size_t skin_index = 0; skin_index < gltf.skins.size(); ++skin_index) {
    const auto &source = gltf.skins[skin_index];
    ModelSkin skin;
    skin.name = source.name.empty() ? "skin_" + std::to_string(skin_index)
                                    : source.name;
    skin.skeleton_root = source.skeleton;
    skin.joints.reserve(source.joints.size());
    for (int joint : source.joints) {
      if (joint >= 0 && joint < static_cast<int>(gltf.nodes.size())) {
        skin.joints.push_back(static_cast<uint32_t>(joint));
      }
    }
    if (source.inverseBindMatrices >= 0 &&
        source.inverseBindMatrices < static_cast<int>(gltf.accessors.size())) {
      if (!ReadMatrixAccessor(gltf, gltf.accessors[source.inverseBindMatrices],
                              &skin.inverse_bind_matrices)) {
        LOG_WARN("Unable to read inverse bind matrices for skin {}", skin.name);
      }
    }
    if (skin.inverse_bind_matrices.size() < skin.joints.size()) {
      skin.inverse_bind_matrices.resize(skin.joints.size(), Mat4(1.0f));
    }
    model->skins_.push_back(std::move(skin));
  }

}

void ResourceManager::AppendKhronosAnimationChannels(
    const tinygltf::Model &gltf, size_t animation_index,
    ModelAnimationClip &clip) {
  const auto &source_animation = gltf.animations[animation_index];
  for (const auto &source_channel : source_animation.channels) {
    if (source_channel.sampler < 0 ||
        source_channel.sampler >=
            static_cast<int>(source_animation.samplers.size()) ||
        source_channel.target_node < 0 ||
        source_channel.target_node >= static_cast<int>(gltf.nodes.size())) {
      continue;
    }
    if (source_channel.target_path != "translation" &&
        source_channel.target_path != "rotation" &&
        source_channel.target_path != "scale") {
      LOG_DEBUG("Ignoring unsupported glTF animation path '{}'",
                source_channel.target_path);
      continue;
    }

    const auto &source_sampler =
        source_animation.samplers[source_channel.sampler];
    if (source_sampler.input < 0 ||
        source_sampler.input >= static_cast<int>(gltf.accessors.size()) ||
        source_sampler.output < 0 ||
        source_sampler.output >= static_cast<int>(gltf.accessors.size())) {
      continue;
    }

    ModelAnimationChannel channel;
    channel.node_index = static_cast<uint32_t>(source_channel.target_node);
    if (source_channel.target_path == "rotation") {
      channel.path = ModelAnimationPath::Rotation;
    } else if (source_channel.target_path == "scale") {
      channel.path = ModelAnimationPath::Scale;
    } else {
      channel.path = ModelAnimationPath::Translation;
    }
    if (source_sampler.interpolation == "STEP") {
      channel.interpolation = AnimationInterpolation::Step;
    } else if (source_sampler.interpolation == "CUBICSPLINE") {
      channel.interpolation = AnimationInterpolation::CubicSpline;
    }

    std::vector<Vec4> output_values;
    if (!ReadScalarAccessor(gltf, gltf.accessors[source_sampler.input],
                            &channel.times) ||
        !ReadVectorAccessor(gltf, gltf.accessors[source_sampler.output],
                            &output_values) ||
        channel.times.empty()) {
      LOG_WARN("Unable to read channel in animation '{}'", clip.name);
      continue;
    }

    if (channel.interpolation == AnimationInterpolation::CubicSpline) {
      if (output_values.size() != channel.times.size() * 3) {
        LOG_WARN("Invalid cubic spline output count in animation '{}'",
                 clip.name);
        continue;
      }
      channel.in_tangents.reserve(channel.times.size());
      channel.values.reserve(channel.times.size());
      channel.out_tangents.reserve(channel.times.size());
      for (size_t i = 0; i < channel.times.size(); ++i) {
        channel.in_tangents.push_back(output_values[i * 3]);
        channel.values.push_back(output_values[i * 3 + 1]);
        channel.out_tangents.push_back(output_values[i * 3 + 2]);
      }
    } else {
      if (output_values.size() != channel.times.size()) {
        LOG_WARN("Animation input/output count mismatch in '{}'", clip.name);
        continue;
      }
      channel.values = std::move(output_values);
    }
    clip.duration = std::max(clip.duration, channel.times.back());
    clip.channels.push_back(std::move(channel));
  }
}

void ResourceManager::ImportKhronosAnimations(const tinygltf::Model &gltf,
                                              ModelResource *model) {
  // ========== Load animations ==========
  model->animations_.reserve(gltf.animations.size());
  for (size_t animation_index = 0; animation_index < gltf.animations.size();
       ++animation_index) {
    const auto &source_animation = gltf.animations[animation_index];
    ModelAnimationClip clip;
    clip.name = source_animation.name.empty()
                    ? "animation_" + std::to_string(animation_index)
                    : source_animation.name;

    AppendKhronosAnimationChannels(gltf, animation_index, clip);


    if (!clip.channels.empty()) {
      model->animations_.push_back(std::move(clip));
    }
  }
}

void ResourceManager::ImportKhronosScene(const tinygltf::Model &gltf,
                                         ModelResource *model) {
  ImportKhronosSceneNodes(gltf, model);

  ImportKhronosSkins(gltf, model);

  ImportKhronosAnimations(gltf, model);


  std::function<void(int, const Mat4 &)> collect_mesh_instances;
  collect_mesh_instances = [&](int node_index, const Mat4 &parent_transform) {
    if (node_index < 0 || node_index >= static_cast<int>(gltf.nodes.size())) {
      return;
    }

    const tinygltf::Node &node = gltf.nodes[node_index];
    const Mat4 world_transform =
        parent_transform * model->nodes_[node_index].transform.ToMatrix();
    if (node.mesh >= 0 && node.mesh < static_cast<int>(model->meshes_.size())) {
      ModelMeshInstance instance;
      instance.mesh_index = static_cast<uint32_t>(node.mesh);
      instance.node_index = static_cast<uint32_t>(node_index);
      instance.skin_index = node.skin;
      instance.transform = world_transform;
      instance.name =
          node.name.empty() ? "node_" + std::to_string(node_index) : node.name;
      model->mesh_instances_.push_back(std::move(instance));
    }

    for (int child_index : node.children) {
      collect_mesh_instances(child_index, world_transform);
    }
  };

  for (uint32_t root_node : model->scene_root_nodes_) {
    collect_mesh_instances(static_cast<int>(root_node), Mat4(1.0f));
  }

  if (model->mesh_instances_.empty()) {
    for (size_t mesh_index = 0; mesh_index < model->meshes_.size();
         ++mesh_index) {
      ModelMeshInstance instance;
      instance.mesh_index = static_cast<uint32_t>(mesh_index);
      instance.name = "mesh_" + std::to_string(mesh_index);
      model->mesh_instances_.push_back(std::move(instance));
    }
  }

  for (const ModelMeshInstance &instance : model->mesh_instances_) {
    if (instance.mesh_index >= model->meshes_.size()) {
      continue;
    }
    const Mesh &mesh = model->meshes_[instance.mesh_index];
    MergeTransformedBounds(&model->bounds_, mesh.GetBounds(),
                           instance.transform);
  }

}

std::unique_ptr<ModelResource>
ResourceManager::ImportKhronosModel(const std::string &resolved_path,
                                    const ResourceLocation &resolution) {
  const std::string extension = LowercaseExtension(resolved_path);
  auto model = std::make_unique<ModelResource>();
  model->path_ = resolved_path;

  // Load glTF file
  tinygltf::TinyGLTF loader;

  // Set image loading callback using stb_image (required for embedded images)
  loader.SetImageLoader(
      [](tinygltf::Image *image, const int image_idx, std::string *err,
         std::string *warn, int req_width, int req_height,
         const unsigned char *bytes, int size, void *user_data) -> bool {
        (void)image_idx;
        (void)req_width;
        (void)req_height;
        (void)user_data;
        (void)warn;
        int w, h, comp;
        unsigned char *data =
            stbi_load_from_memory(bytes, size, &w, &h, &comp, 0);
        if (!data) {
          if (err)
            *err = "stbi_load_from_memory failed: " +
                   std::string(stbi_failure_reason());
          return false;
        }
        image->width = w;
        image->height = h;
        image->component = comp;
        image->image.resize(static_cast<size_t>(w) * h * comp);
        memcpy(image->image.data(), data, image->image.size());
        stbi_image_free(data);
        return true;
      },
      nullptr);

  tinygltf::Model gltf;
  std::string err, warn;

  bool success = false;
  if (extension == ".glb") {
    success = loader.LoadBinaryFromFile(&gltf, &err, &warn, resolved_path);
  } else {
    success = loader.LoadASCIIFromFile(&gltf, &err, &warn, resolved_path);
  }

  if (!warn.empty()) {
    LOG_WARN("glTF warning for {}: {}", resolved_path, warn);
  }

  if (!err.empty()) {
    LOG_ERROR("glTF error for {}: {}", resolved_path, err);
  }

  if (!success) {
    std::string detail = "glTF parse failed for '" + resolved_path + "'";
    if (!err.empty()) {
      detail += ": " + err;
    }
    if (!warn.empty()) {
      detail += " Warning: " + warn;
    }
    SetLastError(AppendResourcePathDiagnostics(detail, resolution));
    LOG_ERROR("Failed to load glTF: {}", resolved_path);
    return {};
  }

  KhronosTextureImport pending_texture_import;
  ImportKhronosTextures(gltf, resolved_path, resolution, model.get(),
                        &pending_texture_import);
  auto &pending_textures = pending_texture_import.textures;
  const auto &pending_texture_cache_keys = pending_texture_import.cache_keys;

  ImportKhronosMaterials(gltf, resolved_path, pending_texture_import,
                         model.get());

  if (!ImportKhronosMeshes(gltf, resolved_path, model.get())) {
    return {};
  }

  ImportKhronosScene(gltf, model.get());

  model->textures_.reserve(pending_textures.size());
  for (size_t i = 0; i < pending_textures.size(); ++i) {
    TextureResourceHandle texture_handle;
    auto cached = textures_.find(pending_texture_cache_keys[i]);
    if (cached != textures_.end() && GetTexture(cached->second)) {
      texture_handle = cached->second;
    } else {
      texture_handle = StoreTextureResource(pending_texture_cache_keys[i],
                                            std::move(pending_textures[i]));
    }
    if (texture_handle.IsValid()) {
      model->textures_.push_back(texture_handle);
    }
  }

  model->loaded_ = true;
  ClearLastError();
  LOG_INFO("glTF model loaded: {} ({} meshes, {} instances, {} materials, "
           "{} textures, {} skins, {} animations)",
           resolved_path, model->meshes_.size(), model->mesh_instances_.size(),
           model->materials_.size(), model->textures_.size(),
           model->skins_.size(), model->animations_.size());

  return model;
}

ModelResourceHandle ResourceManager::LoadModel(const std::string &path) {
  ClearLastError();
  const ResourceLocation resolution = Locate(path);
  if (!resolution.IsValid()) {
    SetLastError(ResourceLocator::Describe(resolution));
    return {};
  }
  const std::string resolved_path = PathToUtf8(resolution.physical_path);
  const std::string extension = LowercaseExtension(resolved_path);
  const detail::ModelImporterDescriptor *importer =
      detail::FindModelImporter(extension);
  if (!importer) {
    SetLastError("Unsupported model format '" + extension + "' for '" + path +
                 "' (supported: " + detail::SupportedModelExtensions() + ")");
    return {};
  }

  auto cached = models_.find(resolved_path);
  if (cached != models_.end()) {
    LOG_DEBUG("Model cache hit: {}", resolved_path);
    return cached->second;
  }

  std::unique_ptr<ModelResource> model;
  if (importer->backend == detail::ModelImporterBackend::GLTF) {
    model = ImportKhronosModel(resolved_path, resolution);
  } else if (importer->backend == detail::ModelImporterBackend::FBX) {
    model = ImportFilmboxModel(resolved_path, resolution);
  }
  if (!model) {
    SetLastError(AppendResourcePathDiagnostics(last_error_, resolution));
    return {};
  }
  ClearLastError();
  return StoreModelResource(resolved_path, std::move(model));
}

bool ResourceManager::AssignPreparedModelTextures(
    ResourceManager &staging,
    const std::vector<TextureResourceHandle> &staged_textures,
    PreparedModel &prepared) const {
  prepared.model_texture_indices_.reserve(staged_textures.size());

  for (TextureResourceHandle staged_texture : staged_textures) {
    auto existing = std::find_if(
        prepared.textures_.begin(), prepared.textures_.end(),
        [staged_texture](const PreparedModel::PreparedTexture &entry) {
          return entry.staging_handle == staged_texture;
        });
    if (existing != prepared.textures_.end()) {
      prepared.model_texture_indices_.push_back(
          static_cast<size_t>(
              std::distance(prepared.textures_.begin(), existing)));
      continue;
    }
    if (!staged_texture.IsValid() ||
        staged_texture.id.index >= staging.texture_slots_.size()) {
      prepared.error_ = "Prepared model referenced an invalid texture handle";
      prepared.model_.reset();
      prepared.textures_.clear();
      prepared.model_texture_indices_.clear();
      return false;
    }
    auto &texture_slot = staging.texture_slots_[staged_texture.id.index];
    if (!texture_slot.resource ||
        texture_slot.generation != staged_texture.id.generation) {
      prepared.error_ =
          "Prepared model texture became invalid in staging storage";
      prepared.model_.reset();
      prepared.textures_.clear();
      prepared.model_texture_indices_.clear();
      return false;
    }

    std::string texture_cache_key;
    for (const auto &[cache_key, handle] : staging.textures_) {
      if (handle == staged_texture) {
        texture_cache_key = cache_key;
        break;
      }
    }
    if (texture_cache_key.empty()) {
      prepared.error_ = "Prepared model texture has no staging cache key";
      prepared.model_.reset();
      prepared.textures_.clear();
      prepared.model_texture_indices_.clear();
      return false;
    }

    prepared.textures_.push_back({
        .staging_handle = staged_texture,
        .cache_key = std::move(texture_cache_key),
        .texture = std::move(texture_slot.resource),
    });
    prepared.model_texture_indices_.push_back(prepared.textures_.size() - 1u);
  }
  return true;
}

PreparedModel ResourceManager::PrepareModel(const std::string &path) const {
  PreparedModel prepared;
  if (!locator_) {
    prepared.error_ = "ResourceManager has no ResourceLocator";
    return prepared;
  }

  // The staging manager owns every cache touched by the importer. A null
  // device keeps decoded textures in CPU memory and prevents worker-thread RHI
  // calls.
  ResourceManager staging(nullptr, *locator_);
  staging.defer_gpu_uploads_ = true;
  const ModelResourceHandle staged_handle = staging.LoadModel(path);
  if (!staged_handle.IsValid()) {
    prepared.error_ = staging.GetLastError();
    return prepared;
  }
  if (staged_handle.id.index >= staging.model_slots_.size()) {
    prepared.error_ = "Prepared model handle resolved outside staging storage";
    return prepared;
  }

  auto &model_slot = staging.model_slots_[staged_handle.id.index];
  if (!model_slot.resource ||
      model_slot.generation != staged_handle.id.generation) {
    prepared.error_ = "Prepared model handle became invalid in staging";
    return prepared;
  }

  prepared.cache_key_ = model_slot.resource->GetPath();
  const std::vector<TextureResourceHandle> staged_textures =
      model_slot.resource->textures_;
  prepared.model_ = std::move(model_slot.resource);
  prepared.model_->textures_.clear();
  if (!AssignPreparedModelTextures(staging, staged_textures, prepared)) {
    return prepared;
  }

  return prepared;
}

ResourceManager::PreparedTextureUploadStatus
ResourceManager::UploadPreparedTexture(
    Texture *texture, std::unique_ptr<IRHITextureUpload> *upload) {
  if (!texture || !upload) {
    SetLastError("Cannot upload a null prepared texture");
    return PreparedTextureUploadStatus::Failed;
  }
  if (texture->rhi_texture_ && texture->rhi_sampler_) {
    texture->loaded_ = true;
    return PreparedTextureUploadStatus::Complete;
  }
  if (!device_) {
    texture->loaded_ =
        !texture->prepared_mips_.empty() || !texture->pixel_data_.empty();
    if (!texture->loaded_) {
      SetLastError("CPU-only prepared texture has no decoded pixels: " +
                   texture->GetPath());
    }
    return texture->loaded_ ? PreparedTextureUploadStatus::Complete
                            : PreparedTextureUploadStatus::Failed;
  }

  const size_t expected_size =
      static_cast<size_t>(texture->info_.width) * texture->info_.height * 4u;
  if (texture->prepared_mips_.empty() &&
      (texture->pixel_data_.size() < expected_size || expected_size == 0u)) {
    SetLastError("Prepared texture has invalid decoded pixels: " +
                 texture->GetPath());
    return PreparedTextureUploadStatus::Failed;
  }
  const bool srgb = texture->mip_semantic_ == TextureMipSemantic::Srgb;
  const TextureUploadFormatChoice upload_format =
      ChooseTextureUploadFormat(device_, srgb);
  if (!upload_format.supported) {
    SetLastError("No sampled uploadable texture format for prepared image '" +
                 texture->GetPath() + "'");
    return PreparedTextureUploadStatus::Failed;
  }

  if (texture->prepared_mips_.empty()) {
    texture->prepared_mips_ = BuildTextureMipChainRGBA8(
        texture->pixel_data_.data(), texture->pixel_data_.size(),
        texture->info_.width, texture->info_.height, texture->mip_semantic_);
    if (texture->prepared_mips_.empty()) {
      SetLastError("Failed to build mip chain for prepared texture: " +
                   texture->GetPath());
      return PreparedTextureUploadStatus::Failed;
    }
  }

  if (!*upload) {
    const RHITextureDataDesc desc = DescribeRgba8TextureMipChain(
        texture->prepared_mips_, upload_format.selected_format);
    *upload = BeginRHITextureUpload(device_, desc);
    if (!*upload) {
      SetLastError("Failed to begin prepared texture upload: " +
                   texture->GetPath());
      return PreparedTextureUploadStatus::Failed;
    }
  }

  switch ((*upload)->Poll()) {
  case RHITextureUploadStatus::InProgress:
    return PreparedTextureUploadStatus::InProgress;
  case RHITextureUploadStatus::Failed:
    upload->reset();
    SetLastError("Prepared texture upload failed: " + texture->GetPath());
    return PreparedTextureUploadStatus::Failed;
  case RHITextureUploadStatus::Complete:
    texture->rhi_texture_ = (*upload)->TakeTexture();
    upload->reset();
    break;
  }
  if (!texture->rhi_texture_ || !texture->rhi_texture_->IsValid()) {
    SetLastError("Prepared texture upload completed without a valid texture: " +
                 texture->GetPath());
    return PreparedTextureUploadStatus::Failed;
  }
  texture->info_.mip_levels =
      static_cast<uint32_t>(texture->prepared_mips_.size());

  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Linear;
  sampler_desc.mag_filter = RHISamplerFilter::Linear;
  sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
  sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
  sampler_desc.max_anisotropy = kDefaultTextureAnisotropy;
  sampler_desc.max_lod =
      static_cast<float>(std::max(1u, texture->info_.mip_levels) - 1u);
  texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
  texture->loaded_ = texture->rhi_texture_ && texture->rhi_sampler_;
  if (!texture->loaded_) {
    SetLastError("Failed to upload prepared texture: " + texture->GetPath());
    return PreparedTextureUploadStatus::Failed;
  }
  texture->pixel_data_.clear();
  texture->pixel_data_.shrink_to_fit();
  texture->prepared_mips_.clear();
  texture->prepared_mips_.shrink_to_fit();
  return PreparedTextureUploadStatus::Complete;
}

PreparedModelCommitResult ResourceManager::CommitPreparedModelStep(
    PreparedModel *prepared, size_t max_texture_uploads,
    size_t max_pending_uploads) {
  PreparedModelCommitResult result;
  ClearLastError();
  if (!prepared || !prepared->IsValid()) {
    SetLastError(!prepared || prepared->error_.empty()
                     ? "Cannot commit an invalid prepared model"
                     : prepared->error_);
    return result;
  }
  result.total_textures = prepared->textures_.size();
  result.committed_textures = prepared->committed_texture_count_;

  if (prepared->commit_owner_ && prepared->commit_owner_ != this) {
    SetLastError(
        "Prepared model commit must continue on the original ResourceManager");
    return result;
  }
  prepared->commit_owner_ = this;

  auto cached_model = models_.find(prepared->cache_key_);
  if (cached_model != models_.end() && GetModel(cached_model->second)) {
    result.status = PreparedModelCommitStatus::Complete;
    result.model = cached_model->second;
    result.committed_textures = result.total_textures;
    return result;
  }

  if (prepared->committed_textures_.empty()) {
    prepared->committed_textures_.resize(prepared->textures_.size());
  }
  size_t pending_uploads = static_cast<size_t>(std::count_if(
      prepared->textures_.begin(), prepared->textures_.end(),
      [](const auto &entry) { return entry.upload != nullptr; }));
  for (size_t i = 0; i < prepared->textures_.size(); ++i) {
    if (prepared->committed_textures_[i].IsValid()) {
      continue;
    }
    auto &entry = prepared->textures_[i];
    const bool was_pending = entry.upload != nullptr;
    auto cached = textures_.find(entry.cache_key);
    if (was_pending || cached == textures_.end() || !GetTexture(cached->second)) {
      if (!was_pending && (result.started_uploads >= max_texture_uploads ||
                           pending_uploads >= max_pending_uploads)) {
        continue;
      }
      const PreparedTextureUploadStatus upload_status =
          UploadPreparedTexture(entry.texture.get(), &entry.upload);
      if (!was_pending) {
        ++result.started_uploads;
      }
      if (upload_status == PreparedTextureUploadStatus::InProgress) {
        if (!was_pending) {
          ++pending_uploads;
        }
        continue;
      }
      if (upload_status == PreparedTextureUploadStatus::Failed) {
        return result;
      }
      if (was_pending) {
        --pending_uploads;
      }
    }

    if (cached != textures_.end() && GetTexture(cached->second)) {
      // A different model may have published the same texture while this
      // ticket was in flight. Keep its cache entry and retire our own copy.
      prepared->committed_textures_[i] = cached->second;
    } else {
      prepared->committed_textures_[i] = StoreTextureResource(
          entry.cache_key, std::move(entry.texture));
    }
    if (!prepared->committed_textures_[i].IsValid()) {
      SetLastError("Failed to publish prepared texture cache entry");
      return result;
    }
    entry.texture.reset();
    result.committed_textures = ++prepared->committed_texture_count_;
  }

  if (result.committed_textures < prepared->textures_.size()) {
    result.status = PreparedModelCommitStatus::InProgress;
    return result;
  }

  prepared->model_->textures_.reserve(
      prepared->model_texture_indices_.size());
  for (size_t texture_index : prepared->model_texture_indices_) {
    if (texture_index >= prepared->committed_textures_.size()) {
      SetLastError("Prepared model texture mapping is out of range");
      return result;
    }
    prepared->model_->textures_.push_back(
        prepared->committed_textures_[texture_index]);
  }

  ClearLastError();
  result.model = StoreModelResource(prepared->cache_key_,
                                    std::move(prepared->model_));
  result.status = result.model.IsValid()
                      ? PreparedModelCommitStatus::Complete
                      : PreparedModelCommitStatus::Failed;
  if (!result.model.IsValid()) {
    SetLastError("Failed to publish prepared model cache entry");
  }
  return result;
}

ModelResourceHandle
ResourceManager::CommitPreparedModel(PreparedModel prepared) {
  while (true) {
    const PreparedModelCommitResult result = CommitPreparedModelStep(
        &prepared, std::numeric_limits<size_t>::max());
    if (result.status == PreparedModelCommitStatus::Complete) {
      return result.model;
    }
    if (result.status == PreparedModelCommitStatus::Failed) {
      return {};
    }
    std::this_thread::yield();
  }
}

MeshResourceHandle
ResourceManager::CreateProceduralMesh(PrimitiveMeshType type) {
  const std::string name(ToString(type));
  // Check cache first
  auto it = primitive_meshes_.find(type);
  if (it != primitive_meshes_.end()) {
    LOG_DEBUG("Procedural mesh cache hit: {}", name);
    return it->second;
  }

  std::unique_ptr<Mesh> mesh;
  switch (type) {
  case PrimitiveMeshType::Cube:
    mesh = CreateCube();
    break;
  case PrimitiveMeshType::Sphere:
    mesh = CreateSphere();
    break;
  case PrimitiveMeshType::Icosphere:
    mesh = CreateIcosphere();
    break;
  case PrimitiveMeshType::Capsule:
    mesh = CreateCapsule();
    break;
  case PrimitiveMeshType::Quad:
    mesh = CreateQuad();
    break;
  case PrimitiveMeshType::Cylinder:
    mesh = CreateCylinder();
    break;
  case PrimitiveMeshType::Cone:
    mesh = CreateCone();
    break;
  }

  if (mesh) {
    LOG_INFO("Procedural mesh created: {} ({} vertices, {} indices)", name,
             mesh->GetVertexCount(), mesh->GetIndexCount());
    const MeshResourceHandle handle =
        StoreMeshResource("procedural:" + name, std::move(mesh));
    primitive_meshes_[type] = handle;
    return handle;
  }

  return {};
}

MeshResourceHandle
ResourceManager::CreateProceduralMesh(std::string_view name) {
  const auto type = ParsePrimitiveMeshType(name);
  if (!type) {
    LOG_WARN("Unknown procedural mesh type: {}", name);
    return {};
  }
  return CreateProceduralMesh(*type);
}

void ResourceManager::ClearCache() {
  textures_.clear();
  meshes_.clear();
  primitive_meshes_.clear();
  models_.clear();
  environment_maps_.clear();
  model_slots_.clear();
  environment_map_slots_.clear();
  texture_slots_.clear();
  mesh_slots_.clear();
  LOG_INFO("Resource cache cleared");
}

// ========== IBL Environment Map Loading ==========

bool ResourceManager::LoadEnvironmentMap(const std::string &path,
                                         uint32_t cube_face_size,
                                         const Texture *&out_irradiance,
                                         const Texture *&out_prefiltered,
                                         const Texture *&out_brdf_lut) {
  out_irradiance = nullptr;
  out_prefiltered = nullptr;
  out_brdf_lut = nullptr;

  const EnvironmentMapResourceHandle environment_handle =
      LoadEnvironmentMap(path, cube_face_size);
  const EnvironmentMap *environment = GetEnvironmentMap(environment_handle);
  if (!environment || !environment->IsLoaded()) {
    return false;
  }

  out_irradiance = environment->GetIrradiance();
  out_prefiltered = environment->GetPrefiltered();
  out_brdf_lut = environment->GetBRDFLUT();
  return out_irradiance && out_prefiltered && out_brdf_lut;
}

EnvironmentMapResourceHandle
ResourceManager::LoadEnvironmentMap(const std::string &path,
                                    uint32_t cube_face_size) {
  ClearLastError();
  const ResourceLocation resolution = Locate(path);
  if (!resolution.IsValid()) {
    SetLastError(ResourceLocator::Describe(resolution));
    return {};
  }
  const std::string resolved_path = PathToUtf8(resolution.physical_path);
  const std::string cache_key =
      resolved_path + "::" + std::to_string(cube_face_size);
  auto cached = environment_maps_.find(cache_key);
  if (cached != environment_maps_.end()) {
    LOG_DEBUG("Environment map cache hit: {}", cache_key);
    return cached->second;
  }

  LOG_INFO("Loading HDR environment map: {} (cube face size={})", resolved_path,
           cube_face_size);

  int hdr_width = 0;
  int hdr_height = 0;
  std::vector<float> hdr_pixels;
  if (!LoadFloatImageRGBA(resolved_path, &hdr_pixels, &hdr_width,
                          &hdr_height)) {
    if (last_error_.empty()) {
      SetLastError("Failed to load HDR/EXR environment map: " + resolved_path);
    }
    SetLastError(AppendResourcePathDiagnostics(last_error_, resolution));
    LOG_ERROR("Failed to load HDR/EXR environment map: {}", resolved_path);
    return {};
  }
  LOG_INFO("HDR environment loaded: {}x{}, 4 channels", hdr_width, hdr_height);

  RHIEnvironmentIBLBakeResult bake_result;
  const ResourceMount *engine_mount = locator_->FindMount("engine");
  if (!engine_mount) {
    SetLastError("Required engine:// resource mount is unavailable");
    return {};
  }
  const std::string engine_shader_directory =
      PathToUtf8(engine_mount->root / "shaders");
  bool baked =
      BakeEnvironmentIBL(device_, engine_shader_directory, hdr_pixels.data(),
                         hdr_width, hdr_height, cube_face_size, &bake_result);
  if (!baked) {
    SetLastError(AppendResourcePathDiagnostics(
        "Failed to bake IBL textures for environment map: " + resolved_path,
        resolution));
    LOG_ERROR("Failed to bake IBL textures: {}", resolved_path);
    return {};
  }

  auto environment =
      BuildEnvironmentMap(resolved_path, cube_face_size, bake_result);

  LOG_INFO("Environment map loaded and IBL textures generated successfully");
  return StoreEnvironmentMapResource(cache_key, std::move(environment));
}

// Private implementation methods

std::unique_ptr<IRHISampler> ResourceManager::CreateDefaultTextureSampler(
    uint32_t mip_levels) {
  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Linear;
  sampler_desc.mag_filter = RHISamplerFilter::Linear;
  sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
  sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
  sampler_desc.max_anisotropy = kDefaultTextureAnisotropy;
  sampler_desc.max_lod =
      static_cast<float>(std::max(1u, mip_levels) - 1u);
  return CreateRHISampler(device_, sampler_desc);
}

bool ResourceManager::UploadRgba8Texture(
    Texture &texture, const uint8_t *pixels, const std::string &path,
    TextureMipSemantic semantic) {
  const bool srgb = semantic == TextureMipSemantic::Srgb;
  const TextureUploadFormatChoice upload_format =
      ChooseTextureUploadFormat(device_, srgb);
  if (!upload_format.supported) {
    SetLastError(
        "No sampled uploadable R8G8B8A8 texture format is supported for "
        "image '" +
        path + "' (" +
        DescribeTextureUploadFormatChoice(device_, upload_format) + ")");
    LOG_ERROR("No sampled uploadable R8G8B8A8 texture format is supported for "
              "{} ({})",
              path, DescribeTextureUploadFormatChoice(device_, upload_format));
    return false;
  }
  if (upload_format.used_fallback) {
    LOG_WARN("Falling back texture upload format for {} from {} to {}", path,
             RHIFormatName(upload_format.requested_format),
             RHIFormatName(upload_format.selected_format));
  }

  texture.rhi_texture_ = CreateRgba8TextureWithMipChain(
      device_, pixels,
      static_cast<size_t>(texture.info_.width) * texture.info_.height * 4u,
      texture.info_.width, texture.info_.height,
      upload_format.selected_format, semantic, &texture.info_.mip_levels);

  // Create a sampler for this texture
  texture.rhi_sampler_ =
      CreateDefaultTextureSampler(texture.info_.mip_levels);

  texture.loaded_ = texture.rhi_texture_ && texture.rhi_sampler_;
  if (!texture.loaded_) {
    SetLastError("Failed to create GPU texture for image: " + path);
    return false;
  }
  return true;
}

std::unique_ptr<EnvironmentMap> ResourceManager::BuildEnvironmentMap(
    const std::string &resolved_path, uint32_t cube_face_size,
    RHIEnvironmentIBLBakeResult &bake_result) {
  auto skybox_texture = std::make_unique<Texture>();
  skybox_texture->path_ = resolved_path + "::skybox";
  skybox_texture->info_.width = bake_result.skybox_size;
  skybox_texture->info_.height = bake_result.skybox_size;
  skybox_texture->info_.channels = 4;
  skybox_texture->rhi_texture_ = std::move(bake_result.skybox_texture);
  skybox_texture->rhi_sampler_ = std::move(bake_result.skybox_sampler);
  skybox_texture->loaded_ = true;

  auto irradiance_texture = std::make_unique<Texture>();
  irradiance_texture->path_ = resolved_path + "::irradiance";
  irradiance_texture->info_.width = bake_result.irradiance_size;
  irradiance_texture->info_.height = bake_result.irradiance_size;
  irradiance_texture->info_.channels = 4;
  irradiance_texture->rhi_texture_ = std::move(bake_result.irradiance_texture);
  irradiance_texture->rhi_sampler_ = std::move(bake_result.irradiance_sampler);
  irradiance_texture->loaded_ = true;

  auto prefiltered_texture = std::make_unique<Texture>();
  prefiltered_texture->path_ = resolved_path + "::prefiltered";
  prefiltered_texture->info_.width = bake_result.prefiltered_size;
  prefiltered_texture->info_.height = bake_result.prefiltered_size;
  prefiltered_texture->info_.channels = 4;
  prefiltered_texture->rhi_texture_ =
      std::move(bake_result.prefiltered_texture);
  prefiltered_texture->rhi_sampler_ =
      std::move(bake_result.prefiltered_sampler);
  prefiltered_texture->loaded_ = true;

  auto lut_texture = std::make_unique<Texture>();
  lut_texture->path_ = resolved_path + "::brdf_lut";
  lut_texture->info_.width = bake_result.brdf_lut_size;
  lut_texture->info_.height = bake_result.brdf_lut_size;
  lut_texture->info_.channels = 2;
  lut_texture->rhi_texture_ = std::move(bake_result.brdf_lut_texture);
  lut_texture->rhi_sampler_ = std::move(bake_result.brdf_lut_sampler);
  lut_texture->loaded_ = true;

  auto environment = std::make_unique<EnvironmentMap>();
  environment->path_ = resolved_path;
  environment->cube_face_size_ = cube_face_size;
  environment->skybox_ = std::move(skybox_texture);
  environment->irradiance_ = std::move(irradiance_texture);
  environment->prefiltered_ = std::move(prefiltered_texture);
  environment->brdf_lut_ = std::move(lut_texture);
  environment->loaded_ = true;
  return environment;
}


std::unique_ptr<Texture>
ResourceManager::LoadTextureFromFile(const std::string &path,
                                     TextureMipSemantic semantic) {
  const bool srgb = semantic == TextureMipSemantic::Srgb;
  const std::string extension = LowercaseExtension(path);
  if (extension == ".exr") {
    return LoadEXRTextureFromFile(path);
  }
  if (extension == ".ktx2") {
    return LoadKTX2TextureFromFile(path);
  }

  int width = 0, height = 0, channels = 0;

  // Load image using stb_image
  stbi_uc *pixels =
      stbi_load(path.c_str(), &width, &height, &channels, 4); // Force RGBA
  if (!pixels) {
    SetLastError("Failed to load image '" + path + "': " +
                 (stbi_failure_reason() ? stbi_failure_reason()
                                        : "unknown stb_image error"));
    LOG_ERROR("Failed to load image: {} - {}", path, stbi_failure_reason());
    return nullptr;
  }

  auto texture = std::make_unique<Texture>();
  texture->path_ = path;
  texture->info_.width = static_cast<uint32_t>(width);
  texture->info_.height = static_cast<uint32_t>(height);
  texture->info_.channels = 4; // We forced RGBA
  texture->mip_semantic_ = semantic;
  if (defer_gpu_uploads_) {
    const size_t pixel_count =
        static_cast<size_t>(texture->info_.width) * texture->info_.height * 4u;
    texture->prepared_mips_ = BuildTextureMipChainRGBA8(
        pixels, pixel_count, texture->info_.width, texture->info_.height,
        semantic);
    texture->info_.mip_levels =
        static_cast<uint32_t>(texture->prepared_mips_.size());
    texture->loaded_ = !texture->prepared_mips_.empty();
    stbi_image_free(pixels);
    return texture->loaded_ ? std::move(texture) : nullptr;
  }

  const bool uploaded =
      UploadRgba8Texture(*texture, pixels, path, semantic);
  stbi_image_free(pixels);
  if (!uploaded) {
    return nullptr;
  }

  return texture;
}

std::unique_ptr<Texture>
ResourceManager::LoadTextureFromMemory(const uint8_t *data, size_t size,
                                       const std::string &cache_path,
                                       TextureMipSemantic semantic) {
  const bool srgb = semantic == TextureMipSemantic::Srgb;
  if (!data || size == 0 || size > static_cast<size_t>(INT_MAX)) {
    SetLastError("Invalid embedded texture data: " + cache_path);
    return nullptr;
  }
  int width = 0;
  int height = 0;
  int channels = 0;
  stbi_uc *pixels = stbi_load_from_memory(data, static_cast<int>(size), &width,
                                          &height, &channels, 4);
  if (!pixels) {
    SetLastError("Failed to decode embedded image '" + cache_path + "': " +
                 (stbi_failure_reason() ? stbi_failure_reason() : "unknown"));
    return nullptr;
  }

  auto texture = std::make_unique<Texture>();
  texture->path_ = cache_path;
  texture->info_.width = static_cast<uint32_t>(width);
  texture->info_.height = static_cast<uint32_t>(height);
  texture->info_.channels = 4;
  texture->mip_semantic_ = semantic;
  if (defer_gpu_uploads_) {
    const size_t pixel_count =
        static_cast<size_t>(texture->info_.width) * texture->info_.height * 4u;
    texture->prepared_mips_ = BuildTextureMipChainRGBA8(
        pixels, pixel_count, texture->info_.width, texture->info_.height,
        semantic);
    texture->info_.mip_levels =
        static_cast<uint32_t>(texture->prepared_mips_.size());
    texture->loaded_ = !texture->prepared_mips_.empty();
    stbi_image_free(pixels);
    return texture->loaded_ ? std::move(texture) : nullptr;
  }
  const TextureUploadFormatChoice upload_format =
      ChooseTextureUploadFormat(device_, srgb);
  if (!upload_format.supported) {
    stbi_image_free(pixels);
    SetLastError("No sampled uploadable texture format for embedded image '" +
                 cache_path + "'");
    return nullptr;
  }
  texture->rhi_texture_ = CreateRgba8TextureWithMipChain(
      device_, pixels,
      static_cast<size_t>(texture->info_.width) * texture->info_.height * 4u,
      texture->info_.width, texture->info_.height,
      upload_format.selected_format, semantic, &texture->info_.mip_levels);
  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Linear;
  sampler_desc.mag_filter = RHISamplerFilter::Linear;
  sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
  sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
  sampler_desc.max_anisotropy = kDefaultTextureAnisotropy;
  sampler_desc.max_lod =
      static_cast<float>(std::max(1u, texture->info_.mip_levels) - 1u);
  texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
  stbi_image_free(pixels);
  texture->loaded_ = texture->rhi_texture_ && texture->rhi_sampler_;
  if (!texture->loaded_) {
    SetLastError("Failed to create GPU texture for embedded image: " +
                 cache_path);
    return nullptr;
  }
  return texture;
}

bool ResourceManager::ResolveFloatTextureUploadFormat(
    const std::string &path, TextureUploadFormatChoice *out) {
  *out = ChooseFloatTextureUploadFormat(device_);
  if (!out->supported) {
    SetLastError("No sampled uploadable floating-point RGBA texture format is "
                 "supported for EXR/HDR image '" +
                 path + "' (" +
                 DescribeTextureUploadFormatChoice(device_, *out) +
                 ")");
    LOG_ERROR("No sampled uploadable floating-point RGBA texture format is "
              "supported for EXR/HDR image {} ({})",
              path, DescribeTextureUploadFormatChoice(device_, *out));
    return false;
  }
  if (out->used_fallback) {
    LOG_WARN("Falling back EXR/HDR texture upload format for {} from {} to {}",
             path, RHIFormatName(out->requested_format),
             RHIFormatName(out->selected_format));
  }
  return true;
}

void ResourceManager::CreateTextureGpuResources(Texture *texture,
                                                RHIFormat format,
                                                const void *upload_pixels) {
  texture->rhi_texture_ = CreateRHITexture(
      device_, texture->info_.width, texture->info_.height,
      format, RHITextureUsage::Sampled, upload_pixels);

  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Linear;
  sampler_desc.mag_filter = RHISamplerFilter::Linear;
  sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
  sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
  sampler_desc.max_anisotropy = 1.0f;
  texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
}

std::unique_ptr<Texture>
ResourceManager::LoadEXRTextureFromFile(const std::string &path) {
  int width = 0;
  int height = 0;
  std::vector<float> pixels;
  if (!LoadFloatImageRGBA(path, &pixels, &width, &height)) {
    if (last_error_.empty()) {
      SetLastError("Failed to load EXR/HDR image: " + path);
    }
    return nullptr;
  }

  auto texture = std::make_unique<Texture>();
  texture->path_ = path;
  texture->info_.width = static_cast<uint32_t>(width);
  texture->info_.height = static_cast<uint32_t>(height);
  texture->info_.channels = 4;

  TextureUploadFormatChoice upload_format;
  if (!ResolveFloatTextureUploadFormat(path, &upload_format)) {
    return nullptr;
  }

  std::vector<uint16_t> half_pixels;
  const void *upload_pixels = pixels.data();
  if (upload_format.selected_format == RHIFormat::R16G16B16A16_SFLOAT) {
    half_pixels = ConvertFloatRGBA32ToFloatRGBA16(pixels);
    upload_pixels = half_pixels.data();
  }

  CreateTextureGpuResources(texture.get(), upload_format.selected_format,
                            upload_pixels);

  texture->loaded_ = texture->rhi_texture_ && texture->rhi_sampler_;
  if (!texture->loaded_) {
    SetLastError("Failed to create GPU texture for EXR/HDR image: " + path);
    return nullptr;
  }
  return texture;
}

namespace {

KTX_error_code AppendKTX2Subresources(RHITextureDataDesc& desc,
                                      ktxTexture* base_texture,
                                      uint32_t num_faces,
                                      uint32_t layer_count,
                                      const uint8_t* data) {
  for (uint32_t level = 0; level < desc.mip_levels; ++level) {
    const uint32_t mip_width = std::max(1u, desc.width >> level);
    const uint32_t mip_height = std::max(1u, desc.height >> level);
    const ktx_size_t image_size = ktxTexture_GetImageSize(base_texture, level);
    for (uint32_t layer = 0; layer < layer_count; ++layer) {
      for (uint32_t face = 0; face < num_faces; ++face) {
        ktx_size_t offset = 0;
        const KTX_error_code result = ktxTexture_GetImageOffset(
            base_texture, level, layer, face, &offset);
        if (result != KTX_SUCCESS) return result;

        RHITextureSubresourceData subresource;
        subresource.data = data + offset;
        subresource.data_size = image_size;
        subresource.width = mip_width;
        subresource.height = mip_height;
        subresource.depth = 1;
        subresource.mip_level = level;
        subresource.array_layer = layer * num_faces + face;
        desc.subresources.push_back(subresource);
      }
    }
  }
  return KTX_SUCCESS;
}

}  // namespace

bool ResourceManager::ResolveKTX2UploadFormat(
    uint32_t vk_format, uint32_t base_depth, uint32_t num_faces,
    uint32_t num_layers, const std::string &path, RHIFormat *format,
    uint32_t *layer_count) {
  if (!TextureFormatFromVkFormat(vk_format, format)) {
    SetLastError("Unsupported KTX2 vkFormat " +
                 std::to_string(vk_format) + " in " + path);
    LOG_ERROR("Unsupported KTX2 vkFormat {} in {}", vk_format,
              path);
    return false;
  }
  const TextureUploadFormatChoice upload_format =
      ChooseKTX2UploadFormat(device_, *format);
  if (!upload_format.supported) {
    SetLastError(
        "KTX2 format " +
        std::string(RHIFormatName(upload_format.requested_format)) +
        " is not supported for sampled uploads by this RHI device for " + path +
        " (" + DescribeTextureUploadFormatChoice(device_, upload_format) + ")");
    LOG_ERROR("KTX2 format {} is not supported for sampled uploads by this RHI "
              "device for {} ({})",
              RHIFormatName(upload_format.requested_format), path,
              DescribeTextureUploadFormatChoice(device_, upload_format));
    return false;
  }
  if (upload_format.used_fallback) {
    LOG_WARN("Falling back KTX2 texture upload format for {} from {} to {}",
             path, RHIFormatName(upload_format.requested_format),
             RHIFormatName(upload_format.selected_format));
    *format = upload_format.selected_format;
  }
  if (base_depth > 1) {
    SetLastError("3D KTX2 textures are not supported yet: " + path);
    LOG_ERROR("3D KTX2 textures are not supported yet: {}", path);
    return false;
  }
  if (num_faces != 1 && num_faces != 6) {
    SetLastError("Unsupported KTX2 face count " +
                 std::to_string(num_faces) + " in " + path);
    LOG_ERROR("Unsupported KTX2 face count {} in {}", num_faces,
              path);
    return false;
  }

  *layer_count = std::max(1u, num_layers);
  if (num_faces == 6 && *layer_count != 1) {
    SetLastError("Cube-map array KTX2 textures are not supported yet: " + path);
    LOG_ERROR("Cube-map array KTX2 textures are not supported yet: {}", path);
    return false;
  }
  return true;
}

bool ResourceManager::ValidateKTX2TextureOrientation(
    const ktxTexture2 &texture, const std::string &path) {
  // Leisure's canonical sampled-texture convention is S right, T down. KTX
  // metadata describes logical orientation, but block-compressed payloads
  // cannot be flipped in place without a decode/re-encode path. Reject a
  // non-canonical asset explicitly instead of applying backend-specific UV or
  // cube-face fixes that would diverge across D3D12, Vulkan, and Metal.
  if (texture.orientation.x == KTX_ORIENT_X_RIGHT &&
      (texture.numDimensions < 2 ||
       texture.orientation.y == KTX_ORIENT_Y_DOWN)) {
    return true;
  }
  const std::string orientation =
      std::string("S=") + static_cast<char>(texture.orientation.x) +
      ",T=" + static_cast<char>(texture.orientation.y);
  SetLastError("Unsupported KTX2 orientation " + orientation + " in " + path +
               "; Leisure requires S=r,T=d");
  LOG_ERROR("Unsupported KTX2 orientation {} in {}; expected S=r,T=d",
            orientation, path);
  return false;
}

bool ResourceManager::TranscodeKTX2Texture(ktxTexture2 *texture,
                                           const std::string &path) {
  if (!ktxTexture2_NeedsTranscoding(texture)) {
    return true;
  }
  const KTX2TranscodeTargetChoice target = ChooseKTX2TranscodeTarget(device_);
  if (!target.supported) {
    SetLastError("No sampled uploadable KTX2 transcode target is supported "
                 "for " + path + " (" +
                 DescribeRGBA32KTXFallbackFeatureState(device_) + ")");
    LOG_ERROR("No sampled uploadable KTX2 transcode target is supported "
              "for {} ({})",
              path, DescribeRGBA32KTXFallbackFeatureState(device_));
    return false;
  }
  LOG_INFO("Transcoding KTX2 texture {} to {}", path, target.name);
  const KTX_error_code result = ktxTexture2_TranscodeBasis(
      texture, ToKTXTranscodeFormat(target.target), 0);
  if (result != KTX_SUCCESS) {
    SetLastError("Failed to transcode KTX2 '" + path +
                 "': " + ktxErrorString(result));
    LOG_ERROR("Failed to transcode KTX2: {} - {}", path,
              ktxErrorString(result));
    return false;
  }
  return true;
}

bool ResourceManager::BuildKTX2TextureData(ktxTexture2 *texture,
                                           const std::string &path,
                                           RHITextureDataDesc *desc) {
  RHIFormat format = RHIFormat::R8G8B8A8_UNORM;
  uint32_t layer_count = 1;
  if (!ResolveKTX2UploadFormat(texture->vkFormat, texture->baseDepth,
                               texture->numFaces, texture->numLayers, path,
                               &format, &layer_count)) {
    return false;
  }

  ktxTexture *base_texture = ktxTexture(texture);
  uint8_t *data = ktxTexture_GetData(base_texture);
  if (!data) {
    SetLastError("KTX2 texture has no image data: " + path);
    LOG_ERROR("KTX2 texture has no image data: {}", path);
    return false;
  }

  desc->width = texture->baseWidth;
  desc->height = std::max(1u, texture->baseHeight);
  desc->layers = layer_count * texture->numFaces;
  desc->mip_levels = std::max(1u, texture->numLevels);
  desc->format = format;
  desc->usage = RHITextureUsage::Sampled;
  desc->cube_compatible = texture->numFaces == 6 && layer_count == 1;
  desc->subresources.reserve(static_cast<size_t>(desc->mip_levels) *
                             desc->layers);

  const KTX_error_code subresource_result = AppendKTX2Subresources(
      *desc, base_texture, texture->numFaces, layer_count, data);
  if (subresource_result != KTX_SUCCESS) {
    SetLastError("Failed to get KTX2 image offset for '" + path +
                 "': " + ktxErrorString(subresource_result));
    LOG_ERROR("Failed to get KTX2 image offset: {} - {}", path,
              ktxErrorString(subresource_result));
    return false;
  }
  return true;
}

std::unique_ptr<Texture> ResourceManager::CreateTextureFromKTX2Data(
    const std::string &path, const RHITextureDataDesc &desc) {
  auto texture = std::make_unique<Texture>();
  texture->path_ = path;
  texture->info_.width = desc.width;
  texture->info_.height = desc.height;
  texture->info_.channels = 4;
  texture->info_.mip_levels = desc.mip_levels;
  texture->rhi_texture_ = CreateRHITexture(device_, desc);

  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Linear;
  sampler_desc.mag_filter = RHISamplerFilter::Linear;
  sampler_desc.address_mode_u = desc.cube_compatible
                                    ? RHISamplerAddressMode::ClampToEdge
                                    : RHISamplerAddressMode::Repeat;
  sampler_desc.address_mode_v = sampler_desc.address_mode_u;
  sampler_desc.address_mode_w = sampler_desc.address_mode_u;
  sampler_desc.max_lod = static_cast<float>(desc.mip_levels - 1);
  sampler_desc.max_anisotropy = kDefaultTextureAnisotropy;
  texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
  texture->loaded_ = texture->rhi_texture_ && texture->rhi_sampler_;
  if (!texture->loaded_) {
    SetLastError("Failed to create GPU texture for KTX2: " + path);
    LOG_ERROR("Failed to create GPU texture for KTX2: {}", path);
    return nullptr;
  }
  return texture;
}

std::unique_ptr<Texture>
ResourceManager::LoadKTX2TextureFromFile(const std::string &path) {
  ktxTexture2 *raw_texture = nullptr;
  KTX_error_code result = ktxTexture2_CreateFromNamedFile(
      path.c_str(), KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &raw_texture);
  if (result != KTX_SUCCESS || !raw_texture) {
    SetLastError("Failed to load KTX2 '" + path +
                 "': " + ktxErrorString(result));
    LOG_ERROR("Failed to load KTX2: {} - {}", path, ktxErrorString(result));
    return nullptr;
  }

  auto destroy_ktx_texture = [](ktxTexture2 *texture) {
    if (texture) {
      ktxTexture_Destroy(ktxTexture(texture));
    }
  };
  std::unique_ptr<ktxTexture2, decltype(destroy_ktx_texture)> ktx_texture(
      raw_texture, destroy_ktx_texture);

  if (!ValidateKTX2TextureOrientation(*ktx_texture, path) ||
      !TranscodeKTX2Texture(ktx_texture.get(), path)) {
    return nullptr;
  }
  RHITextureDataDesc desc;
  if (!BuildKTX2TextureData(ktx_texture.get(), path, &desc)) {
    return nullptr;
  }
  std::unique_ptr<Texture> texture = CreateTextureFromKTX2Data(path, desc);
  if (!texture) {
    return nullptr;
  }

  LOG_INFO("KTX2 loaded: {} ({}x{}, {} layer(s), {} mip(s), format={})", path,
           desc.width, desc.height, desc.layers, desc.mip_levels,
           static_cast<uint32_t>(desc.format));
  return texture;
}

std::unique_ptr<Mesh>
ResourceManager::LoadMeshFromFile(const std::string &path) {
  // For OBJ/glTF files, we now delegate to LoadModel for .gltf/.glb files
  std::string ext = path.substr(path.find_last_of('.') + 1);
  if (ext == "gltf" || ext == "glb") {
    const ModelResourceHandle model_handle = LoadModel(path);
    const ModelResource *model = GetModel(model_handle);
    if (model && !model->GetMeshes().empty()) {
      return std::make_unique<Mesh>(model->GetMeshes()[0]);
    }
  }

  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = path;
  mesh->loaded_ = false;
  LOG_WARN("Mesh file loading not supported for: {}", path);
  return mesh;
}

namespace {

const std::array<Mesh::Vertex, 24> kCubeVertices = {{
    // Front face (z+)
    {{-0.5f, -0.5f, 0.5f},
     {0.0f, 0.0f, 1.0f},
     {0.0f, 0.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    {{0.5f, -0.5f, 0.5f},
     {0.0f, 0.0f, 1.0f},
     {1.0f, 0.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    {{0.5f, 0.5f, 0.5f},
     {0.0f, 0.0f, 1.0f},
     {1.0f, 1.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    {{-0.5f, 0.5f, 0.5f},
     {0.0f, 0.0f, 1.0f},
     {0.0f, 1.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    // Back face (z-)
    {{0.5f, -0.5f, -0.5f},
     {0.0f, 0.0f, -1.0f},
     {0.0f, 0.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    {{-0.5f, -0.5f, -0.5f},
     {0.0f, 0.0f, -1.0f},
     {1.0f, 0.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    {{-0.5f, 0.5f, -0.5f},
     {0.0f, 0.0f, -1.0f},
     {1.0f, 1.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    {{0.5f, 0.5f, -0.5f},
     {0.0f, 0.0f, -1.0f},
     {0.0f, 1.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    // Left face (x-)
    {{-0.5f, -0.5f, -0.5f},
     {-1.0f, 0.0f, 0.0f},
     {0.0f, 0.0f},
     {0.0f, 0.0f, -1.0f, 1.0f}},
    {{-0.5f, -0.5f, 0.5f},
     {-1.0f, 0.0f, 0.0f},
     {1.0f, 0.0f},
     {0.0f, 0.0f, -1.0f, 1.0f}},
    {{-0.5f, 0.5f, 0.5f},
     {-1.0f, 0.0f, 0.0f},
     {1.0f, 1.0f},
     {0.0f, 0.0f, -1.0f, 1.0f}},
    {{-0.5f, 0.5f, -0.5f},
     {-1.0f, 0.0f, 0.0f},
     {0.0f, 1.0f},
     {0.0f, 0.0f, -1.0f, 1.0f}},
    // Right face (x+)
    {{0.5f, -0.5f, 0.5f},
     {1.0f, 0.0f, 0.0f},
     {0.0f, 0.0f},
     {0.0f, 0.0f, 1.0f, 1.0f}},
    {{0.5f, -0.5f, -0.5f},
     {1.0f, 0.0f, 0.0f},
     {1.0f, 0.0f},
     {0.0f, 0.0f, 1.0f, 1.0f}},
    {{0.5f, 0.5f, -0.5f},
     {1.0f, 0.0f, 0.0f},
     {1.0f, 1.0f},
     {0.0f, 0.0f, 1.0f, 1.0f}},
    {{0.5f, 0.5f, 0.5f},
     {1.0f, 0.0f, 0.0f},
     {0.0f, 1.0f},
     {0.0f, 0.0f, 1.0f, 1.0f}},
    // Top face (y+)
    {{-0.5f, 0.5f, 0.5f},
     {0.0f, 1.0f, 0.0f},
     {0.0f, 0.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    {{0.5f, 0.5f, 0.5f},
     {0.0f, 1.0f, 0.0f},
     {1.0f, 0.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    {{0.5f, 0.5f, -0.5f},
     {0.0f, 1.0f, 0.0f},
     {1.0f, 1.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    {{-0.5f, 0.5f, -0.5f},
     {0.0f, 1.0f, 0.0f},
     {0.0f, 1.0f},
     {1.0f, 0.0f, 0.0f, 1.0f}},
    // Bottom face (y-)
    {{-0.5f, -0.5f, -0.5f},
     {0.0f, -1.0f, 0.0f},
     {0.0f, 0.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    {{0.5f, -0.5f, -0.5f},
     {0.0f, -1.0f, 0.0f},
     {1.0f, 0.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    {{0.5f, -0.5f, 0.5f},
     {0.0f, -1.0f, 0.0f},
     {1.0f, 1.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
    {{-0.5f, -0.5f, 0.5f},
     {0.0f, -1.0f, 0.0f},
     {0.0f, 1.0f},
     {-1.0f, 0.0f, 0.0f, -1.0f}},
}};

const std::array<uint32_t, 36> kCubeIndices = {
    0,  1,  2,  2,  3,  0,  // Front
    4,  5,  6,  6,  7,  4,  // Back
    8,  9,  10, 10, 11, 8,  // Left
    12, 13, 14, 14, 15, 12, // Right
    16, 17, 18, 18, 19, 16, // Top
    20, 21, 22, 22, 23, 20  // Bottom
};

}  // namespace

std::unique_ptr<Mesh> ResourceManager::CreateCube() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:cube";
  mesh->vertices_.assign(kCubeVertices.begin(), kCubeVertices.end());
  mesh->indices_.assign(kCubeIndices.begin(), kCubeIndices.end());
  mesh->loaded_ = true;
  return mesh;
}

void ResourceManager::AppendSphereVertices(uint32_t segments, uint32_t rings,
                                           float radius, Mesh* mesh) {
  for (uint32_t ring = 0; ring <= rings; ++ring) {
    float phi = static_cast<float>(ring) / rings * 3.14159265f;
    float y = std::cos(phi) * radius;
    float ring_radius = std::sin(phi) * radius;

    for (uint32_t seg = 0; seg <= segments; ++seg) {
      float theta = static_cast<float>(seg) / segments * 2.0f * 3.14159265f;
      float x = std::cos(theta) * ring_radius;
      float z = std::sin(theta) * ring_radius;

      Mesh::Vertex v;
      v.position[0] = x;
      v.position[1] = y;
      v.position[2] = z;
      v.normal[0] = x / radius;
      v.normal[1] = y / radius;
      v.normal[2] = z / radius;
      v.uv[0] = static_cast<float>(seg) / segments;
      v.uv[1] = static_cast<float>(ring) / rings;
      v.tangent[0] = -std::sin(theta);
      v.tangent[1] = 0.0f;
      v.tangent[2] = std::cos(theta);
      v.tangent[3] = 1.0f;

      mesh->vertices_.push_back(v);
    }
  }
}

void ResourceManager::AppendSphereIndices(uint32_t segments, uint32_t rings,
                                          Mesh* mesh) {
  for (uint32_t ring = 0; ring < rings; ++ring) {
    for (uint32_t seg = 0; seg < segments; ++seg) {
      uint32_t current = ring * (segments + 1) + seg;
      uint32_t next = current + segments + 1;

      if (ring > 0) {
        mesh->indices_.push_back(current);
        mesh->indices_.push_back(next);
        mesh->indices_.push_back(current + 1);
      }

      if (ring + 1 < rings) {
        mesh->indices_.push_back(current + 1);
        mesh->indices_.push_back(next);
        mesh->indices_.push_back(next + 1);
      }
    }
  }
}

std::unique_ptr<Mesh> ResourceManager::CreateSphere() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:sphere";

  const uint32_t segments = 32;
  const uint32_t rings = 16;
  const float radius = 0.5f;

  // Generate vertices
  AppendSphereVertices(segments, rings, radius, mesh.get());
  // Generate indices
  AppendSphereIndices(segments, rings, mesh.get());

  mesh->loaded_ = true;
  return mesh;
}

static void SubdivideIcosphere(std::vector<Vec3>& positions,
                               std::vector<UVec3>& faces,
                               uint32_t subdivisions) {
  std::unordered_map<uint64_t, uint32_t> edge_midpoints;

  auto get_midpoint = [&](uint32_t a, uint32_t b) -> uint32_t {
    uint64_t key =
        (static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
    auto it = edge_midpoints.find(key);
    if (it != edge_midpoints.end())
      return it->second;

    Vec3 mid = Normalize((positions[a] + positions[b]) * 0.5f);
    uint32_t idx = static_cast<uint32_t>(positions.size());
    positions.push_back(mid);
    edge_midpoints[key] = idx;
    return idx;
  };

  for (uint32_t s = 0; s < subdivisions; ++s) {
    std::vector<UVec3> new_faces;
    for (const auto &f : faces) {
      uint32_t m01 = get_midpoint(f.x, f.y);
      uint32_t m12 = get_midpoint(f.y, f.z);
      uint32_t m20 = get_midpoint(f.z, f.x);

      new_faces.push_back({f.x, m01, m20});
      new_faces.push_back({f.y, m12, m01});
      new_faces.push_back({f.z, m20, m12});
      new_faces.push_back({m01, m12, m20});
    }
    faces = std::move(new_faces);
  }

}

void ResourceManager::AppendIcosphereVertices(
    const std::vector<Vec3>& positions, float radius, Mesh* mesh) {
  for (const auto &p : positions) {
    Vec3 n = Normalize(p);
    Mesh::Vertex v;
    v.position[0] = n.x * radius;
    v.position[1] = n.y * radius;
    v.position[2] = n.z * radius;
    v.normal[0] = n.x;
    v.normal[1] = n.y;
    v.normal[2] = n.z;

    float theta = std::atan2(n.z, n.x);
    float phi = std::asin(n.y);
    v.uv[0] = (theta / (2.0f * 3.14159265f)) + 0.5f;
    v.uv[1] = phi / 3.14159265f + 0.5f;

    v.tangent[0] = -std::sin(theta);
    v.tangent[1] = 0.0f;
    v.tangent[2] = std::cos(theta);
    v.tangent[3] = 1.0f;

    mesh->vertices_.push_back(v);
  }

}

std::unique_ptr<Mesh> ResourceManager::CreateIcosphere() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:icosphere";

  const uint32_t subdivisions = 3;
  const float radius = 0.5f;

  const float X = 0.525731112119133606f;
  const float Z = 0.850650808352039932f;

  std::vector<Vec3> positions = {{-X, 0.0f, Z}, {X, 0.0f, Z},   {-X, 0.0f, -Z},
                                 {X, 0.0f, -Z}, {0.0f, Z, X},   {0.0f, Z, -X},
                                 {0.0f, -Z, X}, {0.0f, -Z, -X}, {Z, X, 0.0f},
                                 {-Z, X, 0.0f}, {Z, -X, 0.0f},  {-Z, -X, 0.0f}};

  std::vector<UVec3> faces = {{0, 4, 1},  {0, 9, 4},  {9, 5, 4},  {4, 5, 8},
                              {4, 8, 1},  {8, 10, 1}, {8, 3, 10}, {5, 3, 8},
                              {5, 2, 3},  {2, 7, 3},  {7, 10, 3}, {7, 6, 10},
                              {7, 11, 6}, {11, 0, 6}, {0, 1, 6},  {6, 1, 10},
                              {9, 0, 11}, {9, 11, 2}, {9, 2, 5},  {7, 2, 11}};

  SubdivideIcosphere(positions, faces, subdivisions);
  AppendIcosphereVertices(positions, radius, mesh.get());

  for (const auto &f : faces) {
    mesh->indices_.push_back(f.x);
    mesh->indices_.push_back(f.y);
    mesh->indices_.push_back(f.z);
  }

  mesh->loaded_ = true;
  return mesh;
}

std::vector<ResourceManager::CapsuleRing>
ResourceManager::BuildCapsuleRings(uint32_t hemisphere_rings,
                                   float cylinder_half_height) {
  constexpr float kPi = 3.14159265f;
  std::vector<CapsuleRing> rings;
  rings.reserve((hemisphere_rings + 1) * 2);

  for (uint32_t ring = 0; ring <= hemisphere_rings; ++ring) {
    const float t = static_cast<float>(ring) / hemisphere_rings;
    rings.push_back({
        .center_y = -cylinder_half_height,
        .angle = -0.5f * kPi + t * 0.5f * kPi,
    });
  }
  for (uint32_t ring = 0; ring <= hemisphere_rings; ++ring) {
    const float t = static_cast<float>(ring) / hemisphere_rings;
    rings.push_back({
        .center_y = cylinder_half_height,
        .angle = t * 0.5f * kPi,
    });
  }

  return rings;
}

void ResourceManager::AppendCapsuleVertices(
    const std::vector<CapsuleRing>& rings, uint32_t segments, float radius,
    Mesh* mesh) {
  constexpr float kPi = 3.14159265f;
  for (uint32_t ring_index = 0; ring_index < rings.size(); ++ring_index) {
    const CapsuleRing &ring = rings[ring_index];
    const float ring_radius = std::cos(ring.angle) * radius;
    const float y = ring.center_y + std::sin(ring.angle) * radius;
    const float normal_y = std::sin(ring.angle);

    for (uint32_t segment = 0; segment <= segments; ++segment) {
      const float u = static_cast<float>(segment) / segments;
      const float theta = u * 2.0f * kPi;
      const float cos_theta = std::cos(theta);
      const float sin_theta = std::sin(theta);

      Mesh::Vertex vertex;
      vertex.position[0] = cos_theta * ring_radius;
      vertex.position[1] = y;
      vertex.position[2] = sin_theta * ring_radius;
      vertex.normal[0] = cos_theta * std::cos(ring.angle);
      vertex.normal[1] = normal_y;
      vertex.normal[2] = sin_theta * std::cos(ring.angle);
      vertex.uv[0] = u;
      vertex.uv[1] =
          static_cast<float>(ring_index) / static_cast<float>(rings.size() - 1);
      vertex.tangent[0] = -sin_theta;
      vertex.tangent[1] = 0.0f;
      vertex.tangent[2] = cos_theta;
      vertex.tangent[3] = 1.0f;
      mesh->vertices_.push_back(vertex);
    }
  }

}

void ResourceManager::AppendCapsuleIndices(size_t ring_count,
                                           uint32_t segments, Mesh* mesh) {
  for (uint32_t ring = 0; ring + 1 < ring_count; ++ring) {
    for (uint32_t segment = 0; segment < segments; ++segment) {
      const uint32_t current = ring * (segments + 1) + segment;
      const uint32_t next = current + segments + 1;
      mesh->indices_.push_back(current);
      mesh->indices_.push_back(next);
      mesh->indices_.push_back(current + 1);
      mesh->indices_.push_back(current + 1);
      mesh->indices_.push_back(next);
      mesh->indices_.push_back(next + 1);
    }
  }

}

std::unique_ptr<Mesh> ResourceManager::CreateCapsule() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:capsule";

  constexpr uint32_t kSegments = 32;
  constexpr uint32_t kHemisphereRings = 8;
  constexpr float kRadius = 0.5f;
  constexpr float kCylinderHalfHeight = 0.5f;

  const std::vector<CapsuleRing> rings =
      BuildCapsuleRings(kHemisphereRings, kCylinderHalfHeight);
  AppendCapsuleVertices(rings, kSegments, kRadius, mesh.get());
  AppendCapsuleIndices(rings.size(), kSegments, mesh.get());

  mesh->loaded_ = true;
  return mesh;
}


std::unique_ptr<Mesh> ResourceManager::CreateQuad() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:quad";

  mesh->vertices_ = {
      {{-0.5f, -0.5f, 0.0f},
       {0.0f, 0.0f, 1.0f},
       {0.0f, 0.0f},
       {1.0f, 0.0f, 0.0f, 1.0f}},
      {{0.5f, -0.5f, 0.0f},
       {0.0f, 0.0f, 1.0f},
       {1.0f, 0.0f},
       {1.0f, 0.0f, 0.0f, 1.0f}},
      {{0.5f, 0.5f, 0.0f},
       {0.0f, 0.0f, 1.0f},
       {1.0f, 1.0f},
       {1.0f, 0.0f, 0.0f, 1.0f}},
      {{-0.5f, 0.5f, 0.0f},
       {0.0f, 0.0f, 1.0f},
       {0.0f, 1.0f},
       {1.0f, 0.0f, 0.0f, 1.0f}},
  };

  mesh->indices_ = {0, 1, 2, 2, 3, 0};

  mesh->loaded_ = true;
  return mesh;
}

void ResourceManager::AppendCylinderSide(Mesh &mesh, uint32_t segments,
                                         float radius, float half_height) {
  for (uint32_t i = 0; i <= segments; ++i) {
    float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
    float x = std::cos(angle) * radius;
    float z = std::sin(angle) * radius;
    float u = static_cast<float>(i) / segments;

    Mesh::Vertex v_bottom;
    v_bottom.position[0] = x;
    v_bottom.position[1] = -half_height;
    v_bottom.position[2] = z;
    v_bottom.normal[0] = x / radius;
    v_bottom.normal[1] = 0.0f;
    v_bottom.normal[2] = z / radius;
    v_bottom.uv[0] = u;
    v_bottom.uv[1] = 0.0f;
    v_bottom.tangent[0] = -z / radius;
    v_bottom.tangent[1] = 0.0f;
    v_bottom.tangent[2] = x / radius;
    v_bottom.tangent[3] = 1.0f;
    mesh.vertices_.push_back(v_bottom);

    Mesh::Vertex v_top;
    v_top.position[0] = x;
    v_top.position[1] = half_height;
    v_top.position[2] = z;
    v_top.normal[0] = x / radius;
    v_top.normal[1] = 0.0f;
    v_top.normal[2] = z / radius;
    v_top.uv[0] = u;
    v_top.uv[1] = 1.0f;
    v_top.tangent[0] = -z / radius;
    v_top.tangent[1] = 0.0f;
    v_top.tangent[2] = x / radius;
    v_top.tangent[3] = 1.0f;
    mesh.vertices_.push_back(v_top);
  }

  for (uint32_t i = 0; i < segments; ++i) {
    uint32_t bl = i * 2;
    uint32_t tl = i * 2 + 1;
    uint32_t br = (i + 1) * 2;
    uint32_t tr = (i + 1) * 2 + 1;

    mesh.indices_.push_back(bl);
    mesh.indices_.push_back(tl);
    mesh.indices_.push_back(br);

    mesh.indices_.push_back(tl);
    mesh.indices_.push_back(tr);
    mesh.indices_.push_back(br);
  }
}

void ResourceManager::AppendCylinderCap(Mesh &mesh, uint32_t segments,
                                       float radius, float half_height,
                                       bool top) {
  const float cap_height = top ? half_height : -half_height;
  const float normal_y = top ? 1.0f : -1.0f;
  const uint32_t center_index = static_cast<uint32_t>(mesh.vertices_.size());
  {
    Mesh::Vertex v;
    v.position[0] = 0.0f;
    v.position[1] = cap_height;
    v.position[2] = 0.0f;
    v.normal[0] = 0.0f;
    v.normal[1] = normal_y;
    v.normal[2] = 0.0f;
    v.uv[0] = 0.5f;
    v.uv[1] = 0.5f;
    v.tangent[0] = 1.0f;
    v.tangent[1] = 0.0f;
    v.tangent[2] = 0.0f;
    v.tangent[3] = 1.0f;
    mesh.vertices_.push_back(v);
  }

  for (uint32_t i = 0; i <= segments; ++i) {
    float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
    float x = std::cos(angle) * radius;
    float z = std::sin(angle) * radius;
    Mesh::Vertex v;
    v.position[0] = x;
    v.position[1] = cap_height;
    v.position[2] = z;
    v.normal[0] = 0.0f;
    v.normal[1] = normal_y;
    v.normal[2] = 0.0f;
    v.uv[0] = (x / radius) * 0.5f + 0.5f;
    v.uv[1] = (z / radius) * 0.5f + 0.5f;
    v.tangent[0] = 1.0f;
    v.tangent[1] = 0.0f;
    v.tangent[2] = 0.0f;
    v.tangent[3] = 1.0f;
    mesh.vertices_.push_back(v);
  }

  const uint32_t ring_start = center_index + 1;
  for (uint32_t i = 0; i < segments; ++i) {
    mesh.indices_.push_back(center_index);
    mesh.indices_.push_back(ring_start + (top ? i + 1 : i));
    mesh.indices_.push_back(ring_start + (top ? i : i + 1));
  }
}

std::unique_ptr<Mesh> ResourceManager::CreateCylinder() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:cylinder";

  constexpr uint32_t segments = 32;
  constexpr float radius = 0.5f;
  constexpr float half_height = 0.5f;
  AppendCylinderSide(*mesh, segments, radius, half_height);
  AppendCylinderCap(*mesh, segments, radius, half_height, true);
  AppendCylinderCap(*mesh, segments, radius, half_height, false);
  mesh->loaded_ = true;
  return mesh;
}

void ResourceManager::AppendConeSide(Mesh &mesh, uint32_t segments,
                                     float radius, float half_height) {
  Mesh::Vertex apex;
  apex.position[0] = 0.0f;
  apex.position[1] = half_height;
  apex.position[2] = 0.0f;
  apex.normal[0] = 0.0f;
  apex.normal[1] = 1.0f;
  apex.normal[2] = 0.0f;
  apex.uv[0] = 0.5f;
  apex.uv[1] = 1.0f;
  apex.tangent[0] = 1.0f;
  apex.tangent[1] = 0.0f;
  apex.tangent[2] = 0.0f;
  apex.tangent[3] = 1.0f;
  uint32_t apex_index = 0;
  mesh.vertices_.push_back(apex);

  for (uint32_t i = 0; i <= segments; ++i) {
    float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
    float x = std::cos(angle) * radius;
    float z = std::sin(angle) * radius;
    float u = static_cast<float>(i) / segments;

    float slant =
        radius / std::sqrt(radius * radius + half_height * half_height * 4.0f);
    float ny = half_height * 2.0f /
               std::sqrt(radius * radius + half_height * half_height * 4.0f);

    Mesh::Vertex v;
    v.position[0] = x;
    v.position[1] = -half_height;
    v.position[2] = z;
    v.normal[0] = x / radius * slant;
    v.normal[1] = ny;
    v.normal[2] = z / radius * slant;
    v.uv[0] = u;
    v.uv[1] = 0.0f;
    v.tangent[0] = -z / radius;
    v.tangent[1] = 0.0f;
    v.tangent[2] = x / radius;
    v.tangent[3] = 1.0f;
    mesh.vertices_.push_back(v);
  }

  for (uint32_t i = 0; i < segments; ++i) {
    uint32_t curr = apex_index + 1 + i;
    uint32_t next = apex_index + 1 + i + 1;
    mesh.indices_.push_back(apex_index);
    mesh.indices_.push_back(next);
    mesh.indices_.push_back(curr);
  }

}

void ResourceManager::AppendConeBaseCap(Mesh &mesh, uint32_t segments,
                                       float radius, float half_height) {
  const uint32_t apex_index = 0;
  Mesh::Vertex center;
  center.position[0] = 0.0f;
  center.position[1] = -half_height;
  center.position[2] = 0.0f;
  center.normal[0] = 0.0f;
  center.normal[1] = -1.0f;
  center.normal[2] = 0.0f;
  center.uv[0] = 0.5f;
  center.uv[1] = 0.5f;
  center.tangent[0] = 1.0f;
  center.tangent[1] = 0.0f;
  center.tangent[2] = 0.0f;
  center.tangent[3] = 1.0f;
  uint32_t center_index = static_cast<uint32_t>(mesh.vertices_.size());
  mesh.vertices_.push_back(center);

  for (uint32_t i = 0; i < segments; ++i) {
    uint32_t curr = apex_index + 1 + i;
    uint32_t next = apex_index + 1 + i + 1;
    mesh.indices_.push_back(center_index);
    mesh.indices_.push_back(curr);
    mesh.indices_.push_back(next);
  }

}

std::unique_ptr<Mesh> ResourceManager::CreateCone() {
  auto mesh = std::make_unique<Mesh>();
  mesh->path_ = "procedural:cone";

  constexpr uint32_t segments = 32;
  constexpr float radius = 0.5f;
  constexpr float half_height = 0.5f;
  AppendConeSide(*mesh, segments, radius, half_height);
  AppendConeBaseCap(*mesh, segments, radius, half_height);
  mesh->loaded_ = true;
  return mesh;
}


} // namespace leisure
