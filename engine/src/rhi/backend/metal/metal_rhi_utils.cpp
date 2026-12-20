#include "metal_rhi_backend.h"

#include "leisure/rhi/rhi_constants.h"

#include <leisure/core/logger.h>

#include <algorithm>
#include <filesystem>
#include <vector>

namespace leisure {

MTL::LoadAction ToMetalLoadAction(RHIAttachmentLoadOp op) {
  switch (op) {
  case RHIAttachmentLoadOp::Load:
    return MTL::LoadActionLoad;
  case RHIAttachmentLoadOp::Clear:
    return MTL::LoadActionClear;
  case RHIAttachmentLoadOp::DontCare:
    return MTL::LoadActionDontCare;
  }
  return MTL::LoadActionLoad;
}

MTL::StoreAction ToMetalStoreAction(RHIAttachmentStoreOp op) {
  switch (op) {
  case RHIAttachmentStoreOp::Store:
    return MTL::StoreActionStore;
  case RHIAttachmentStoreOp::DontCare:
    return MTL::StoreActionDontCare;
  }
  return MTL::StoreActionStore;
}

RHIAttachmentOps ColorOpsFromClear(const float clear_color[4]) {
  return clear_color
             ? RHIAttachmentOps::ClearColorStore(clear_color[0], clear_color[1],
                                                 clear_color[2], clear_color[3])
             : RHIAttachmentOps::LoadStore();
}

bool HasUsage(RHITextureUsage usage, RHITextureUsage flag) {
  return (static_cast<uint32_t>(usage) & static_cast<uint32_t>(flag)) != 0;
}

bool IsBCTextureFormat(RHIFormat format) {
  switch (format) {
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
  case RHIFormat::BC2_UNORM_BLOCK:
  case RHIFormat::BC2_SRGB_BLOCK:
  case RHIFormat::BC3_UNORM_BLOCK:
  case RHIFormat::BC3_SRGB_BLOCK:
  case RHIFormat::BC4_UNORM_BLOCK:
  case RHIFormat::BC5_UNORM_BLOCK:
  case RHIFormat::BC6H_UFLOAT_BLOCK:
  case RHIFormat::BC6H_SFLOAT_BLOCK:
  case RHIFormat::BC7_UNORM_BLOCK:
  case RHIFormat::BC7_SRGB_BLOCK:
    return true;
  default:
    return false;
  }
}

bool IsETC2TextureFormat(RHIFormat format) {
  switch (format) {
  case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
    return true;
  default:
    return false;
  }
}

bool IsASTCTextureFormat(RHIFormat format) {
  return format == RHIFormat::ASTC_4x4_UNORM_BLOCK ||
         format == RHIFormat::ASTC_4x4_SRGB_BLOCK;
}

bool SupportsAppleTextureCompression(MTL::Device *device) {
  return device && (device->supportsFamily(MTL::GPUFamilyApple1) ||
                    device->supportsFamily(MTL::GPUFamilyApple2) ||
                    device->supportsFamily(MTL::GPUFamilyApple3) ||
                    device->supportsFamily(MTL::GPUFamilyApple4) ||
                    device->supportsFamily(MTL::GPUFamilyApple5) ||
                    device->supportsFamily(MTL::GPUFamilyApple6) ||
                    device->supportsFamily(MTL::GPUFamilyApple7) ||
                    device->supportsFamily(MTL::GPUFamilyApple8) ||
                    device->supportsFamily(MTL::GPUFamilyApple9) ||
                    device->supportsFamily(MTL::GPUFamilyApple10));
}

std::string ToString(NS::String *value) {
  return value ? std::string(value->utf8String()) : std::string();
}

[[maybe_unused]] std::string ToString(NS::Error *error) {
  if (!error) {
    return {};
  }
  return ToString(error->localizedDescription());
}

MTL::VertexFormat ToMetalAttributeFormat(RHIFormat format) {
  switch (format) {
  case RHIFormat::R32G32B32A32_SFLOAT:
    return MTL::VertexFormatFloat4;
  case RHIFormat::R32G32B32A32_UINT:
    return MTL::VertexFormatUInt4;
  case RHIFormat::R32G32B32_SFLOAT:
    return MTL::VertexFormatFloat3;
  case RHIFormat::R32G32_SFLOAT:
    return MTL::VertexFormatFloat2;
  case RHIFormat::R32_SFLOAT:
    return MTL::VertexFormatFloat;
  default:
    LOG_WARN("Unsupported Metal attribute format {}, using Float4",
             static_cast<uint32_t>(format));
    return MTL::VertexFormatFloat4;
  }
}

MTL::PrimitiveType ToMetalPrimitiveType(uint32_t topology) {
  switch (topology) {
  case Topology::LineList:
    return MTL::PrimitiveTypeLine;
  case Topology::PointList:
    return MTL::PrimitiveTypePoint;
  case Topology::TriangleList:
  default:
    return MTL::PrimitiveTypeTriangle;
  }
}

MTL::CullMode ToMetalCullMode(uint32_t cull_mode) {
  switch (cull_mode) {
  case CullMode::None:
    return MTL::CullModeNone;
  case CullMode::Front:
    return MTL::CullModeFront;
  case CullMode::Back:
  default:
    return MTL::CullModeBack;
  }
}

MTL::Winding ToMetalWinding(uint32_t front_face) {
  return front_face == FrontFace::CounterClockwise
             ? MTL::WindingCounterClockwise
             : MTL::WindingClockwise;
}

MTL::CompareFunction ToMetalCompareFunction(RHIDepthCompareOp op) {
  switch (op) {
  case RHIDepthCompareOp::Never:
    return MTL::CompareFunctionNever;
  case RHIDepthCompareOp::Less:
    return MTL::CompareFunctionLess;
  case RHIDepthCompareOp::Equal:
    return MTL::CompareFunctionEqual;
  case RHIDepthCompareOp::LessOrEqual:
    return MTL::CompareFunctionLessEqual;
  case RHIDepthCompareOp::Greater:
    return MTL::CompareFunctionGreater;
  case RHIDepthCompareOp::NotEqual:
    return MTL::CompareFunctionNotEqual;
  case RHIDepthCompareOp::GreaterOrEqual:
    return MTL::CompareFunctionGreaterEqual;
  case RHIDepthCompareOp::Always:
  default:
    return MTL::CompareFunctionAlways;
  }
}

MTL::BlendFactor ToMetalBlendFactor(RHIBlendFactor factor) {
  switch (factor) {
  case RHIBlendFactor::Zero:
    return MTL::BlendFactorZero;
  case RHIBlendFactor::One:
    return MTL::BlendFactorOne;
  case RHIBlendFactor::SourceColor:
    return MTL::BlendFactorSourceColor;
  case RHIBlendFactor::OneMinusSourceColor:
    return MTL::BlendFactorOneMinusSourceColor;
  case RHIBlendFactor::DestinationColor:
    return MTL::BlendFactorDestinationColor;
  case RHIBlendFactor::OneMinusDestinationColor:
    return MTL::BlendFactorOneMinusDestinationColor;
  case RHIBlendFactor::SourceAlpha:
    return MTL::BlendFactorSourceAlpha;
  case RHIBlendFactor::OneMinusSourceAlpha:
    return MTL::BlendFactorOneMinusSourceAlpha;
  case RHIBlendFactor::DestinationAlpha:
    return MTL::BlendFactorDestinationAlpha;
  case RHIBlendFactor::OneMinusDestinationAlpha:
    return MTL::BlendFactorOneMinusDestinationAlpha;
  default:
    return MTL::BlendFactorOne;
  }
}

MTL::BlendOperation ToMetalBlendOperation(RHIBlendOp op) {
  switch (op) {
  case RHIBlendOp::Subtract:
    return MTL::BlendOperationSubtract;
  case RHIBlendOp::ReverseSubtract:
    return MTL::BlendOperationReverseSubtract;
  case RHIBlendOp::Min:
    return MTL::BlendOperationMin;
  case RHIBlendOp::Max:
    return MTL::BlendOperationMax;
  case RHIBlendOp::Add:
  default:
    return MTL::BlendOperationAdd;
  }
}

MTL::ColorWriteMask ToMetalColorWriteMask(uint32_t mask) {
  NS::UInteger metal_mask = 0;
  if (mask & ColorComponent::R)
    metal_mask |= MTL::ColorWriteMaskRed;
  if (mask & ColorComponent::G)
    metal_mask |= MTL::ColorWriteMaskGreen;
  if (mask & ColorComponent::B)
    metal_mask |= MTL::ColorWriteMaskBlue;
  if (mask & ColorComponent::A)
    metal_mask |= MTL::ColorWriteMaskAlpha;
  return static_cast<MTL::ColorWriteMask>(metal_mask);
}

MTL::SamplerMinMagFilter ToMetalMinMagFilter(RHISamplerFilter filter) {
  return filter == RHISamplerFilter::Nearest ? MTL::SamplerMinMagFilterNearest
                                             : MTL::SamplerMinMagFilterLinear;
}

MTL::SamplerMipFilter ToMetalMipFilter(RHISamplerFilter filter) {
  return filter == RHISamplerFilter::Nearest ? MTL::SamplerMipFilterNearest
                                             : MTL::SamplerMipFilterLinear;
}

MTL::SamplerAddressMode ToMetalAddressMode(RHISamplerAddressMode mode) {
  switch (mode) {
  case RHISamplerAddressMode::MirroredRepeat:
    return MTL::SamplerAddressModeMirrorRepeat;
  case RHISamplerAddressMode::ClampToEdge:
    return MTL::SamplerAddressModeClampToEdge;
  case RHISamplerAddressMode::ClampToBorder:
    return MTL::SamplerAddressModeClampToBorderColor;
  case RHISamplerAddressMode::Repeat:
  default:
    return MTL::SamplerAddressModeRepeat;
  }
}

MTL::TextureUsage ToMetalTextureUsage(RHITextureUsage usage) {
  const uint32_t bits = static_cast<uint32_t>(usage);
  NS::UInteger metal_usage = 0;
  if (bits & static_cast<uint32_t>(RHITextureUsage::Sampled)) {
    metal_usage |= MTL::TextureUsageShaderRead;
  }
  if (bits & static_cast<uint32_t>(RHITextureUsage::Storage)) {
    metal_usage |= MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite;
  }
  if (bits & static_cast<uint32_t>(RHITextureUsage::ColorAttachment)) {
    metal_usage |= MTL::TextureUsageRenderTarget;
  }
  if (bits & static_cast<uint32_t>(RHITextureUsage::DepthAttachment)) {
    metal_usage |= MTL::TextureUsageRenderTarget;
  }
  if (bits & static_cast<uint32_t>(RHITextureUsage::TransferSrc)) {
    metal_usage |= MTL::TextureUsageShaderRead;
  }
  if (bits & static_cast<uint32_t>(RHITextureUsage::TransferDst)) {
    metal_usage |= MTL::TextureUsageShaderWrite;
  }
  if (metal_usage == 0) {
    metal_usage = MTL::TextureUsageShaderRead;
  }
  return static_cast<MTL::TextureUsage>(metal_usage);
}

MetalRHIDevice *AsMetalDevice(IRHIDevice *device) {
  return AsMetal<MetalRHIDevice>(device);
}

MTL::Texture *TextureFromImageView(void *image_view) {
  return static_cast<MTL::Texture *>(image_view);
}

MetalRHITexture *AsMetalTexture(IRHITexture *texture) {
  return AsMetal<MetalRHITexture>(texture);
}

MetalRHIBuffer *AsMetalBuffer(IRHIBuffer *buffer) {
  return AsMetal<MetalRHIBuffer>(buffer);
}

MetalRHISampler *AsMetalSampler(IRHISampler *sampler) {
  return AsMetal<MetalRHISampler>(sampler);
}

std::filesystem::path
SlangSourceForCompiledPath(const std::string &compiled_path) {
  std::filesystem::path source_path = compiled_path;
  if (source_path.extension() == ".spv") {
    source_path.replace_extension(".slang");
  }
  return source_path;
}

std::vector<std::string>
MetalEntryPointCandidates(const std::string &entry_point) {
  const std::string entry =
      entry_point.empty() ? std::string("main") : entry_point;
  std::vector<std::string> candidates;
  if (entry == "main") {
    candidates.push_back("main_0");
  }
  candidates.push_back(entry);
  const std::string renamed_entry = entry + "_0";
  if (renamed_entry != candidates.front()) {
    candidates.push_back(renamed_entry);
  }
  return candidates;
}

MTL::Function *NewFunctionWithFallback(MTL::Library *library,
                                       const std::string &entry_point) {
  if (!library) {
    return nullptr;
  }
  for (const std::string &candidate : MetalEntryPointCandidates(entry_point)) {
    NS::String *name =
        NS::String::string(candidate.c_str(), NS::UTF8StringEncoding);
    MTL::Function *function = library->newFunction(name);
    if (function) {
      return function;
    }
  }
  return nullptr;
}

MTL::PixelFormat ToMetalPixelFormatImpl(RHIFormat format,
                                        bool log_unsupported) {
  switch (format) {
  case RHIFormat::R8_UNORM:
    return MTL::PixelFormatR8Unorm;
  case RHIFormat::R8G8B8A8_UNORM:
    return MTL::PixelFormatRGBA8Unorm;
  case RHIFormat::R8G8B8A8_SRGB:
    return MTL::PixelFormatRGBA8Unorm_sRGB;
  case RHIFormat::B8G8R8A8_UNORM:
    return MTL::PixelFormatBGRA8Unorm;
  case RHIFormat::B8G8R8A8_SRGB:
    return MTL::PixelFormatBGRA8Unorm_sRGB;
  case RHIFormat::R16G16B16A16_SFLOAT:
    return MTL::PixelFormatRGBA16Float;
  case RHIFormat::R16G16_SFLOAT:
    return MTL::PixelFormatRG16Float;
  case RHIFormat::R32G32B32A32_SFLOAT:
    return MTL::PixelFormatRGBA32Float;
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
    return MTL::PixelFormatBC1_RGBA;
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
    return MTL::PixelFormatBC1_RGBA_sRGB;
  case RHIFormat::BC2_UNORM_BLOCK:
    return MTL::PixelFormatBC2_RGBA;
  case RHIFormat::BC2_SRGB_BLOCK:
    return MTL::PixelFormatBC2_RGBA_sRGB;
  case RHIFormat::BC3_UNORM_BLOCK:
    return MTL::PixelFormatBC3_RGBA;
  case RHIFormat::BC3_SRGB_BLOCK:
    return MTL::PixelFormatBC3_RGBA_sRGB;
  case RHIFormat::BC4_UNORM_BLOCK:
    return MTL::PixelFormatBC4_RUnorm;
  case RHIFormat::BC5_UNORM_BLOCK:
    return MTL::PixelFormatBC5_RGUnorm;
  case RHIFormat::BC6H_UFLOAT_BLOCK:
    return MTL::PixelFormatBC6H_RGBUfloat;
  case RHIFormat::BC6H_SFLOAT_BLOCK:
    return MTL::PixelFormatBC6H_RGBFloat;
  case RHIFormat::BC7_UNORM_BLOCK:
    return MTL::PixelFormatBC7_RGBAUnorm;
  case RHIFormat::BC7_SRGB_BLOCK:
    return MTL::PixelFormatBC7_RGBAUnorm_sRGB;
  case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
    return MTL::PixelFormatETC2_RGB8;
  case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
    return MTL::PixelFormatETC2_RGB8_sRGB;
  case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
    return MTL::PixelFormatEAC_RGBA8;
  case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
    return MTL::PixelFormatEAC_RGBA8_sRGB;
  case RHIFormat::ASTC_4x4_UNORM_BLOCK:
    return MTL::PixelFormatASTC_4x4_LDR;
  case RHIFormat::ASTC_4x4_SRGB_BLOCK:
    return MTL::PixelFormatASTC_4x4_sRGB;
  case RHIFormat::D32_SFLOAT:
    return MTL::PixelFormatDepth32Float;
  default:
    if (log_unsupported) {
      LOG_ERROR("Unsupported RHI texture format {}",
                static_cast<uint32_t>(format));
    }
    return MTL::PixelFormatInvalid;
  }
}

MTL::PixelFormat ToMetalPixelFormat(RHIFormat format) {
  return ToMetalPixelFormatImpl(format, true);
}

bool SupportsMetalPixelFormat(RHIFormat format) {
  return ToMetalPixelFormatImpl(format, false) != MTL::PixelFormatInvalid;
}

uint32_t BytesPerPixel(RHIFormat format) {
  switch (format) {
  case RHIFormat::R8_UNORM:
    return 1;
  case RHIFormat::R16G16_SFLOAT:
    return 4;
  case RHIFormat::R8G8B8A8_UNORM:
  case RHIFormat::R8G8B8A8_SRGB:
  case RHIFormat::B8G8R8A8_UNORM:
  case RHIFormat::B8G8R8A8_SRGB:
  case RHIFormat::D32_SFLOAT:
    return 4;
  case RHIFormat::R16G16B16A16_SFLOAT:
    return 8;
  case RHIFormat::R32G32B32A32_SFLOAT:
    return 16;
  default:
    return 4;
  }
}

struct TextureMemoryLayout {
  uint32_t block_width = 1;
  uint32_t block_height = 1;
  uint32_t bytes_per_block = 4;
};

TextureMemoryLayout TextureLayoutForFormat(RHIFormat format) {
  switch (format) {
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
  case RHIFormat::BC4_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
    return {4, 4, 8};
  case RHIFormat::BC2_UNORM_BLOCK:
  case RHIFormat::BC2_SRGB_BLOCK:
  case RHIFormat::BC3_UNORM_BLOCK:
  case RHIFormat::BC3_SRGB_BLOCK:
  case RHIFormat::BC5_UNORM_BLOCK:
  case RHIFormat::BC6H_UFLOAT_BLOCK:
  case RHIFormat::BC6H_SFLOAT_BLOCK:
  case RHIFormat::BC7_UNORM_BLOCK:
  case RHIFormat::BC7_SRGB_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
  case RHIFormat::ASTC_4x4_UNORM_BLOCK:
  case RHIFormat::ASTC_4x4_SRGB_BLOCK:
    return {4, 4, 16};
  default:
    return {1, 1, BytesPerPixel(format)};
  }
}

size_t TextureRowBytes(RHIFormat format, uint32_t width) {
  const TextureMemoryLayout layout = TextureLayoutForFormat(format);
  const uint32_t blocks =
      (std::max(1u, width) + layout.block_width - 1) / layout.block_width;
  return static_cast<size_t>(blocks) * layout.bytes_per_block;
}

size_t TextureImageBytes(RHIFormat format, uint32_t width,
                         uint32_t height) {
  const TextureMemoryLayout layout = TextureLayoutForFormat(format);
  const uint32_t rows =
      (std::max(1u, height) + layout.block_height - 1) / layout.block_height;
  return TextureRowBytes(format, width) * rows;
}

} // namespace leisure
