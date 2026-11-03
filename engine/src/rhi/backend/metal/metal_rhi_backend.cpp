#include "metal_rhi_backend.h"

#include "core/utf8_path.h"
#include "leisure/rhi/rhi_constants.h"
#include "platform/macos/macos_glfw_metal_surface_bridge.h"
#include "render/shader_compiler.h"

#include <leisure/core/logger.h>

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <utility>
#include <vector>

namespace leisure {
namespace {

constexpr uint32_t kMetalSwapchainImageCount = 3;
constexpr uint32_t kMetalVertexBufferSlotBase = 16;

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

} // namespace

MTL::PixelFormat ToMetalPixelFormat(RHIFormat format) {
  return ToMetalPixelFormatImpl(format, true);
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

MetalRHIDevice::MetalRHIDevice(const RHIDeviceConfig &config)
    : config_(config) {}

MetalRHIDevice::~MetalRHIDevice() {
  WaitIdle();
  ClearCurrentDrawable();
}

bool MetalRHIDevice::Initialize() {
  if (config_.adapter_preference == RHIAdapterPreference::Software) {
    LOG_ERROR("Metal does not expose a software graphics adapter");
    return false;
  }
  if (config_.adapter_index && *config_.adapter_index != 0u) {
    LOG_ERROR("Metal currently exposes the system-selected adapter as index 0; "
              "requested index {}", *config_.adapter_index);
    return false;
  }
  device_.reset(MTL::CreateSystemDefaultDevice());
  if (!device_) {
    LOG_ERROR("Failed to create default Metal device");
    return false;
  }
  command_queue_.reset(device_->newCommandQueue());
  if (!command_queue_) {
    LOG_ERROR("Failed to create Metal command queue");
    return false;
  }
  graphics_queue_ = std::make_unique<MetalRHICommandQueue>(this);
  device_name_ = ToString(device_->name());
  LOG_INFO("Metal device initialized: {}", device_name_);
  return true;
}

void MetalRHIDevice::WaitIdle() {
  for (auto &command_buffer : submitted_command_buffers_) {
    if (command_buffer) {
      command_buffer->waitUntilCompleted();
    }
  }
  submitted_command_buffers_.clear();
}

std::string MetalRHIDevice::GetDeviceName() const { return device_name_; }

IRHICommandQueue *MetalRHIDevice::GetQueue(RHIQueueType type) const {
  return type == RHIQueueType::Graphics ? graphics_queue_.get() : nullptr;
}

std::unique_ptr<IRHITimelineFence>
MetalRHIDevice::CreateTimelineFence(uint64_t initial_value) {
  auto fence =
      std::make_unique<MetalRHITimelineFence>(device_.get(), initial_value);
  return fence->IsValid() ? std::move(fence) : nullptr;
}

bool MetalRHIDevice::SupportsTextureFormat(RHIFormat format) const {
  return HasTextureFormatFeatures(
      GetTextureFormatFeatures(format),
      TextureFormatFeature(RHITextureFormatFeature::Sampled));
}

RHITextureFormatFeatureFlags
MetalRHIDevice::GetTextureFormatFeatures(RHIFormat format) const {
  if (ToMetalPixelFormatImpl(format, false) == MTL::PixelFormatInvalid) {
    return 0;
  }
  if (IsBCTextureFormat(format)) {
    if (!device_ || !device_->supportsBCTextureCompression()) {
      return 0;
    }
  } else if (IsASTCTextureFormat(format) || IsETC2TextureFormat(format)) {
    if (!SupportsAppleTextureCompression(device_.get())) {
      return 0;
    }
  }

  RHITextureFormatFeatureFlags features =
      TextureFormatFeature(RHITextureFormatFeature::Sampled) |
      TextureFormatFeature(RHITextureFormatFeature::TransferSrc) |
      TextureFormatFeature(RHITextureFormatFeature::TransferDst) |
      TextureFormatFeature(RHITextureFormatFeature::BlitSrc) |
      TextureFormatFeature(RHITextureFormatFeature::BlitDst);

  if (format == RHIFormat::D32_SFLOAT) {
    return features |
           TextureFormatFeature(RHITextureFormatFeature::DepthAttachment);
  }

  const bool compressed = IsBCTextureFormat(format) ||
                          IsASTCTextureFormat(format) ||
                          IsETC2TextureFormat(format);
  if (!compressed) {
    features |= TextureFormatFeature(RHITextureFormatFeature::LinearFiltering);
    switch (format) {
    case RHIFormat::R8_UNORM:
    case RHIFormat::R8G8B8A8_UNORM:
    case RHIFormat::R8G8B8A8_SRGB:
    case RHIFormat::B8G8R8A8_UNORM:
    case RHIFormat::B8G8R8A8_SRGB:
    case RHIFormat::R16G16_SFLOAT:
    case RHIFormat::R16G16B16A16_SFLOAT:
      features |=
          TextureFormatFeature(RHITextureFormatFeature::ColorAttachment);
      break;
    default:
      break;
    }

    switch (format) {
    case RHIFormat::R8_UNORM:
    case RHIFormat::R8G8B8A8_UNORM:
    case RHIFormat::B8G8R8A8_UNORM:
    case RHIFormat::R16G16_SFLOAT:
    case RHIFormat::R16G16B16A16_SFLOAT:
    case RHIFormat::R32G32B32A32_SFLOAT:
      features |= TextureFormatFeature(RHITextureFormatFeature::Storage);
      break;
    default:
      break;
    }
  }
  return features;
}

RHIBackendCapabilities MetalRHIDevice::GetCapabilities() const {
  RHIBackendCapabilities capabilities{};
  if (!device_) {
    return capabilities;
  }

  capabilities.supports_compute = true;
  capabilities.supports_buffer_readback = true;
  capabilities.supports_texture_readback = true;
  capabilities.supports_depth_sampling =
      SupportsTextureFormat(RHIFormat::D32_SFLOAT);
  capabilities.supports_mrt = true;
  capabilities.supports_secondary_command_buffers = true;
  capabilities.supports_swapchain_capture = true;
  capabilities.supports_compressed_texture_family_bc =
      device_->supportsBCTextureCompression();
  capabilities.supports_compressed_texture_family_etc2 =
      SupportsTextureFormat(RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK);
  capabilities.supports_compressed_texture_family_astc =
      SupportsTextureFormat(RHIFormat::ASTC_4x4_UNORM_BLOCK);
  capabilities.max_color_attachments = 8;
  capabilities.max_texture_dimension_2d =
      device_->supportsFamily(MTL::GPUFamilyMac1) ||
              device_->supportsFamily(MTL::GPUFamilyMac2) ||
              device_->supportsFamily(MTL::GPUFamilyMetal3) ||
              device_->supportsFamily(MTL::GPUFamilyMetal4)
          ? 16384
          : 8192;
  capabilities.max_storage_buffer_range =
      static_cast<uint64_t>(device_->maxBufferLength());
  capabilities.min_storage_buffer_offset_alignment = 1;
  return capabilities;
}

RHIMemorySnapshot MetalRHIDevice::GetMemorySnapshot() const {
  RHIMemorySnapshot snapshot;
  if (!device_) {
    return snapshot;
  }
  snapshot.available = true;
  snapshot.usage_bytes =
      static_cast<uint64_t>(device_->currentAllocatedSize());
  snapshot.budget_bytes = device_->recommendedMaxWorkingSetSize();
  return snapshot;
}

std::unique_ptr<IRHICommandBuffer> MetalRHIDevice::CreateCommandBuffer(
    const RHICommandBufferDesc &desc) {
  return std::make_unique<MetalRHICommandBuffer>(this, desc);
}

void MetalRHIDevice::TrackSubmittedCommandBuffer(
    MTL::CommandBuffer *command_buffer) {
  if (command_buffer) {
    command_buffer->retain();
    submitted_command_buffers_.emplace_back(command_buffer);
  }
}

void MetalRHIDevice::SetCurrentDrawable(CA::MetalDrawable *drawable) {
  current_drawable_ = drawable;
}

MTL::Texture *MetalRHIDevice::CurrentDrawableTexture() const {
  return current_drawable_ ? current_drawable_->texture() : nullptr;
}

void MetalRHIDevice::ClearCurrentDrawable() { current_drawable_ = nullptr; }

MetalRHISwapchain::MetalRHISwapchain() = default;

MetalRHISwapchain::~MetalRHISwapchain() {
  ReleaseCurrentDrawable();
  if (device_) {
    device_->ClearCurrentDrawable();
  }
}

bool MetalRHISwapchain::Initialize(IRHIDevice *device,
                                   const RHINativeSurface &surface,
                                   const SwapchainConfig &config) {
  device_ = AsMetalDevice(device);
  if (!device_ || !surface.IsValid()) {
    return false;
  }
  width_ = std::max(1u, config.width);
  height_ = std::max(1u, config.height);
  config_ = config;
  config_.width = width_;
  config_.height = height_;
  display_sync_enabled_ =
      config.presentation_policy !=
      PresentationPolicy::UncappedAllowTearing;
  if (surface.type == RHINativeSurfaceType::MacOSMetalLayer) {
    external_layer_ = true;
    layer_ = static_cast<CA::MetalLayer *>(surface.handle);
    layer_->setDevice(device_->NativeDevice());
    layer_->setPixelFormat(MTL::PixelFormatBGRA8Unorm_sRGB);
    layer_->setFramebufferOnly(false);
    layer_->setDisplaySyncEnabled(display_sync_enabled_);
    layer_->setDrawableSize(CGSizeMake(width_, height_));
  } else if (surface.type == RHINativeSurfaceType::GLFW) {
    glfw_window_ = surface.handle;
    auto *glfw_window = static_cast<GLFWwindow *>(glfw_window_);
    platform::GLFWMetalLayerDesc layer_desc;
    layer_desc.mtl_device = device_->NativeDevice();
    layer_desc.width = width_;
    layer_desc.height = height_;
    layer_desc.srgb = true;
    layer_desc.framebuffer_only = false;
    layer_desc.display_sync_enabled = display_sync_enabled_;
    layer_ = static_cast<CA::MetalLayer *>(
        platform::CreateOrGetMetalLayerFromGLFWWindow(glfw_window, layer_desc));
  } else {
    LOG_ERROR("Metal swapchain requires GLFW or a macOS CAMetalLayer");
    return false;
  }
  if (!layer_) {
    LOG_ERROR("Failed to create CAMetalLayer for GLFW window");
    return false;
  }
  layer_->setMaximumDrawableCount(kMetalSwapchainImageCount);
  if (!CreateDepthTexture()) {
    return false;
  }
  valid_ = true;
  LOG_INFO("Metal swapchain initialized: {}x{}", width_, height_);
  return true;
}

bool MetalRHISwapchain::Recreate(uint32_t new_width, uint32_t new_height) {
  SwapchainConfig requested = config_;
  requested.width = new_width;
  requested.height = new_height;
  return Reconfigure(requested);
}

bool MetalRHISwapchain::Reconfigure(const SwapchainConfig &config) {
  if (config.width == width_ && config.height == height_) {
    config_ = config;
    return valid_;
  }
  const uint32_t previous_width = width_;
  const uint32_t previous_height = height_;
  const SwapchainConfig previous_config = config_;
  width_ = std::max(1u, config.width);
  height_ = std::max(1u, config.height);
  ReleaseCurrentDrawable();
  ResizeLayerDrawable();
  if (!CreateDepthTexture()) {
    width_ = previous_width;
    height_ = previous_height;
    config_ = previous_config;
    ResizeLayerDrawable();
    valid_ = CreateDepthTexture();
    return false;
  }
  config_ = config;
  config_.width = width_;
  config_.height = height_;
  valid_ = true;
  return true;
}

bool MetalRHISwapchain::AcquireNextImage(RHIAcquiredImage *out_image) {
  if (!out_image || !layer_ || !device_) {
    return false;
  }
  ReleaseCurrentDrawable();
  ResizeLayerDrawable();
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  current_drawable_ = layer_->nextDrawable();
  if (!current_drawable_) {
    pool->drain();
    LOG_WARN("CAMetalLayer nextDrawable returned null");
    return false;
  }
  current_drawable_->retain();
  pool->drain();
  device_->SetCurrentDrawable(current_drawable_);
  out_image->image_index = 0;
  out_image->present_token =
      std::make_unique<MetalRHIPresentToken>(this, 0);
  return true;
}

bool MetalRHISwapchain::Present(RHIAcquiredImage &&image) {
  auto *token = AsMetal<MetalRHIPresentToken>(image.present_token.get());
  if (!token || token->owner_ != this ||
      token->image_index_ != image.image_index || !token->submitted_) {
    return false;
  }
  ReleaseCurrentDrawable();
  if (device_) {
    device_->ClearCurrentDrawable();
  }
  return true;
}

bool MetalRHISwapchain::IsValid() const {
  return valid_ && layer_ != nullptr && width_ > 0 && height_ > 0;
}

void *MetalRHISwapchain::NativeImage(uint32_t) const {
  return current_drawable_ ? current_drawable_->texture() : nullptr;
}

void *MetalRHISwapchain::NativeImageView(uint32_t) const {
  return current_drawable_ ? current_drawable_->texture() : nullptr;
}

bool MetalRHISwapchain::CaptureImage(uint32_t,
                                     RHISwapchainCapture *out_capture) {
  if (!out_capture || !current_drawable_) {
    return false;
  }
  MTL::Texture *texture = current_drawable_->texture();
  if (!texture) {
    return false;
  }
  out_capture->width = width_;
  out_capture->height = height_;
  out_capture->rgba8.assign(static_cast<size_t>(width_) * height_ * 4, 0);

  std::vector<uint8_t> bgra(out_capture->rgba8.size());
  texture->getBytes(bgra.data(), static_cast<NS::UInteger>(width_ * 4),
                    MTL::Region::Make2D(0, 0, width_, height_), 0);
  for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
    out_capture->rgba8[i + 0] = bgra[i + 2];
    out_capture->rgba8[i + 1] = bgra[i + 1];
    out_capture->rgba8[i + 2] = bgra[i + 0];
    out_capture->rgba8[i + 3] = bgra[i + 3];
  }
  return true;
}

uint32_t MetalRHISwapchain::GetImageCount() const {
  return kMetalSwapchainImageCount;
}

uint32_t MetalRHISwapchain::GetWidth() const { return width_; }

uint32_t MetalRHISwapchain::GetHeight() const { return height_; }

void *MetalRHISwapchain::NativeDepthImage() const {
  return depth_texture_.get();
}

void *MetalRHISwapchain::NativeDepthImageView() const {
  return depth_texture_.get();
}

RHIFormat MetalRHISwapchain::GetColorFormat() const {
  return RHIFormat::B8G8R8A8_SRGB;
}

bool MetalRHISwapchain::CreateDepthTexture() {
  if (!device_) {
    return false;
  }
  MTL::TextureDescriptor *desc = MTL::TextureDescriptor::texture2DDescriptor(
      MTL::PixelFormatDepth32Float, width_, height_, false);
  desc->setUsage(MTL::TextureUsageRenderTarget);
  desc->setStorageMode(MTL::StorageModePrivate);
  depth_texture_.reset(device_->NativeDevice()->newTexture(desc));
  return depth_texture_.get() != nullptr;
}

void MetalRHISwapchain::ReleaseCurrentDrawable() {
  if (current_drawable_) {
    current_drawable_->release();
    current_drawable_ = nullptr;
  }
}

void MetalRHISwapchain::ResizeLayerDrawable() {
  if (external_layer_ && layer_) {
    layer_->setDrawableSize(CGSizeMake(width_, height_));
    return;
  }
  if (!glfw_window_ || !layer_) {
    return;
  }
  platform::ResizeMetalLayerForGLFWWindow(
      static_cast<GLFWwindow *>(glfw_window_), layer_);
}

MetalRHITimelineFence::MetalRHITimelineFence(MTL::Device *device,
                                             uint64_t initial_value) {
  if (device) {
    event_.reset(device->newSharedEvent());
  }
  if (event_) {
    event_->setSignaledValue(initial_value);
  }
}

uint64_t MetalRHITimelineFence::GetCompletedValue() const {
  return event_ ? event_->signaledValue() : 0;
}

bool MetalRHITimelineFence::Wait(uint64_t value, uint64_t timeout) {
  if (!event_) {
    return false;
  }
  const uint64_t timeout_ms =
      timeout == UINT64_MAX
          ? UINT64_MAX
          : timeout / 1000000u + (timeout % 1000000u != 0 ? 1u : 0u);
  return event_->waitUntilSignaledValue(value, timeout_ms);
}

bool MetalRHICommandQueue::Submit(const RHISubmitInfo &submit_info) {
  if (!device_ || submit_info.command_buffers.empty()) {
    return false;
  }
  std::vector<MetalRHICommandBuffer *> command_buffers;
  command_buffers.reserve(submit_info.command_buffers.size());
  for (IRHICommandBuffer *command_buffer : submit_info.command_buffers) {
    auto *metal_command_buffer = AsMetal<MetalRHICommandBuffer>(command_buffer);
    if (!metal_command_buffer ||
        metal_command_buffer->GetLevel() != RHICommandBufferLevel::Primary ||
        metal_command_buffer->recording_ ||
        !metal_command_buffer->command_buffer_) {
      return false;
    }
    command_buffers.push_back(metal_command_buffer);
  }

  MTL::CommandBuffer *first = command_buffers.front()->command_buffer_.get();
  MTL::CommandBuffer *last = command_buffers.back()->command_buffer_.get();
  for (const RHIFencePoint &point : submit_info.wait_fences) {
    auto *fence = AsMetal<MetalRHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    first->encodeWait(fence->NativeEvent(), point.value);
  }
  for (const RHIFencePoint &point : submit_info.signal_fences) {
    auto *fence = AsMetal<MetalRHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    last->encodeSignalEvent(fence->NativeEvent(), point.value);
  }

  MetalRHIPresentToken *present_token = nullptr;
  if (submit_info.present_token) {
    present_token = AsMetal<MetalRHIPresentToken>(submit_info.present_token);
    if (!present_token || present_token->submitted_) {
      return false;
    }
  }

  for (MetalRHICommandBuffer *command_buffer : command_buffers) {
    device_->TrackSubmittedCommandBuffer(command_buffer->command_buffer_.get());
    command_buffer->command_buffer_->commit();
    command_buffer->DrainAutoreleasePool();
  }
  if (present_token) {
    present_token->submitted_ = true;
  }
  return true;
}

bool MetalRHICommandQueue::WaitIdle() {
  if (!device_) {
    return false;
  }
  device_->WaitIdle();
  return true;
}

MetalRHIBuffer::MetalRHIBuffer(IRHIDevice *device, const RHIBufferDesc &desc)
    : device_(AsMetalDevice(device)), size_(desc.size),
      memory_class_(desc.memory_class) {
  if (!device_ || desc.size == 0) {
    LOG_ERROR("Cannot create Metal buffer with an invalid device or size");
    return;
  }
  const MTL::ResourceOptions storage_mode =
      memory_class_ == RHIMemoryClass::GpuOnly
          ? MTL::ResourceStorageModePrivate
          : MTL::ResourceStorageModeShared;
  buffer_.reset(device_->NativeDevice()->newBuffer(
      static_cast<NS::UInteger>(desc.size), storage_mode));
  if (!buffer_) {
    LOG_ERROR("Failed to create Metal buffer '{}', size={}", desc.debug_name,
              desc.size);
    return;
  }
  if (!desc.debug_name.empty()) {
    buffer_->setLabel(NS::String::string(desc.debug_name.c_str(),
                                         NS::UTF8StringEncoding));
  }
  if (desc.initial_data) {
    const size_t initial_size =
        desc.initial_data_size == 0 ? desc.size : desc.initial_data_size;
    if (initial_size > desc.size ||
        !UpdateData(desc.initial_data, initial_size, 0)) {
      LOG_ERROR("Failed to upload initial data for Metal buffer '{}'",
                desc.debug_name);
      buffer_.reset();
    }
  }
}

bool MetalRHIBuffer::UpdateData(const void *data, size_t size, size_t offset) {
  if (!data || !buffer_ || offset > size_ || size > size_ - offset) {
    return false;
  }
  if (memory_class_ == RHIMemoryClass::GpuOnly) {
    MetalPtr<MTL::Buffer> staging(device_->NativeDevice()->newBuffer(
        static_cast<NS::UInteger>(size), MTL::ResourceStorageModeShared));
    if (!staging) {
      return false;
    }
    std::memcpy(staging->contents(), data, size);
    staging->didModifyRange(NS::Range::Make(0, size));
    return CopyBuffer(staging.get(), 0, buffer_.get(), offset, size);
  }
  std::memcpy(static_cast<uint8_t *>(buffer_->contents()) + offset, data, size);
  buffer_->didModifyRange(NS::Range::Make(offset, size));
  return true;
}

bool MetalRHIBuffer::ReadData(void *out_data, size_t size,
                              size_t offset) const {
  if (!out_data || !buffer_ || offset > size_ || size > size_ - offset) {
    return false;
  }
  if (memory_class_ == RHIMemoryClass::GpuOnly) {
    MetalPtr<MTL::Buffer> staging(device_->NativeDevice()->newBuffer(
        static_cast<NS::UInteger>(size), MTL::ResourceStorageModeShared));
    if (!staging ||
        !CopyBuffer(buffer_.get(), offset, staging.get(), 0, size)) {
      return false;
    }
    std::memcpy(out_data, staging->contents(), size);
    return true;
  }
  std::memcpy(out_data,
              static_cast<const uint8_t *>(buffer_->contents()) + offset, size);
  return true;
}

bool MetalRHIBuffer::CopyBuffer(MTL::Buffer *source, size_t source_offset,
                                MTL::Buffer *destination,
                                size_t destination_offset, size_t size) const {
  if (!device_ || !device_->NativeQueue() || !source || !destination) {
    return false;
  }
  MTL::CommandBuffer *command_buffer = device_->NativeQueue()->commandBuffer();
  if (!command_buffer) {
    return false;
  }
  command_buffer->retain();
  MTL::BlitCommandEncoder *blit_encoder = command_buffer->blitCommandEncoder();
  if (!blit_encoder) {
    command_buffer->release();
    return false;
  }
  blit_encoder->copyFromBuffer(
      source, static_cast<NS::UInteger>(source_offset), destination,
      static_cast<NS::UInteger>(destination_offset),
      static_cast<NS::UInteger>(size));
  blit_encoder->endEncoding();
  command_buffer->commit();
  command_buffer->waitUntilCompleted();
  const bool succeeded =
      command_buffer->status() == MTL::CommandBufferStatusCompleted;
  command_buffer->release();
  return succeeded;
}

MetalRHITexture::MetalRHITexture(IRHIDevice *device, uint32_t width,
                                 uint32_t height, RHIFormat format,
                                 RHITextureUsage usage, const void *data)
    : width_(width), height_(height), layer_count_(1), format_(format),
      usage_(usage) {
  CreateTexture(device, usage, 1, false);
  if (data) {
    Upload2D(data);
  }
}

MetalRHITexture::MetalRHITexture(IRHIDevice *device, uint32_t face_size,
                                 RHIFormat format, RHITextureUsage usage,
                                 uint32_t mip_levels,
                                 const CubeMapFaceData *faces)
    : width_(face_size), height_(face_size), layer_count_(6),
      mip_levels_(std::max(1u, mip_levels)), format_(format), usage_(usage) {
  CreateTexture(device, usage, mip_levels_, true);
  if (faces) {
    UploadCubeFaces(faces);
  }
}

MetalRHITexture::MetalRHITexture(IRHIDevice *device,
                                 const RHITextureDataDesc &desc)
    : width_(desc.width), height_(desc.height),
      layer_count_(std::max(1u, desc.layers)),
      mip_levels_(std::max(1u, desc.mip_levels)), format_(desc.format),
      usage_(desc.usage) {
  const bool cube = desc.cube_compatible && layer_count_ == 6;
  CreateTexture(device, desc.usage, mip_levels_, cube);
  if (texture_ && !desc.subresources.empty()) {
    UploadSubresources(desc);
    states_.assign(layer_count_ * mip_levels_, RHITextureState::ShaderRead);
  }
}

MetalRHITexture::MetalRHITexture(IRHIDevice *device, uint32_t width,
                                 uint32_t height, uint32_t layers,
                                 RHIFormat format, RHITextureUsage usage)
    : width_(width), height_(height), layer_count_(std::max(1u, layers)),
      format_(format), usage_(usage) {
  CreateTexture(device, usage, 1, false);
}

MetalRHITexture::~MetalRHITexture() = default;

MTL::Texture *MetalRHITexture::NativeLayerTexture(uint32_t layer) const {
  if (layer >= layer_views_.size()) {
    return texture_.get();
  }
  return layer_views_[layer].get();
}

RHITextureState MetalRHITexture::GetState(uint32_t layer,
                                          uint32_t mip_level) const {
  const size_t index = static_cast<size_t>(layer) * mip_levels_ + mip_level;
  if (index >= states_.size()) {
    return RHITextureState::Undefined;
  }
  return states_[index];
}

void MetalRHITexture::SetState(RHITextureState state, uint32_t layer,
                               uint32_t mip_level) {
  const size_t index = static_cast<size_t>(layer) * mip_levels_ + mip_level;
  if (index >= states_.size()) {
    return;
  }
  states_[index] = state;
}

bool MetalRHITexture::ReadData(void *out_data, size_t data_size,
                               size_t row_bytes, uint32_t layer,
                               uint32_t mip_level) const {
  if (!out_data || !texture_ || layer >= layer_count_ ||
      mip_level >= mip_levels_ ||
      !HasUsage(usage_, RHITextureUsage::TransferSrc)) {
    return false;
  }
  const uint32_t mip_width = std::max(1u, width_ >> mip_level);
  const uint32_t mip_height = std::max(1u, height_ >> mip_level);
  const size_t tight_row_bytes = TextureRowBytes(format_, mip_width);
  if (row_bytes == 0) {
    row_bytes = tight_row_bytes;
  }
  if (row_bytes < tight_row_bytes) {
    return false;
  }

  const size_t image_bytes =
      row_bytes * ((TextureImageBytes(format_, mip_width, mip_height) +
                    tight_row_bytes - 1) /
                   tight_row_bytes);
  if (data_size < image_bytes) {
    return false;
  }

  if (texture_->storageMode() == MTL::StorageModePrivate) {
    if (!device_ || !device_->NativeDevice() || !device_->NativeQueue()) {
      return false;
    }
    MetalPtr<MTL::Buffer> staging(device_->NativeDevice()->newBuffer(
        static_cast<NS::UInteger>(image_bytes),
        MTL::ResourceStorageModeShared));
    if (!staging) {
      return false;
    }

    MTL::CommandBuffer *command_buffer =
        device_->NativeQueue()->commandBuffer();
    if (!command_buffer) {
      return false;
    }
    command_buffer->retain();
    MTL::BlitCommandEncoder *blit_encoder =
        command_buffer->blitCommandEncoder();
    if (!blit_encoder) {
      command_buffer->release();
      return false;
    }
    blit_encoder->copyFromTexture(
        texture_.get(), layer, mip_level, MTL::Origin::Make(0, 0, 0),
        MTL::Size::Make(mip_width, mip_height, 1), staging.get(), 0,
        static_cast<NS::UInteger>(row_bytes),
        static_cast<NS::UInteger>(image_bytes));
    blit_encoder->endEncoding();
    command_buffer->commit();
    command_buffer->waitUntilCompleted();
    command_buffer->release();

    std::memcpy(out_data, staging->contents(), image_bytes);
    return true;
  }

  texture_->getBytes(out_data, static_cast<NS::UInteger>(row_bytes),
                     static_cast<NS::UInteger>(image_bytes),
                     MTL::Region::Make2D(0, 0, mip_width, mip_height),
                     mip_level, layer);
  return true;
}

void MetalRHITexture::CreateTexture(IRHIDevice *device, RHITextureUsage usage,
                                    uint32_t mip_levels, bool cube) {
  auto *metal_device = AsMetalDevice(device);
  if (!metal_device) {
    return;
  }
  device_ = metal_device;
  MTL::PixelFormat metal_format = ToMetalPixelFormat(format_);
  if (metal_format == MTL::PixelFormatInvalid) {
    return;
  }

  MTL::TextureDescriptor *desc =
      cube ? MTL::TextureDescriptor::textureCubeDescriptor(metal_format, width_,
                                                           mip_levels > 1)
           : MTL::TextureDescriptor::texture2DDescriptor(
                 metal_format, width_, height_, mip_levels > 1);
  desc->setMipmapLevelCount(mip_levels);
  desc->setUsage(ToMetalTextureUsage(usage));
  const bool gpu_only = HasUsage(usage, RHITextureUsage::ColorAttachment) ||
                        HasUsage(usage, RHITextureUsage::DepthAttachment) ||
                        HasUsage(usage, RHITextureUsage::Storage);
  desc->setStorageMode(gpu_only ? MTL::StorageModePrivate
                                : MTL::StorageModeManaged);
  if (!cube && layer_count_ > 1) {
    desc->setTextureType(MTL::TextureType2DArray);
    desc->setArrayLength(layer_count_);
  }
  texture_.reset(metal_device->NativeDevice()->newTexture(desc));
  if (!texture_) {
    LOG_ERROR("Failed to create Metal texture");
    return;
  }
  states_.assign(layer_count_ * mip_levels_, RHITextureState::Undefined);

  if (!cube && layer_count_ > 1) {
    layer_views_.reserve(layer_count_);
    for (uint32_t layer = 0; layer < layer_count_; ++layer) {
      layer_views_.emplace_back(texture_->newTextureView(
          metal_format, MTL::TextureType2D, NS::Range::Make(0, 1),
          NS::Range::Make(layer, 1)));
    }
  }
}

void MetalRHITexture::Upload2D(const void *data) {
  if (!texture_ || !data) {
    return;
  }
  const size_t row_bytes = TextureRowBytes(format_, width_);
  texture_->replaceRegion(MTL::Region::Make2D(0, 0, width_, height_), 0, data,
                          static_cast<NS::UInteger>(row_bytes));
}

void MetalRHITexture::UploadCubeFaces(const CubeMapFaceData *faces) {
  if (!texture_ || !faces) {
    return;
  }
  for (uint32_t face = 0; face < 6; ++face) {
    if (!faces[face].data) {
      continue;
    }
    const size_t row_bytes = TextureRowBytes(format_, faces[face].width);
    const size_t image_bytes =
        TextureImageBytes(format_, faces[face].width, faces[face].height);
    texture_->replaceRegion(
        MTL::Region::Make2D(0, 0, faces[face].width, faces[face].height), 0,
        face, faces[face].data, static_cast<NS::UInteger>(row_bytes),
        static_cast<NS::UInteger>(image_bytes));
  }
  GenerateMipmaps();
}

void MetalRHITexture::UploadSubresources(const RHITextureDataDesc &desc) {
  if (!texture_) {
    return;
  }
  for (const RHITextureSubresourceData &subresource : desc.subresources) {
    if (!subresource.data || subresource.data_size == 0 ||
        subresource.mip_level >= mip_levels_ ||
        subresource.array_layer >= layer_count_) {
      continue;
    }
    const uint32_t width = std::max(1u, subresource.width);
    const uint32_t height = std::max(1u, subresource.height);
    const size_t row_bytes = TextureRowBytes(format_, width);
    const size_t image_bytes = TextureImageBytes(format_, width, height);
    if (subresource.data_size < image_bytes) {
      LOG_ERROR("Metal texture subresource is too small: mip={}, layer={}, "
                "data_size={}, expected_at_least={}",
                subresource.mip_level, subresource.array_layer,
                subresource.data_size, image_bytes);
      continue;
    }
    texture_->replaceRegion(MTL::Region::Make2D(0, 0, width, height),
                            subresource.mip_level, subresource.array_layer,
                            subresource.data,
                            static_cast<NS::UInteger>(row_bytes),
                            static_cast<NS::UInteger>(image_bytes));
  }
}

void MetalRHITexture::GenerateMipmaps() {
  if (!device_ || !device_->NativeQueue() || !texture_ || mip_levels_ <= 1) {
    return;
  }
  MTL::CommandBuffer *command_buffer = device_->NativeQueue()->commandBuffer();
  if (!command_buffer) {
    return;
  }
  command_buffer->retain();
  MTL::BlitCommandEncoder *blit_encoder = command_buffer->blitCommandEncoder();
  if (!blit_encoder) {
    command_buffer->release();
    return;
  }
  blit_encoder->generateMipmaps(texture_.get());
  blit_encoder->endEncoding();
  command_buffer->commit();
  command_buffer->waitUntilCompleted();
  command_buffer->release();
}

MetalRHISampler::MetalRHISampler(IRHIDevice *device,
                                 const RHISamplerDesc &desc) {
  auto *metal_device = AsMetalDevice(device);
  if (!metal_device) {
    return;
  }
  MetalPtr<MTL::SamplerDescriptor> sampler_desc(
      MTL::SamplerDescriptor::alloc()->init());
  sampler_desc->setMinFilter(ToMetalMinMagFilter(desc.min_filter));
  sampler_desc->setMagFilter(ToMetalMinMagFilter(desc.mag_filter));
  sampler_desc->setSAddressMode(ToMetalAddressMode(desc.address_mode_u));
  sampler_desc->setTAddressMode(ToMetalAddressMode(desc.address_mode_v));
  sampler_desc->setRAddressMode(ToMetalAddressMode(desc.address_mode_w));
  sampler_desc->setMaxAnisotropy(static_cast<NS::UInteger>(
      std::clamp(desc.max_anisotropy, 1.0f, 16.0f)));
  sampler_desc->setLodMinClamp(0.0f);
  if (desc.max_lod > 0.0f) {
    sampler_desc->setMipFilter(ToMetalMipFilter(desc.min_filter));
    sampler_desc->setLodMaxClamp(desc.max_lod);
  }
  sampler_.reset(
      metal_device->NativeDevice()->newSamplerState(sampler_desc.get()));
}

MetalRHIShader::MetalRHIShader(IRHIDevice *device,
                               const RHIShaderArtifact &artifact)
    : stage_(artifact.stage) {
  auto *metal_device = AsMetalDevice(device);
  if (!metal_device) {
    return;
  }

  const std::string entry_point =
      artifact.entry_point.empty() ? std::string("main") : artifact.entry_point;

  std::filesystem::path source_path = PathFromUtf8(artifact.source_path);
  if (source_path.empty() && !artifact.artifact_path.empty()) {
    source_path = SlangSourceForCompiledPath(PathFromUtf8(artifact.artifact_path));
  }

  std::string msl_source = artifact.source_code;
  if (msl_source.empty()) {
    if (source_path.empty() || !std::filesystem::exists(source_path)) {
      LOG_ERROR("Metal shader source '{}' not found for artifact '{}'",
                PathToUtf8(source_path), artifact.artifact_path);
      return;
    }

    const std::filesystem::path cached_msl_path =
        ShaderCompiler::BuildArtifactCachePath(
            BuildRHIShaderArtifactCacheKey(artifact), ".metal");
    ShaderCompileOptions compile_options;
    compile_options.defines = artifact.defines;
    compile_options.enable_debug_info = artifact.enable_debug_info;
    auto compilation = ShaderCompiler::CompileSlangToMSL(
        PathToUtf8(source_path), entry_point, PathToUtf8(cached_msl_path),
        compile_options);
    if (!compilation) {
      LOG_ERROR("Failed to compile Slang shader to MSL: {}",
                compilation.message);
      return;
    }
    msl_source = std::move(compilation.value);
  }

  NS::Error *compile_error = nullptr;
  NS::String *source =
      NS::String::string(msl_source.c_str(), NS::UTF8StringEncoding);
  library_.reset(metal_device->NativeDevice()->newLibrary(source, nullptr,
                                                          &compile_error));
  if (!library_) {
    LOG_ERROR("Failed to create Metal shader library '{}': {}",
              PathToUtf8(source_path), ToString(compile_error));
    return;
  }
  function_.reset(NewFunctionWithFallback(library_.get(), entry_point));
  if (!function_) {
    LOG_ERROR("Failed to find Metal shader entry function '{}' in '{}'",
              entry_point, PathToUtf8(source_path));
  }
}

MetalRHIBindGroupLayout::MetalRHIBindGroupLayout(
    std::vector<RHIBindGroupLayoutBinding> bindings)
    : bindings_(std::move(bindings)) {}

MetalRHIBindGroupPool::MetalRHIBindGroupPool(
    IRHIDevice *, uint32_t, const std::vector<RHIDescriptorType> &) {}

MetalRHIBindGroupPool::~MetalRHIBindGroupPool() = default;

MetalDescriptorSet *
MetalRHIBindGroupPool::AllocateDescriptorSet(MetalRHIBindGroupLayout *layout) {
  if (!layout) {
    return nullptr;
  }
  allocated_sets_.push_back(std::make_unique<MetalDescriptorSet>(layout));
  return allocated_sets_.back().get();
}

std::unique_ptr<IRHIBindGroup>
MetalRHIBindGroupPool::AllocateBindGroupWithNativeLayout(
    MetalRHIBindGroupLayout *layout) {
  MetalDescriptorSet *descriptor_set = AllocateDescriptorSet(layout);
  if (!descriptor_set) {
    return nullptr;
  }
  return std::make_unique<MetalRHIBindGroup>(descriptor_set);
}

std::unique_ptr<IRHIBindGroup>
MetalRHIBindGroupPool::AllocateBindGroup(IRHIBindGroupLayout *layout) {
  auto *metal_layout = AsMetal<MetalRHIBindGroupLayout>(layout);
  if (!metal_layout || !metal_layout->IsValid()) {
    return nullptr;
  }
  return AllocateBindGroupWithNativeLayout(metal_layout->NativeLayout());
}

std::unique_ptr<IRHIBindGroup>
MetalRHIBindGroupPool::AllocateBindGroup(IRHIPipeline *pipeline,
                                         uint32_t set_index) {
  if (!pipeline) {
    return nullptr;
  }
  auto *metal_pipeline = AsMetal<MetalRHIPipeline>(pipeline);
  if (!metal_pipeline) {
    return nullptr;
  }
  return AllocateBindGroupWithNativeLayout(
      metal_pipeline->NativeBindGroupLayout(set_index));
}

void MetalRHIBindGroupPool::WriteImageSampler(IRHIBindGroup *bind_group,
                                              uint32_t binding,
                                              IRHITexture *texture,
                                              IRHISampler *sampler) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!metal_bind_group || !metal_bind_group->IsValid()) {
    return;
  }
  WriteImageSampler(metal_bind_group->NativeDescriptorSet(), binding, texture,
                    sampler);
}

void MetalRHIBindGroupPool::WriteImageSampler(
    MetalDescriptorSet *descriptor_set, uint32_t binding, IRHITexture *texture,
    IRHISampler *sampler) {
  if (!descriptor_set) {
    return;
  }
  const uint64_t key =
      (static_cast<uint64_t>(RHIDescriptorType::CombinedImageSampler) << 32) |
      binding;
  descriptor_set->resources()[key] = MetalDescriptorResource{
      .binding = binding,
      .type = RHIDescriptorType::CombinedImageSampler,
      .texture = texture,
      .sampler = sampler,
  };
}

void MetalRHIBindGroupPool::WriteBuffer(IRHIBindGroup *bind_group,
                                        uint32_t binding, IRHIBuffer *buffer,
                                        size_t offset, size_t range,
                                        RHIDescriptorType descriptor_type) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!metal_bind_group || !metal_bind_group->IsValid()) {
    return;
  }
  WriteBuffer(metal_bind_group->NativeDescriptorSet(), binding, buffer, offset,
              range, descriptor_type);
}

void MetalRHIBindGroupPool::WriteBuffer(MetalDescriptorSet *descriptor_set,
                                        uint32_t binding, IRHIBuffer *buffer,
                                        size_t offset, size_t range,
                                        RHIDescriptorType descriptor_type) {
  if (!descriptor_set) {
    return;
  }
  const uint64_t key = (static_cast<uint64_t>(descriptor_type) << 32) |
                       binding;
  descriptor_set->resources()[key] = MetalDescriptorResource{
      .binding = binding,
      .type = descriptor_type,
      .buffer = buffer,
      .offset = offset,
      .range = range,
  };
}

void MetalRHIBindGroupPool::Reset() { allocated_sets_.clear(); }

void MetalRHIBindGroupPool::FreeBindGroup(IRHIBindGroup *bind_group) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!metal_bind_group) {
    return;
  }
  FreeDescriptorSet(metal_bind_group->ReleaseNativeDescriptorSet());
}

void MetalRHIBindGroupPool::FreeDescriptorSet(MetalDescriptorSet *set) {
  auto it =
      std::find_if(allocated_sets_.begin(), allocated_sets_.end(),
                   [set](const std::unique_ptr<MetalDescriptorSet> &candidate) {
                     return candidate.get() == set;
                   });
  if (it != allocated_sets_.end()) {
    allocated_sets_.erase(it);
  }
}

MetalRHIPipeline::MetalRHIPipeline(IRHIDevice *device,
                                   const RHIPipelineDesc &desc) {
  auto *metal_device = AsMetalDevice(device);
  if (!metal_device) {
    return;
  }
  vertex_push_constant_binding_ = desc.vertex_transient_data_binding;
  fragment_push_constant_binding_ = desc.fragment_transient_data_binding;
  compute_push_constant_binding_ = desc.compute_transient_data_binding;

  std::unordered_map<uint32_t, std::vector<RHIBindGroupLayoutBinding>>
      bindings_by_set;
  for (const auto &binding : desc.bind_group_bindings) {
    bindings_by_set[binding.set].push_back(binding);
  }
  for (auto &[set, bindings] : bindings_by_set) {
    if (set >= descriptor_layouts_.size()) {
      descriptor_layouts_.resize(set + 1);
    }
    descriptor_layouts_[set] =
        std::make_unique<MetalRHIBindGroupLayout>(std::move(bindings));
  }

  if (desc.compute_shader) {
    bind_point_ = RHIPipelineBindPoint::Compute;
    auto *shader = AsMetal<MetalRHIShader>(desc.compute_shader);
    if (!shader || !shader->NativeFunction()) {
      return;
    }
    NS::Error *error = nullptr;
    compute_pipeline_.reset(
        metal_device->NativeDevice()->newComputePipelineState(
            shader->NativeFunction(), &error));
    if (!compute_pipeline_) {
      LOG_ERROR("Failed to create Metal compute pipeline: {}", ToString(error));
    }
    return;
  }

  bind_point_ = RHIPipelineBindPoint::Graphics;
  auto *vertex_shader = AsMetal<MetalRHIShader>(desc.vertex_shader);
  auto *fragment_shader = AsMetal<MetalRHIShader>(desc.fragment_shader);
  if (!vertex_shader || !vertex_shader->NativeFunction()) {
    return;
  }

  MetalPtr<MTL::RenderPipelineDescriptor> pipeline_desc(
      MTL::RenderPipelineDescriptor::alloc()->init());
  pipeline_desc->setVertexFunction(vertex_shader->NativeFunction());
  if (fragment_shader && fragment_shader->NativeFunction()) {
    pipeline_desc->setFragmentFunction(fragment_shader->NativeFunction());
  }
  pipeline_desc->setSampleCount(std::max(1u, desc.sample_count));
  pipeline_desc->setDepthAttachmentPixelFormat(
      ToMetalPixelFormat(desc.depth_attachment_format));

  for (size_t i = 0; i < desc.color_attachments.size(); ++i) {
    const RHIColorAttachmentDesc &attachment = desc.color_attachments[i];
    auto *color_attachment = pipeline_desc->colorAttachments()->object(i);
    color_attachment->setPixelFormat(
        ToMetalPixelFormat(attachment.format));
    color_attachment->setWriteMask(
        ToMetalColorWriteMask(attachment.write_mask));
    color_attachment->setBlendingEnabled(attachment.blend_enable);
    if (attachment.blend_enable) {
      color_attachment->setSourceRGBBlendFactor(
          ToMetalBlendFactor(attachment.source_color_blend_factor));
      color_attachment->setDestinationRGBBlendFactor(
          ToMetalBlendFactor(attachment.destination_color_blend_factor));
      color_attachment->setRgbBlendOperation(
          ToMetalBlendOperation(attachment.color_blend_op));
      color_attachment->setSourceAlphaBlendFactor(
          ToMetalBlendFactor(attachment.source_alpha_blend_factor));
      color_attachment->setDestinationAlphaBlendFactor(
          ToMetalBlendFactor(attachment.destination_alpha_blend_factor));
      color_attachment->setAlphaBlendOperation(
          ToMetalBlendOperation(attachment.alpha_blend_op));
    }
  }

  MetalPtr<MTL::VertexDescriptor> vertex_desc(
      MTL::VertexDescriptor::alloc()->init());
  for (const RHIVertexBinding &binding : desc.vertex_bindings) {
    const uint32_t metal_slot = kMetalVertexBufferSlotBase + binding.binding;
    auto *layout = vertex_desc->layouts()->object(metal_slot);
    layout->setStride(binding.stride);
    layout->setStepRate(1);
    layout->setStepFunction(binding.input_rate == InputRate::Instance
                                ? MTL::VertexStepFunctionPerInstance
                                : MTL::VertexStepFunctionPerVertex);
  }
  for (const RHIVertexAttribute &attribute : desc.vertex_attributes) {
    auto *attr = vertex_desc->attributes()->object(attribute.location);
    attr->setFormat(ToMetalAttributeFormat(attribute.format));
    attr->setOffset(attribute.offset);
    attr->setBufferIndex(kMetalVertexBufferSlotBase + attribute.binding);
  }
  pipeline_desc->setVertexDescriptor(vertex_desc.get());

  NS::Error *error = nullptr;
  render_pipeline_.reset(metal_device->NativeDevice()->newRenderPipelineState(
      pipeline_desc.get(), &error));
  if (!render_pipeline_) {
    LOG_ERROR("Failed to create Metal render pipeline: {}", ToString(error));
  }

  MetalPtr<MTL::DepthStencilDescriptor> depth_desc(
      MTL::DepthStencilDescriptor::alloc()->init());
  depth_desc->setDepthCompareFunction(
      desc.depth_test_enable ? ToMetalCompareFunction(desc.depth_compare_op)
                             : MTL::CompareFunctionAlways);
  depth_desc->setDepthWriteEnabled(desc.depth_write_enable);
  depth_stencil_state_.reset(
      metal_device->NativeDevice()->newDepthStencilState(depth_desc.get()));
  primitive_type_ = ToMetalPrimitiveType(desc.topology);
  cull_mode_ = ToMetalCullMode(desc.cull_mode);
  front_facing_winding_ = ToMetalWinding(desc.front_face);
}

MetalRHIPipeline::~MetalRHIPipeline() = default;

bool MetalRHIPipeline::IsValid() const {
  return NativePipelineHandle() != nullptr;
}

void *MetalRHIPipeline::NativePipelineHandle() const {
  const bool has_pipeline = bind_point_ == RHIPipelineBindPoint::Compute
                                ? compute_pipeline_.get() != nullptr
                                : render_pipeline_.get() != nullptr;
  return has_pipeline ? const_cast<MetalRHIPipeline *>(this) : nullptr;
}

MetalRHIBindGroupLayout *
MetalRHIPipeline::NativeBindGroupLayout(uint32_t set_index) const {
  if (set_index >= descriptor_layouts_.size() ||
      !descriptor_layouts_[set_index]) {
    return nullptr;
  }
  return descriptor_layouts_[set_index].get();
}

MetalRHICommandBuffer::MetalRHICommandBuffer(
    MetalRHIDevice *device, const RHICommandBufferDesc &desc)
    : device_(device), desc_(desc) {}

MetalRHICommandBuffer::~MetalRHICommandBuffer() {
  Reset();
  DrainAutoreleasePool();
}

bool MetalRHICommandBuffer::Begin(
    const RHICommandBufferBeginInfo &begin_info) {
  if (recording_) {
    return false;
  }
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    auto *primary = AsMetal<MetalRHICommandBuffer>(begin_info.primary);
    if (!primary || primary == this ||
        primary->GetLevel() != RHICommandBufferLevel::Primary ||
        primary->device_ != device_ || !primary->recording_) {
      return false;
    }
    render_encoder_ = primary->CreateSecondaryRenderEncoder(this);
    if (!render_encoder_) {
      return false;
    }
    primary_owner_ = primary;
    current_pipeline_ = nullptr;
    index_buffer_ = nullptr;
    index_buffer_offset_ = 0;
    recording_ = true;
    return true;
  }

  if (begin_info.primary || !device_ || !device_->NativeQueue()) {
    return false;
  }
  DrainAutoreleasePool();
  autorelease_pool_ = NS::AutoreleasePool::alloc()->init();
  command_buffer_.reset(device_->NativeQueue()->commandBuffer());
  if (!command_buffer_) {
    return false;
  }
  command_buffer_->retain();
  should_present_current_drawable_ = false;
  active_secondaries_.clear();
  executed_secondary_count_ = 0;
  recording_ = true;
  return true;
}

bool MetalRHICommandBuffer::End() {
  if (!recording_) {
    return false;
  }
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (!render_encoder_) {
      return false;
    }
    render_encoder_->endEncoding();
    render_encoder_ = nullptr;
    recording_ = false;
    return true;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  if (should_present_current_drawable_ && device_->CurrentDrawable() &&
      command_buffer_) {
    command_buffer_->presentDrawable(device_->CurrentDrawable());
  }
  recording_ = false;
  return command_buffer_.get() != nullptr;
}

bool MetalRHICommandBuffer::Clear(const float clear_color[4]) {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return false;
  }
  MTL::Texture *texture = device_ ? device_->CurrentDrawableTexture() : nullptr;
  if (!texture) {
    return false;
  }
  return BeginNativeRendering(
             texture, texture, static_cast<uint32_t>(texture->width()),
             static_cast<uint32_t>(texture->height()), clear_color) &&
         EndNativeRendering(texture);
}

bool MetalRHICommandBuffer::BeginDebugLabel(std::string_view) { return true; }

bool MetalRHICommandBuffer::EndDebugLabel() { return true; }

bool MetalRHICommandBuffer::BeginNativeRendering(void *image_view, void *,
                                                 uint32_t width,
                                                 uint32_t height,
                                                 const float clear_color[4],
                                                 RHIRenderingContents contents) {
  return BeginNativeRendering(image_view, nullptr, width, height,
                              ColorOpsFromClear(clear_color),
                              RHIAttachmentOps::ClearDepthStore(1.0f),
                              contents);
}

bool MetalRHICommandBuffer::BeginNativeRendering(
    void *image_view, void *, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    RHIRenderingContents contents) {
  std::vector<MTL::Texture *> colors = {TextureFromImageView(image_view)};
  return BeginRenderPassWithTextures(
      colors, TextureFromImageView(depth_image_view_), width, height, color_ops,
      depth_ops, false, contents);
}

bool MetalRHICommandBuffer::EndNativeRendering(void *image) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  if (device_ && image == device_->CurrentDrawableTexture()) {
    should_present_current_drawable_ = true;
  }
  return true;
}

bool MetalRHICommandBuffer::BeginSwapchainRendering(IRHISwapchain *swapchain,
                                                    uint32_t image_index,
                                                    const float clear_color[4],
                                                    bool use_depth_attachment,
                                                    RHIRenderingContents contents) {
  return BeginSwapchainRendering(
      swapchain, image_index, ColorOpsFromClear(clear_color),
      use_depth_attachment, RHIAttachmentOps::ClearDepthStore(1.0f), contents);
}

bool MetalRHICommandBuffer::BeginSwapchainRendering(
    IRHISwapchain *swapchain, uint32_t image_index,
    const RHIAttachmentOps &color_ops, bool use_depth_attachment,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain);
  if (!metal_swapchain || !metal_swapchain->IsValid()) {
    return false;
  }
  SetSwapchainDepthAttachment(swapchain, use_depth_attachment);
  return BeginNativeRendering(metal_swapchain->NativeImageView(image_index),
                              metal_swapchain->NativeImage(image_index),
                              swapchain->GetWidth(), swapchain->GetHeight(),
                              color_ops, depth_ops, contents);
}

bool MetalRHICommandBuffer::EndSwapchainRendering(IRHISwapchain *swapchain,
                                                  uint32_t image_index) {
  auto *metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain);
  if (!metal_swapchain || !metal_swapchain->IsValid()) {
    return false;
  }
  return EndNativeRendering(metal_swapchain->NativeImage(image_index));
}

bool MetalRHICommandBuffer::ExecuteSecondaryCommandBuffers(
    const std::vector<IRHICommandBuffer *> &command_buffers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !parallel_render_encoder_ || command_buffers.empty() ||
      executed_secondary_count_ + command_buffers.size() >
          active_secondaries_.size()) {
    return false;
  }
  for (size_t index = 0; index < command_buffers.size(); ++index) {
    auto *secondary =
        AsMetal<MetalRHICommandBuffer>(command_buffers[index]);
    if (!secondary || secondary->device_ != device_ ||
        secondary->GetLevel() != RHICommandBufferLevel::Secondary ||
        secondary->primary_owner_ != this || secondary->recording_ ||
        active_secondaries_[executed_secondary_count_ + index] != secondary) {
      return false;
    }
  }
  // Metal executes child render encoders in creation order when the parallel
  // encoder ends; this call advances the backend-neutral ordered-execution
  // contract after validating every child has finished recording.
  executed_secondary_count_ += command_buffers.size();
  return true;
}

bool MetalRHICommandBuffer::BindNativePipeline(
    void *pipeline, RHIPipelineBindPoint bind_point) {
  current_pipeline_ = static_cast<MetalRHIPipeline *>(pipeline);
  if (!current_pipeline_) {
    return false;
  }
  if (bind_point == RHIPipelineBindPoint::Compute) {
    if (desc_.level != RHICommandBufferLevel::Primary || !command_buffer_) {
      return false;
    }
    EndCurrentEncoder();
    compute_encoder_ = command_buffer_->computeCommandEncoder();
    if (!compute_encoder_ || !current_pipeline_->NativeComputePipeline()) {
      return false;
    }
    compute_encoder_->setComputePipelineState(
        current_pipeline_->NativeComputePipeline());
    return true;
  }
  if (!render_encoder_ || !current_pipeline_->NativeRenderPipeline()) {
    return false;
  }
  render_encoder_->setRenderPipelineState(
      current_pipeline_->NativeRenderPipeline());
  render_encoder_->setDepthStencilState(
      current_pipeline_->NativeDepthStencilState());
  render_encoder_->setCullMode(current_pipeline_->CullMode());
  render_encoder_->setFrontFacingWinding(
      current_pipeline_->FrontFacingWinding());
  return true;
}

bool MetalRHICommandBuffer::BindPipeline(IRHIPipeline *pipeline) {
  auto *metal_pipeline = AsMetal<MetalRHIPipeline>(pipeline);
  if (!metal_pipeline) {
    return false;
  }
  return BindNativePipeline(metal_pipeline->NativePipelineHandle(),
                            metal_pipeline->GetBindPoint());
}

bool MetalRHICommandBuffer::BindVertexBuffer(uint32_t binding,
                                             IRHIBuffer *buffer,
                                             uint64_t offset) {
  if (!render_encoder_) {
    return false;
  }
  auto *metal_buffer = AsMetalBuffer(buffer);
  if (!metal_buffer || !metal_buffer->NativeBuffer()) {
    return false;
  }
  render_encoder_->setVertexBuffer(metal_buffer->NativeBuffer(), offset,
                                   kMetalVertexBufferSlotBase + binding);
  return true;
}

bool MetalRHICommandBuffer::BindIndexBuffer(IRHIBuffer *buffer,
                                            uint64_t offset) {
  index_buffer_ = AsMetalBuffer(buffer);
  index_buffer_offset_ = offset;
  return index_buffer_ != nullptr;
}

bool MetalRHICommandBuffer::SetViewport(float x, float y, float width,
                                        float height, float min_depth,
                                        float max_depth) {
  if (!render_encoder_) {
    return false;
  }
  MTL::Viewport viewport{
      .originX = x,
      .originY = y,
      .width = width,
      .height = height,
      .znear = min_depth,
      .zfar = max_depth,
  };
  render_encoder_->setViewport(viewport);
  return true;
}

bool MetalRHICommandBuffer::SetScissor(int32_t x, int32_t y, uint32_t width,
                                       uint32_t height) {
  if (!render_encoder_) {
    return false;
  }
  MTL::ScissorRect rect{
      .x = static_cast<NS::UInteger>(std::max(0, x)),
      .y = static_cast<NS::UInteger>(std::max(0, y)),
      .width = width,
      .height = height,
  };
  render_encoder_->setScissorRect(rect);
  return true;
}

bool MetalRHICommandBuffer::PushNativeConstants(uint32_t stage_flags,
                                                uint32_t offset, uint32_t size,
                                                const void *data) {
  if (!data || offset != 0 || size == 0) {
    return false;
  }
  if (render_encoder_) {
    if (stage_flags & ShaderStage::Vertex) {
      const uint32_t binding =
          current_pipeline_ ? current_pipeline_->VertexPushConstantBinding()
                            : 0;
      render_encoder_->setVertexBytes(data, size, binding);
    }
    if (stage_flags & ShaderStage::Fragment) {
      const uint32_t binding =
          current_pipeline_ ? current_pipeline_->FragmentPushConstantBinding()
                            : 0;
      render_encoder_->setFragmentBytes(data, size, binding);
    }
  } else if (compute_encoder_) {
    const uint32_t binding =
        current_pipeline_ ? current_pipeline_->ComputePushConstantBinding() : 0;
    compute_encoder_->setBytes(data, size, binding);
  }
  return true;
}

bool MetalRHICommandBuffer::SetTransientShaderData(
    IRHIPipeline *pipeline, uint32_t stage_flags, uint32_t offset,
    uint32_t size, const void *data) {
  if (!pipeline) {
    return false;
  }
  return PushNativeConstants(stage_flags, offset, size, data);
}

bool MetalRHICommandBuffer::Draw(uint32_t vertex_count, uint32_t instance_count,
                                 uint32_t first_vertex,
                                 uint32_t first_instance) {
  if (!render_encoder_ || !current_pipeline_) {
    return false;
  }
  render_encoder_->drawPrimitives(current_pipeline_->PrimitiveType(),
                                  first_vertex, vertex_count, instance_count,
                                  first_instance);
  return true;
}

bool MetalRHICommandBuffer::DrawIndexed(uint32_t index_count,
                                        uint32_t instance_count,
                                        uint32_t first_index,
                                        int32_t vertex_offset,
                                        uint32_t first_instance) {
  if (!render_encoder_ || !current_pipeline_ || !index_buffer_ ||
      !index_buffer_->NativeBuffer()) {
    return false;
  }
  const uint64_t offset = index_buffer_offset_ +
                          static_cast<uint64_t>(first_index) * sizeof(uint32_t);
  render_encoder_->drawIndexedPrimitives(
      current_pipeline_->PrimitiveType(), index_count, MTL::IndexTypeUInt32,
      index_buffer_->NativeBuffer(), offset, instance_count, vertex_offset,
      first_instance);
  return true;
}

bool MetalRHICommandBuffer::BindBindGroup(IRHIPipeline *pipeline,
                                          IRHIBindGroup *bind_group, uint32_t) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!pipeline || !metal_bind_group || !metal_bind_group->IsValid()) {
    return false;
  }
  ApplyDescriptorSet(metal_bind_group->NativeDescriptorSet(),
                     pipeline->GetBindPoint());
  return true;
}

bool MetalRHICommandBuffer::Dispatch(uint32_t group_count_x,
                                     uint32_t group_count_y,
                                     uint32_t group_count_z) {
  if (desc_.level != RHICommandBufferLevel::Primary || !compute_encoder_) {
    return false;
  }
  compute_encoder_->dispatchThreadgroups(
      MTL::Size::Make(group_count_x, group_count_y, group_count_z),
      MTL::Size::Make(8, 8, 1));
  return true;
}

bool MetalRHICommandBuffer::ComputeMemoryBarrier() {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return false;
  }
  if (compute_encoder_) {
    compute_encoder_->memoryBarrier(MTL::BarrierScopeBuffers |
                                    MTL::BarrierScopeTextures);
  }
  return true;
}

bool MetalRHICommandBuffer::ResourceBarrier(
    const std::vector<RHITextureBarrier> &texture_barriers,
    const std::vector<RHIBufferBarrier> &buffer_barriers,
    const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (compute_encoder_ &&
      (!texture_barriers.empty() || !buffer_barriers.empty() ||
       !backbuffer_barriers.empty())) {
    compute_encoder_->memoryBarrier(MTL::BarrierScopeBuffers |
                                    MTL::BarrierScopeTextures);
  }
  for (const RHITextureBarrier &barrier : texture_barriers) {
    if (!barrier.texture) {
      return false;
    }
    if (barrier.base_layer >= barrier.texture->GetLayerCount()) {
      return false;
    }
    const uint32_t layer_count =
        barrier.layer_count == 0
            ? barrier.texture->GetLayerCount() - barrier.base_layer
            : barrier.layer_count;
    if (barrier.base_mip >= barrier.texture->GetMipLevels()) {
      return false;
    }
    const uint32_t mip_count =
        barrier.mip_count == 0
            ? barrier.texture->GetMipLevels() - barrier.base_mip
            : barrier.mip_count;
    if (barrier.base_layer + layer_count > barrier.texture->GetLayerCount() ||
        barrier.base_mip + mip_count > barrier.texture->GetMipLevels()) {
      return false;
    }
    for (uint32_t layer = barrier.base_layer;
         layer < barrier.base_layer + layer_count; ++layer) {
      for (uint32_t mip = barrier.base_mip; mip < barrier.base_mip + mip_count;
           ++mip) {
        barrier.texture->SetState(barrier.after_state, layer, mip);
      }
    }
  }
  for (const RHIBufferBarrier &barrier : buffer_barriers) {
    if (!barrier.buffer || !barrier.buffer->IsValid() ||
        barrier.offset >= barrier.buffer->GetSize()) {
      return false;
    }
    const size_t barrier_size = barrier.size == 0
                                    ? barrier.buffer->GetSize() - barrier.offset
                                    : barrier.size;
    if (barrier_size == 0 ||
        barrier_size > barrier.buffer->GetSize() - barrier.offset) {
      return false;
    }
  }
  for (const RHIBackbufferBarrier &barrier : backbuffer_barriers) {
    if (!barrier.swapchain ||
        barrier.image_index >= barrier.swapchain->GetImageCount()) {
      return false;
    }
  }
  return true;
}

bool MetalRHICommandBuffer::BeginDepthRendering(IRHITexture *texture,
                                                uint32_t layer, uint32_t width,
                                                uint32_t height,
                                                float clear_depth,
                                                RHIRenderingContents contents) {
  return BeginDepthRendering(texture, layer, width, height,
                             RHIAttachmentOps::ClearDepthStore(clear_depth),
                             contents);
}

bool MetalRHICommandBuffer::BeginDepthRendering(
    IRHITexture *texture, uint32_t layer, uint32_t width, uint32_t height,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *metal_texture = AsMetalTexture(texture);
  if (!metal_texture) {
    return false;
  }
  auto *depth_texture = metal_texture->NativeLayerTexture(layer);
  return BeginRenderPassWithTextures({}, depth_texture, width, height,
                                     RHIAttachmentOps::DontCare(), depth_ops,
                                     true, contents);
}

bool MetalRHICommandBuffer::EndDepthRendering(IRHITexture *texture,
                                              uint32_t layer) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  if (texture) {
    texture->SetState(RHITextureState::ShaderRead, layer);
  }
  return true;
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const float clear_color[4], float clear_depth,
    RHIRenderingContents contents) {
  return BeginTextureRendering(color_texture, depth_texture, width, height,
                               ColorOpsFromClear(clear_color),
                               RHIAttachmentOps::ClearDepthStore(clear_depth),
                               contents);
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const RHIAttachmentOps &color_ops,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  std::vector<IRHITexture *> color_textures;
  if (color_texture) {
    color_textures.push_back(color_texture);
  }
  return BeginTextureRendering(color_textures, depth_texture, width, height,
                               color_ops, depth_ops, contents);
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const float clear_color[4], float clear_depth,
    RHIRenderingContents contents) {
  return BeginTextureRendering(color_textures, depth_texture, width, height,
                               ColorOpsFromClear(clear_color),
                               RHIAttachmentOps::ClearDepthStore(clear_depth),
                               contents);
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    RHIRenderingContents contents) {
  std::vector<MTL::Texture *> metal_colors;
  metal_colors.reserve(color_textures.size());
  for (IRHITexture *texture : color_textures) {
    auto *metal_texture = AsMetalTexture(texture);
    if (metal_texture) {
      metal_colors.push_back(metal_texture->NativeTexture());
    }
  }
  MTL::Texture *metal_depth = nullptr;
  if (auto *depth = AsMetalTexture(depth_texture)) {
    metal_depth = depth->NativeTexture();
  }
  return BeginRenderPassWithTextures(metal_colors, metal_depth, width, height,
                                     color_ops, depth_ops,
                                     metal_colors.empty(), contents);
}

bool MetalRHICommandBuffer::EndTextureRendering(IRHITexture *color_texture,
                                                IRHITexture *depth_texture) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  return EndTextureRendering(colors, depth_texture);
}

bool MetalRHICommandBuffer::EndTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  for (IRHITexture *texture : color_textures) {
    if (texture) {
      texture->SetState(RHITextureState::ShaderRead);
    }
  }
  if (depth_texture) {
    depth_texture->SetState(RHITextureState::ShaderRead);
  }
  return true;
}

void MetalRHICommandBuffer::SetNativeDepthAttachment(void *depth_image,
                                                     void *depth_image_view) {
  depth_image_ = depth_image;
  depth_image_view_ = depth_image_view;
}

void MetalRHICommandBuffer::SetSwapchainDepthAttachment(
    IRHISwapchain *swapchain, bool enabled) {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return;
  }
  auto *metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain);
  SetNativeDepthAttachment(
      enabled && metal_swapchain ? metal_swapchain->NativeDepthImage()
                                 : nullptr,
      enabled && metal_swapchain ? metal_swapchain->NativeDepthImageView()
                                 : nullptr);
}

void MetalRHICommandBuffer::Reset() {
  EndCurrentEncoder();
  command_buffer_.reset();
  current_pipeline_ = nullptr;
  index_buffer_ = nullptr;
  index_buffer_offset_ = 0;
  should_present_current_drawable_ = false;
  primary_owner_ = nullptr;
  active_secondaries_.clear();
  executed_secondary_count_ = 0;
  recording_ = false;
  DrainAutoreleasePool();
}

void MetalRHICommandBuffer::DrainAutoreleasePool() {
  if (autorelease_pool_) {
    autorelease_pool_->drain();
    autorelease_pool_ = nullptr;
  }
}

bool MetalRHICommandBuffer::BeginRenderPassWithTextures(
    const std::vector<MTL::Texture *> &color_textures,
    MTL::Texture *depth_texture, uint32_t width, uint32_t height,
    const float clear_color[4], float clear_depth, bool depth_only,
    RHIRenderingContents contents) {
  return BeginRenderPassWithTextures(
      color_textures, depth_texture, width, height,
      ColorOpsFromClear(clear_color),
      RHIAttachmentOps::ClearDepthStore(clear_depth), depth_only, contents);
}

bool MetalRHICommandBuffer::BeginRenderPassWithTextures(
    const std::vector<MTL::Texture *> &color_textures,
    MTL::Texture *depth_texture, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    bool depth_only, RHIRenderingContents contents) {
  // Metal's depth write permission is in the PSO; no separate read-only view.
  // Load/Store preserves the attachment while the Gaussian PSO disables writes.
  if (depth_ops.depth_read_only && (depth_ops.load_op != RHIAttachmentLoadOp::Load ||
      depth_ops.store_op != RHIAttachmentStoreOp::Store)) return false;
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !command_buffer_) {
    return false;
  }
  EndCurrentEncoder();
  MTL::RenderPassDescriptor *desc =
      MTL::RenderPassDescriptor::renderPassDescriptor();
  if (!desc) {
    return false;
  }
  for (size_t i = 0; i < color_textures.size(); ++i) {
    if (!color_textures[i]) {
      continue;
    }
    auto *attachment = desc->colorAttachments()->object(i);
    attachment->setTexture(color_textures[i]);
    attachment->setLoadAction(ToMetalLoadAction(color_ops.load_op));
    attachment->setStoreAction(ToMetalStoreAction(color_ops.store_op));
    if (color_ops.load_op == RHIAttachmentLoadOp::Clear) {
      attachment->setClearColor(MTL::ClearColor::Make(
          color_ops.clear_value.color[0], color_ops.clear_value.color[1],
          color_ops.clear_value.color[2], color_ops.clear_value.color[3]));
    }
  }
  if (depth_texture) {
    auto *attachment = desc->depthAttachment();
    attachment->setTexture(depth_texture);
    attachment->setLoadAction(ToMetalLoadAction(depth_ops.load_op));
    attachment->setStoreAction(ToMetalStoreAction(depth_ops.store_op));
    attachment->setClearDepth(depth_ops.clear_value.depth);
  }
  active_secondaries_.clear();
  executed_secondary_count_ = 0;
  if (contents == RHIRenderingContents::SecondaryCommandBuffers) {
    parallel_render_encoder_ =
        command_buffer_->parallelRenderCommandEncoder(desc);
    if (!parallel_render_encoder_) {
      return false;
    }
  } else {
    render_encoder_ = command_buffer_->renderCommandEncoder(desc);
    if (!render_encoder_) {
      return false;
    }
    SetViewport(0.0f, 0.0f, static_cast<float>(width),
                static_cast<float>(height), 0.0f, 1.0f);
    SetScissor(0, 0, width, height);
  }
  (void)depth_only;
  return true;
}

MTL::RenderCommandEncoder *MetalRHICommandBuffer::CreateSecondaryRenderEncoder(
    MetalRHICommandBuffer *secondary) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !parallel_render_encoder_ || !secondary) {
    return nullptr;
  }
  MTL::RenderCommandEncoder *encoder =
      parallel_render_encoder_->renderCommandEncoder();
  if (encoder) {
    active_secondaries_.push_back(secondary);
  }
  return encoder;
}

void MetalRHICommandBuffer::EndCurrentEncoder() {
  if (render_encoder_) {
    render_encoder_->endEncoding();
    render_encoder_ = nullptr;
  }
  if (compute_encoder_) {
    compute_encoder_->endEncoding();
    compute_encoder_ = nullptr;
  }
  if (blit_encoder_) {
    blit_encoder_->endEncoding();
    blit_encoder_ = nullptr;
  }
  if (parallel_render_encoder_) {
    parallel_render_encoder_->endEncoding();
    parallel_render_encoder_ = nullptr;
  }
}

void MetalRHICommandBuffer::ApplyDescriptorSet(
    MetalDescriptorSet *set, RHIPipelineBindPoint bind_point) {
  if (!set) {
    return;
  }
  for (const auto &[key, resource] : set->resources()) {
    (void)key;
    const uint32_t native_binding = resource.binding;
    if (resource.type == RHIDescriptorType::CombinedImageSampler) {
      auto *texture = AsMetalTexture(resource.texture);
      auto *sampler = AsMetalSampler(resource.sampler);
      if (bind_point == RHIPipelineBindPoint::Graphics && render_encoder_) {
        render_encoder_->setVertexTexture(
            texture ? texture->NativeTexture() : nullptr, native_binding);
        render_encoder_->setFragmentTexture(
            texture ? texture->NativeTexture() : nullptr, native_binding);
        render_encoder_->setVertexSamplerState(
            sampler ? sampler->NativeSampler() : nullptr, native_binding);
        render_encoder_->setFragmentSamplerState(
            sampler ? sampler->NativeSampler() : nullptr, native_binding);
      } else if (bind_point == RHIPipelineBindPoint::Compute &&
                 compute_encoder_) {
        compute_encoder_->setTexture(
            texture ? texture->NativeTexture() : nullptr, native_binding);
        compute_encoder_->setSamplerState(
            sampler ? sampler->NativeSampler() : nullptr, native_binding);
      }
    } else {
      auto *buffer = AsMetalBuffer(resource.buffer);
      if (bind_point == RHIPipelineBindPoint::Graphics && render_encoder_) {
        render_encoder_->setVertexBuffer(buffer ? buffer->NativeBuffer()
                                                : nullptr,
                                         resource.offset, native_binding);
        render_encoder_->setFragmentBuffer(buffer ? buffer->NativeBuffer()
                                                  : nullptr,
                                           resource.offset, native_binding);
      } else if (bind_point == RHIPipelineBindPoint::Compute &&
                 compute_encoder_) {
        compute_encoder_->setBuffer(buffer ? buffer->NativeBuffer() : nullptr,
                                    resource.offset, native_binding);
      }
    }
  }
}

} // namespace leisure
