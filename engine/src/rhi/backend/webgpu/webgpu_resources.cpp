#include <algorithm>
#include <bit>
#include <cstring>

#include "../../image_readback.h"
#include "webgpu_backend.h"
#include "webgpu_interop.h"

namespace leisure::webgpu {
namespace {

constexpr size_t Align(size_t size, size_t alignment) {
  return (size + alignment - 1) & ~(alignment - 1);
}

wgpu::Buffer Staging(Device& device, size_t size) {
  wgpu::BufferDescriptor desc;
  desc.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
  desc.size = size;
  return device.handle.CreateBuffer(&desc);
}

const uint8_t* Map(Device& device, const wgpu::Buffer& buffer) {
  bool ready = false;
  auto future = buffer.MapAsync(
      wgpu::MapMode::Read, 0, buffer.GetSize(), wgpu::CallbackMode::WaitAnyOnly,
      [&](wgpu::MapAsyncStatus status, wgpu::StringView) {
        if (status == wgpu::MapAsyncStatus::Success) ready = true;
      });
  if (device.instance.WaitAny(future, UINT64_MAX) !=
          wgpu::WaitStatus::Success ||
      !ready)
    return nullptr;
  return static_cast<const uint8_t*>(buffer.GetConstMappedRange());
}

void Submit(Device& device, const wgpu::CommandEncoder& encoder) {
  auto command = encoder.Finish();
  device.queue.handle.Submit(1, &command);
}

bool Compressed(RHIFormat format) {
  return format >= RHIFormat::BC1_RGB_UNORM_BLOCK &&
         format <= RHIFormat::ASTC_4x4_SRGB_BLOCK;
}

uint32_t BlockBytes(RHIFormat format) {
  switch (format) {
    case RHIFormat::R8_UNORM:
      return 1;
    case RHIFormat::R16G16B16A16_SFLOAT:
    case RHIFormat::R32G32_SFLOAT:
    case RHIFormat::BC1_RGB_UNORM_BLOCK:
    case RHIFormat::BC1_RGB_SRGB_BLOCK:
    case RHIFormat::BC1_RGBA_UNORM_BLOCK:
    case RHIFormat::BC1_RGBA_SRGB_BLOCK:
    case RHIFormat::BC4_UNORM_BLOCK:
    case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
    case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
      return 8;
    case RHIFormat::R32G32B32A32_UINT:
    case RHIFormat::R32G32B32A32_SFLOAT:
      return 16;
    default:
      return Compressed(format) ? 16 : 4;
  }
}

struct CopyLayout {
  CopyLayout(uint32_t width, uint32_t height, RHIFormat format) {
    const uint32_t block = Compressed(format) ? 4 : 1;
    extent = {Align(width, block), Align(height, block), 1};
    bytes = extent.width / block * BlockBytes(format);
    rows = extent.height / block;
  }
  wgpu::Extent3D extent;
  size_t bytes, rows;
};

wgpu::Buffer CopyTexture(Device& device, const wgpu::CommandEncoder& encoder,
                         const wgpu::Texture& texture, uint32_t layer,
                         uint32_t mip, const CopyLayout& layout) {
  wgpu::TexelCopyTextureInfo source;
  source.texture = texture;
  source.mipLevel = mip;
  source.origin.z = layer;
  if (texture.GetFormat() == wgpu::TextureFormat::Depth32Float)
    source.aspect = wgpu::TextureAspect::DepthOnly;
  wgpu::TexelCopyBufferInfo dest;
  dest.layout.bytesPerRow = Align(layout.bytes, 256);
  dest.buffer = Staging(device, dest.layout.bytesPerRow * layout.rows);
  encoder.CopyTextureToBuffer(&source, &dest, &layout.extent);
  return dest.buffer;
}

class ImageReadback final : public IRHIImageReadback {
 public:
  explicit ImageReadback(Device& device) : device_(device) {}
  bool Read(RHISwapchainCapture& out) override {
    if (!buffer) return false;
    const auto* data = Map(device_, buffer);
    if (!data) return false;
    bool copied =
        layout.Copy(data, buffer.GetSize(), Align(layout.RowSize(), 256), out);
    buffer.Unmap();
    return copied;
  }
  wgpu::Buffer buffer;
  detail::ImageReadbackLayout layout;

 private:
  Device& device_;
};

RHITextureDataDesc TextureDesc(uint32_t width, uint32_t height,
                               RHIFormat format, RHITextureUsage usage,
                               const void* data) {
  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = format;
  desc.usage = usage;
  if (data) {
    CopyLayout layout(width, height, format);
    desc.subresources.push_back(
        {data, layout.bytes * layout.rows, width, height});
  }
  return desc;
}

RHITextureDataDesc CubeDesc(uint32_t size, RHIFormat format,
                            RHITextureUsage usage, uint32_t levels,
                            const CubeMapFaceData* faces) {
  auto desc = TextureDesc(size, size, format, usage, nullptr);
  desc.layers = 6;
  desc.cube_compatible = true;
  desc.mip_levels = levels;
  if (faces) {
    CopyLayout layout(size, size, format);
    for (uint32_t i = 0; i < 6; ++i) {
      desc.subresources.push_back({faces[i].data, layout.bytes * layout.rows,
                                   faces[i].width, faces[i].height, 1, 0, i});
    }
  }
  return desc;
}

wgpu::AddressMode Address(RHISamplerAddressMode mode) {
  switch (mode) {
    case RHISamplerAddressMode::Repeat:
      return wgpu::AddressMode::Repeat;
    case RHISamplerAddressMode::MirroredRepeat:
      return wgpu::AddressMode::MirrorRepeat;
    default:
      return wgpu::AddressMode::ClampToEdge;
  }
}
}  // namespace

std::unique_ptr<IRHIImageReadback> RecordReadback(
    Device& device, const wgpu::CommandEncoder& encoder,
    const wgpu::Texture& texture, RHIFormat format) {
  if (!texture) return nullptr;
  auto capture = std::make_unique<ImageReadback>(device);
  if (!capture->layout.Set(texture.GetWidth(), texture.GetHeight(), format))
    return nullptr;
  capture->buffer =
      CopyTexture(device, encoder, texture, 0, 0,
                  {texture.GetWidth(), texture.GetHeight(), format});
  return capture;
}

Buffer::Buffer(IRHIDevice* device, const RHIBufferDesc& desc)
    : device_(Cast<Device>(device)), size_(desc.size) {
  if (!device_ || !size_ || size_ > SIZE_MAX - 3 ||
      size_ > device_->limits.maxBufferSize || desc.initial_data_size > size_)
    return;
  wgpu::BufferDescriptor native;
  native.size = Align(size_, 4);
  native.label = std::string_view(desc.debug_name);
  native.usage = wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::CopyDst;
  using Usage = RHIBufferUsage;
  auto has = [&](Usage flag) { return bool(desc.usage & flag); };
  if (has(Usage::Vertex)) native.usage |= wgpu::BufferUsage::Vertex;
  if (has(Usage::Index)) native.usage |= wgpu::BufferUsage::Index;
  if (has(Usage::Storage)) native.usage |= wgpu::BufferUsage::Storage;
  if (has(Usage::Uniform)) native.usage |= wgpu::BufferUsage::Uniform;
  if (has(Usage::Indirect)) native.usage |= wgpu::BufferUsage::Indirect;
  handle = device_->handle.CreateBuffer(&native);
  if (desc.initial_data &&
      !UpdateData(desc.initial_data,
                  desc.initial_data_size ? desc.initial_data_size : size_, 0))
    handle = nullptr;
}

bool Buffer::UpdateData(const void* data, size_t size, size_t offset) {
  if (!handle || !data || !size || offset > size_ || size > size_ - offset)
    return false;
  if ((offset | size) % 4 == 0) {
    device_->queue.handle.WriteBuffer(handle, offset, data, size);
    return true;
  }
  // The RHI accepts byte patches. Only unaligned edges need preservation.
  const size_t start = offset & ~size_t(3);
  const size_t end = Align(offset + size, 4);
  std::vector<uint8_t> aligned(end - start);
  if ((start != offset || (offset + size != end && offset + size < size_)) &&
      !ReadData(aligned.data(), std::min(end, size_) - start, start))
    return false;
  std::memcpy(aligned.data() + offset - start, data, size);
  device_->queue.handle.WriteBuffer(handle, start, aligned.data(),
                                    aligned.size());
  return true;
}

bool Buffer::ReadData(void* out, size_t size, size_t offset) const {
  if (!handle || !out || !size || offset > size_ || size > size_ - offset)
    return false;
  const size_t start = offset & ~size_t(3);
  const size_t bytes = Align(offset + size, 4) - start;
  auto buffer = Staging(*device_, bytes);
  auto encoder = device_->handle.CreateCommandEncoder();
  encoder.CopyBufferToBuffer(handle, start, buffer, 0, bytes);
  Submit(*device_, encoder);
  auto* data = Map(*device_, buffer);
  if (!data) return false;
  std::memcpy(out, data + offset - start, size);
  buffer.Unmap();
  return true;
}

wgpu::TextureFormat Format(RHIFormat format) {
  switch (format) {
    case RHIFormat::R8_UNORM:
      return wgpu::TextureFormat::R8Unorm;
    case RHIFormat::R8G8B8A8_UNORM:
      return wgpu::TextureFormat::RGBA8Unorm;
    case RHIFormat::R8G8B8A8_SRGB:
      return wgpu::TextureFormat::RGBA8UnormSrgb;
    case RHIFormat::B8G8R8A8_UNORM:
      return wgpu::TextureFormat::BGRA8Unorm;
    case RHIFormat::B8G8R8A8_SRGB:
      return wgpu::TextureFormat::BGRA8UnormSrgb;
    case RHIFormat::R16G16_SFLOAT:
      return wgpu::TextureFormat::RG16Float;
    case RHIFormat::R16G16B16A16_SFLOAT:
      return wgpu::TextureFormat::RGBA16Float;
    case RHIFormat::R32_SFLOAT:
      return wgpu::TextureFormat::R32Float;
    case RHIFormat::R32G32_SFLOAT:
      return wgpu::TextureFormat::RG32Float;
    case RHIFormat::R32G32B32_SFLOAT:
      return wgpu::TextureFormat::Undefined;
    case RHIFormat::R32G32B32A32_SFLOAT:
      return wgpu::TextureFormat::RGBA32Float;
    case RHIFormat::R32G32B32A32_UINT:
      return wgpu::TextureFormat::RGBA32Uint;
    case RHIFormat::D32_SFLOAT:
      return wgpu::TextureFormat::Depth32Float;
    case RHIFormat::BC1_RGB_UNORM_BLOCK:
      return wgpu::TextureFormat::BC1RGBAUnorm;
    case RHIFormat::BC1_RGB_SRGB_BLOCK:
      return wgpu::TextureFormat::BC1RGBAUnormSrgb;
    case RHIFormat::BC1_RGBA_UNORM_BLOCK:
      return wgpu::TextureFormat::BC1RGBAUnorm;
    case RHIFormat::BC1_RGBA_SRGB_BLOCK:
      return wgpu::TextureFormat::BC1RGBAUnormSrgb;
    case RHIFormat::BC2_UNORM_BLOCK:
      return wgpu::TextureFormat::BC2RGBAUnorm;
    case RHIFormat::BC2_SRGB_BLOCK:
      return wgpu::TextureFormat::BC2RGBAUnormSrgb;
    case RHIFormat::BC3_UNORM_BLOCK:
      return wgpu::TextureFormat::BC3RGBAUnorm;
    case RHIFormat::BC3_SRGB_BLOCK:
      return wgpu::TextureFormat::BC3RGBAUnormSrgb;
    case RHIFormat::BC4_UNORM_BLOCK:
      return wgpu::TextureFormat::BC4RUnorm;
    case RHIFormat::BC5_UNORM_BLOCK:
      return wgpu::TextureFormat::BC5RGUnorm;
    case RHIFormat::BC6H_UFLOAT_BLOCK:
      return wgpu::TextureFormat::BC6HRGBUfloat;
    case RHIFormat::BC6H_SFLOAT_BLOCK:
      return wgpu::TextureFormat::BC6HRGBFloat;
    case RHIFormat::BC7_UNORM_BLOCK:
      return wgpu::TextureFormat::BC7RGBAUnorm;
    case RHIFormat::BC7_SRGB_BLOCK:
      return wgpu::TextureFormat::BC7RGBAUnormSrgb;
    case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
      return wgpu::TextureFormat::ETC2RGB8Unorm;
    case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
      return wgpu::TextureFormat::ETC2RGB8UnormSrgb;
    case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
      return wgpu::TextureFormat::ETC2RGBA8Unorm;
    case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
      return wgpu::TextureFormat::ETC2RGBA8UnormSrgb;
    case RHIFormat::ASTC_4x4_UNORM_BLOCK:
      return wgpu::TextureFormat::ASTC4x4Unorm;
    case RHIFormat::ASTC_4x4_SRGB_BLOCK:
      return wgpu::TextureFormat::ASTC4x4UnormSrgb;
    default:
      return wgpu::TextureFormat::Undefined;
  }
}

bool Device::SupportsTextureFormat(RHIFormat format) const {
  if (!handle || Format(format) == wgpu::TextureFormat::Undefined) return false;
  if (!Compressed(format)) return true;
  if (format <= RHIFormat::BC7_SRGB_BLOCK)
    return handle.HasFeature(wgpu::FeatureName::TextureCompressionBC);
  if (format <= RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK)
    return handle.HasFeature(wgpu::FeatureName::TextureCompressionETC2);
  return handle.HasFeature(wgpu::FeatureName::TextureCompressionASTC);
}

RHITextureFormatFeatureFlags Device::GetTextureFormatFeatures(
    RHIFormat format) const {
  using Feature = RHITextureFormatFeature;
  if (!SupportsTextureFormat(format)) return 0;
  auto flags = TextureFormatFeature(Feature::Sampled) |
               TextureFormatFeature(Feature::TransferSrc);
  if (format == RHIFormat::D32_SFLOAT)
    return flags | TextureFormatFeature(Feature::DepthAttachment);
  flags |= TextureFormatFeature(Feature::TransferDst);
  if (!Compressed(format))
    flags |= TextureFormatFeature(Feature::ColorAttachment);
  const bool fp32 = format == RHIFormat::R32_SFLOAT ||
                    format == RHIFormat::R32G32_SFLOAT ||
                    format == RHIFormat::R32G32B32A32_SFLOAT;
  if (fp32 || format == RHIFormat::R8G8B8A8_UNORM ||
      format == RHIFormat::R16G16B16A16_SFLOAT ||
      format == RHIFormat::R32G32B32A32_UINT)
    flags |= TextureFormatFeature(Feature::Storage);
  if (format != RHIFormat::R32G32B32A32_UINT &&
      (!fp32 || handle.HasFeature(wgpu::FeatureName::Float32Filterable)))
    flags |= TextureFormatFeature(Feature::LinearFiltering);
  return flags;
}

Texture::Texture(IRHIDevice* device, uint32_t w, uint32_t h, RHIFormat format,
                 RHITextureUsage usage, const void* data)
    : Texture(device, TextureDesc(w, h, format, usage, data)) {}

Texture::Texture(IRHIDevice* device, uint32_t w, uint32_t h, uint32_t layers,
                 RHIFormat format, RHITextureUsage usage)
    : Texture(device, RHITextureDataDesc{.width = w,
                                         .height = h,
                                         .layers = layers,
                                         .format = format,
                                         .usage = usage,
                                         .optimized_clear_value = {},
                                         .subresources = {}}) {}

Texture::Texture(IRHIDevice* device, uint32_t size, RHIFormat format,
                 RHITextureUsage usage, uint32_t levels,
                 const CubeMapFaceData* faces)
    : Texture(device, CubeDesc(size, format, usage, levels, faces)) {}

Texture::Texture(IRHIDevice* owner, const RHITextureDataDesc& desc)
    : device_(Cast<Device>(owner)),
      width_(desc.width),
      height_(desc.height),
      layers_(desc.layers),
      levels_(desc.mip_levels),
      format_(desc.format) {
  if (!device_ || !width_ || !height_ || !layers_ || !levels_ ||
      desc.depth != 1 ||
      std::max(width_, height_) > device_->limits.maxTextureDimension2D ||
      levels_ >
          static_cast<uint32_t>(std::bit_width(std::max(width_, height_))) ||
      layers_ > device_->limits.maxTextureArrayLayers ||
      !device_->SupportsTextureFormat(format_) ||
      (desc.cube_compatible && (layers_ != 6 || width_ != height_)) ||
      (Compressed(format_) && (width_ % 4 || height_ % 4)))
    return;
  wgpu::TextureDescriptor native;
  native.size = {width_, height_, layers_};
  native.mipLevelCount = levels_;
  native.format = Format(format_);
  native.usage = wgpu::TextureUsage::CopySrc;
  if (format_ != RHIFormat::D32_SFLOAT)
    native.usage |= wgpu::TextureUsage::CopyDst;
  using Usage = RHITextureUsage;
  using Feature = RHITextureFormatFeature;
  const auto features = device_->GetTextureFormatFeatures(format_);
  const auto unsupported = [&](Usage usage, Feature feature) {
    return bool(desc.usage & usage) &&
           !HasTextureFormatFeatures(features, TextureFormatFeature(feature));
  };
  if (unsupported(Usage::ColorAttachment, Feature::ColorAttachment) ||
      unsupported(Usage::DepthAttachment, Feature::DepthAttachment) ||
      unsupported(Usage::Storage, Feature::Storage))
    return;
  if (bool(desc.usage & Usage::Sampled))
    native.usage |= wgpu::TextureUsage::TextureBinding;
  if (bool(desc.usage & (Usage::ColorAttachment | Usage::DepthAttachment)))
    native.usage |= wgpu::TextureUsage::RenderAttachment;
  if (bool(desc.usage & Usage::Storage))
    native.usage |= wgpu::TextureUsage::StorageBinding;
  handle = device_->handle.CreateTexture(&native);
  if (!handle) return;
  states_.resize(layers_ * levels_, RHITextureState::Undefined);
  for (const auto& sub : desc.subresources) {
    if (!sub.data || sub.array_layer >= layers_ || sub.mip_level >= levels_ ||
        sub.width != std::max(1u, width_ >> sub.mip_level) ||
        sub.height != std::max(1u, height_ >> sub.mip_level) ||
        sub.depth != 1 || format_ == RHIFormat::D32_SFLOAT)
      return;
    CopyLayout layout(sub.width, sub.height, format_);
    if (sub.data_size < layout.bytes * layout.rows) return;
    wgpu::TexelCopyBufferLayout src;
    src.bytesPerRow = layout.bytes;
    src.rowsPerImage = layout.rows;
    wgpu::TexelCopyTextureInfo dest;
    dest.texture = handle;
    dest.mipLevel = sub.mip_level;
    dest.origin.z = sub.array_layer;
    device_->queue.handle.WriteTexture(&dest, sub.data, sub.data_size, &src,
                                       &layout.extent);
    SetState(RHITextureState::ShaderRead, sub.array_layer, sub.mip_level);
  }
  wgpu::TextureViewDescriptor view_desc;
  view_desc.dimension = desc.cube_compatible ? wgpu::TextureViewDimension::Cube
                        : layers_ > 1 ? wgpu::TextureViewDimension::e2DArray
                                      : wgpu::TextureViewDimension::e2D;
  view = handle.CreateView(&view_desc);
}

wgpu::TextureView Texture::Attachment(uint32_t layer, uint32_t mip) {
  if (!view || layer >= layers_ || mip >= levels_) return nullptr;
  if (layers_ == 1 && levels_ == 1) return view;
  if (attachments_.empty()) attachments_.resize(states_.size());
  auto& attachment = attachments_[layer * levels_ + mip];
  if (!attachment) {
    wgpu::TextureViewDescriptor desc;
    desc.dimension = wgpu::TextureViewDimension::e2D;
    desc.baseMipLevel = mip;
    desc.mipLevelCount = 1;
    desc.baseArrayLayer = layer;
    desc.arrayLayerCount = 1;
    attachment = handle.CreateView(&desc);
  }
  return attachment;
}

wgpu::TextureView Texture::SampledView(RHISampledTextureDimension dimension) {
  if (dimension != RHISampledTextureDimension::Texture2DArray || layers_ > 1)
    return view;
  if (!array_view_) {
    wgpu::TextureViewDescriptor desc;
    desc.dimension = wgpu::TextureViewDimension::e2DArray;
    array_view_ = handle.CreateView(&desc);
  }
  return array_view_;
}

RHITextureState Texture::GetState(uint32_t layer, uint32_t mip) const {
  if (layer >= layers_ || mip >= levels_ || states_.empty())
    return RHITextureState::Undefined;
  return states_[layer * levels_ + mip];
}

void Texture::SetState(RHITextureState state, uint32_t layer, uint32_t mip) {
  if (layer < layers_ && mip < levels_ && !states_.empty())
    states_[layer * levels_ + mip] = state;
}

bool Texture::ReadData(void* out, size_t size, size_t pitch, uint32_t layer,
                       uint32_t mip) const {
  if (!out || !view || layer >= layers_ || mip >= levels_) return false;
  CopyLayout layout(std::max(1u, width_ >> mip), std::max(1u, height_ >> mip),
                    format_);
  if (!pitch) pitch = layout.bytes;
  if (pitch < layout.bytes || size < layout.bytes ||
      (size - layout.bytes) / pitch < layout.rows - 1)
    return false;
  auto encoder = device_->handle.CreateCommandEncoder();
  auto buffer = CopyTexture(*device_, encoder, handle, layer, mip, layout);
  Submit(*device_, encoder);
  auto* data = Map(*device_, buffer);
  if (!data) return false;
  for (size_t y = 0; y < layout.rows; ++y)
    std::memcpy(static_cast<uint8_t*>(out) + y * pitch,
                data + y * Align(layout.bytes, 256), layout.bytes);
  buffer.Unmap();
  return true;
}

Sampler::Sampler(IRHIDevice* owner, const RHISamplerDesc& desc) {
  auto* device = Cast<Device>(owner);
  if (!device) return;
  wgpu::SamplerDescriptor native;
  native.addressModeU = Address(desc.address_mode_u);
  native.addressModeV = Address(desc.address_mode_v);
  native.addressModeW = Address(desc.address_mode_w);
  const bool min_linear = desc.min_filter == RHISamplerFilter::Linear;
  const bool mag_linear = desc.mag_filter == RHISamplerFilter::Linear;
  if (min_linear) {
    native.minFilter = wgpu::FilterMode::Linear;
    native.mipmapFilter = wgpu::MipmapFilterMode::Linear;
  }
  if (mag_linear) native.magFilter = wgpu::FilterMode::Linear;
  if (min_linear && mag_linear)
    native.maxAnisotropy = std::clamp(desc.max_anisotropy, 1.f, 16.f);
  native.lodMaxClamp = std::max(0.0f, desc.max_lod);
  handle = device->handle.CreateSampler(&native);
}

}  // namespace leisure::webgpu

namespace leisure {
WGPUTextureView GetWebGPUTextureView(IRHITexture* texture) {
  auto* backend = webgpu::Cast<webgpu::Texture>(texture);
  return backend ? backend->view.Get() : nullptr;
}
}  // namespace leisure
