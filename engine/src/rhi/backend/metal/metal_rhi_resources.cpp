#include "metal_rhi_backend.h"
#include "metal_rhi_utils.h"

#include "core/utf8_path.h"
#include "render/shader_compiler.h"

#include <leisure/core/logger.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <utility>
#include <vector>

namespace leisure {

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

} // namespace leisure

