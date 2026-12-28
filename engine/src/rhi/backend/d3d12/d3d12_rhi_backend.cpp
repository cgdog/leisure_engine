#include "d3d12_rhi_internal.h"

namespace leisure {
using namespace d3d12_detail;

std::unique_ptr<IRHIDevice>
CreateD3D12RHIDevice(const RHIDeviceConfig &config) {
  return std::make_unique<D3D12RHIDevice>(config);
}

std::unique_ptr<IRHIBuffer> CreateD3D12RHIBuffer(
    IRHIDevice *device, const RHIBufferDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIBuffer>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}

std::unique_ptr<IRHIShader> CreateD3D12RHIShader(
    IRHIDevice *device, const RHIShaderArtifact &artifact) {
  if (!AsD3D12<D3D12RHIDevice>(device)) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIShader>(artifact);
  return result->IsValid() ? std::move(result) : nullptr;
}

std::unique_ptr<IRHISwapchain> CreateD3D12RHISwapchain() {
  return std::make_unique<D3D12RHISwapchain>();
}
std::unique_ptr<IRHIPipeline> CreateD3D12RHIPipeline(
    IRHIDevice *device, const RHIPipelineDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIPipeline>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHITexture> CreateD3D12RHITexture(
    IRHIDevice *device, const RHITextureDataDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  D3D12TextureUpload upload(native, desc);
  return upload.Wait() ? upload.TakeTexture() : nullptr;
}

std::unique_ptr<IRHITextureUpload> BeginD3D12RHITextureUpload(
    IRHIDevice *device, const RHITextureDataDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  return native ? std::make_unique<D3D12TextureUpload>(native, desc) : nullptr;
}
std::unique_ptr<IRHITexture> CreateD3D12RHITexture2D(
    IRHIDevice *device, uint32_t width, uint32_t height, RHIFormat format,
    RHITextureUsage usage, const void *data) {
  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = format;
  desc.usage = usage;
  if (data) {
    const size_t row_bytes =
        IsBlockCompressed(format)
            ? static_cast<size_t>((width + 3u) / 4u) *
                  FormatBytesPerBlock(format)
            : static_cast<size_t>(width) * FormatBytesPerBlock(format);
    const uint32_t rows =
        IsBlockCompressed(format) ? (height + 3u) / 4u : height;
    desc.subresources.push_back({.data = data,
                                 .data_size = row_bytes * rows,
                                 .width = width,
                                 .height = height});
  }
  return CreateD3D12RHITexture(device, desc);
}
std::unique_ptr<IRHITexture> CreateD3D12RHICubeMap(
    IRHIDevice *device, uint32_t face_size, RHIFormat format,
    RHITextureUsage usage, uint32_t mip_levels, const CubeMapFaceData *faces) {
  if (mip_levels == 0) {
    mip_levels = 1;
    for (uint32_t size = face_size; size > 1; size >>= 1u) {
      ++mip_levels;
    }
  }
  RHITextureDataDesc desc;
  desc.width = face_size;
  desc.height = face_size;
  desc.layers = 6;
  desc.mip_levels = mip_levels;
  desc.format = format;
  desc.usage = usage;
  desc.cube_compatible = true;
  if (faces) {
    const size_t row_bytes =
        IsBlockCompressed(format)
            ? static_cast<size_t>((face_size + 3u) / 4u) *
                  FormatBytesPerBlock(format)
            : static_cast<size_t>(face_size) * FormatBytesPerBlock(format);
    const uint32_t rows =
        IsBlockCompressed(format) ? (face_size + 3u) / 4u : face_size;
    for (uint32_t face = 0; face < 6; ++face) {
      if (faces[face].data) {
        desc.subresources.push_back(
            {.data = faces[face].data,
             .data_size = row_bytes * rows,
             .width = faces[face].width == 0 ? face_size : faces[face].width,
             .height =
                 faces[face].height == 0 ? face_size : faces[face].height,
             .array_layer = face});
      }
    }
  }
  return CreateD3D12RHITexture(device, desc);
}
std::unique_ptr<IRHITexture> CreateD3D12RHITextureArray(
    IRHIDevice *device, uint32_t width, uint32_t height, uint32_t layers,
    RHIFormat format, RHITextureUsage usage) {
  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.layers = layers;
  desc.format = format;
  desc.usage = usage;
  return CreateD3D12RHITexture(device, desc);
}
std::unique_ptr<IRHISampler> CreateD3D12RHISampler(
    IRHIDevice *device, const RHISamplerDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHISampler>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHIBindGroupLayout> CreateD3D12RHIBindGroupLayout(
    IRHIDevice *device,
    const std::vector<RHIBindGroupLayoutBinding> &bindings) {
  if (!AsD3D12<D3D12RHIDevice>(device)) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIBindGroupLayout>(bindings);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHIBindGroupPool> CreateD3D12RHIBindGroupPool(
    IRHIDevice *device, uint32_t max_sets,
    const std::vector<RHIDescriptorType> &) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIBindGroupPool>(native, max_sets);
  return result->IsValid() ? std::move(result) : nullptr;
}

ID3D12Device *GetD3D12NativeDevice(IRHIDevice *device) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  return native ? native->NativeDevice() : nullptr;
}

ID3D12CommandQueue *GetD3D12NativeGraphicsQueue(IRHIDevice *device) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  return native ? native->NativeGraphicsQueue() : nullptr;
}

ID3D12GraphicsCommandList *
GetD3D12NativeCommandList(IRHICommandBuffer *command_buffer) {
  auto *native = AsD3D12<D3D12RHICommandBuffer>(command_buffer);
  return native ? native->NativeList() : nullptr;
}

bool CopyD3D12TextureSRV(IRHIDevice *device, IRHITexture *texture,
                         D3D12_CPU_DESCRIPTOR_HANDLE destination) {
  auto *native_device = AsD3D12<D3D12RHIDevice>(device);
  auto *native_texture = AsD3D12<D3D12RHITexture>(texture);
  if (!native_device || !native_texture || !native_texture->IsValid() ||
      !native_texture->HasSRV() || destination.ptr == 0) {
    return false;
  }
  native_device->NativeDevice()->CopyDescriptorsSimple(
      1, destination, native_texture->SRV(),
      D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  return true;
}

} // namespace leisure
