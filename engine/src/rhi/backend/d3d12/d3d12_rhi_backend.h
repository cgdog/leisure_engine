#pragma once

#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_descriptor.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_environment.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_texture.h"

#include <memory>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>

namespace leisure {

std::unique_ptr<IRHIDevice>
CreateD3D12RHIDevice(const RHIDeviceConfig &config);
std::unique_ptr<IRHISwapchain> CreateD3D12RHISwapchain();
std::unique_ptr<IRHIBuffer> CreateD3D12RHIBuffer(
    IRHIDevice *device, const RHIBufferDesc &desc);
std::unique_ptr<IRHIShader> CreateD3D12RHIShader(
    IRHIDevice *device, const RHIShaderArtifact &artifact);
std::unique_ptr<IRHIPipeline> CreateD3D12RHIPipeline(
    IRHIDevice *device, const RHIPipelineDesc &desc);
std::unique_ptr<IRHITexture> CreateD3D12RHITexture(
    IRHIDevice *device, const RHITextureDataDesc &desc);
std::unique_ptr<IRHITextureUpload> BeginD3D12RHITextureUpload(
    IRHIDevice *device, const RHITextureDataDesc &desc);
std::unique_ptr<IRHITexture> CreateD3D12RHITexture2D(
    IRHIDevice *device, uint32_t width, uint32_t height, RHIFormat format,
    RHITextureUsage usage, const void *data);
std::unique_ptr<IRHITexture> CreateD3D12RHICubeMap(
    IRHIDevice *device, uint32_t face_size, RHIFormat format,
    RHITextureUsage usage, uint32_t mip_levels,
    const CubeMapFaceData *faces);
std::unique_ptr<IRHITexture> CreateD3D12RHITextureArray(
    IRHIDevice *device, uint32_t width, uint32_t height, uint32_t layers,
    RHIFormat format, RHITextureUsage usage);
std::unique_ptr<IRHISampler> CreateD3D12RHISampler(
    IRHIDevice *device, const RHISamplerDesc &desc);
std::unique_ptr<IRHIBindGroupLayout> CreateD3D12RHIBindGroupLayout(
    IRHIDevice *device,
    const std::vector<RHIBindGroupLayoutBinding> &bindings);
std::unique_ptr<IRHIBindGroupPool> CreateD3D12RHIBindGroupPool(
    IRHIDevice *device, uint32_t max_sets,
    const std::vector<RHIDescriptorType> &pool_types);
bool BakeEnvironmentIBLWithD3D12(
    IRHIDevice *device, const std::string &engine_shader_directory,
    const float *hdr_data, int hdr_width, int hdr_height,
    uint32_t env_cube_size, RHIEnvironmentIBLBakeResult *out_result);

// Internal native interop used by Windows-only engine integrations such as
// Dear ImGui. Keeping these bridges here avoids exposing D3D12 types through
// the public, backend-neutral RHI contract.
ID3D12Device *GetD3D12NativeDevice(IRHIDevice *device);
ID3D12CommandQueue *GetD3D12NativeGraphicsQueue(IRHIDevice *device);
ID3D12GraphicsCommandList *
GetD3D12NativeCommandList(IRHICommandBuffer *command_buffer);
bool CopyD3D12TextureSRV(IRHIDevice *device, IRHITexture *texture,
                         D3D12_CPU_DESCRIPTOR_HANDLE destination);

} // namespace leisure
