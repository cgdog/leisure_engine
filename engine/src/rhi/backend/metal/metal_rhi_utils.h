#pragma once

#include "metal_rhi_backend.h"

#include <filesystem>
#include <string>
#include <vector>

namespace leisure {

inline constexpr uint32_t kMetalVertexBufferSlotBase = 16;

MTL::LoadAction ToMetalLoadAction(RHIAttachmentLoadOp op);
MTL::StoreAction ToMetalStoreAction(RHIAttachmentStoreOp op);
RHIAttachmentOps ColorOpsFromClear(const float clear_color[4]);

bool HasUsage(RHITextureUsage usage, RHITextureUsage flag);
bool IsBCTextureFormat(RHIFormat format);
bool IsETC2TextureFormat(RHIFormat format);
bool IsASTCTextureFormat(RHIFormat format);
bool SupportsAppleTextureCompression(MTL::Device *device);
bool SupportsMetalPixelFormat(RHIFormat format);

std::string ToString(NS::String *value);
std::string ToString(NS::Error *error);

MTL::VertexFormat ToMetalAttributeFormat(RHIFormat format);
MTL::PrimitiveType ToMetalPrimitiveType(uint32_t topology);
MTL::CullMode ToMetalCullMode(uint32_t cull_mode);
MTL::Winding ToMetalWinding(uint32_t front_face);
MTL::CompareFunction ToMetalCompareFunction(RHIDepthCompareOp op);
MTL::BlendFactor ToMetalBlendFactor(RHIBlendFactor factor);
MTL::BlendOperation ToMetalBlendOperation(RHIBlendOp op);
MTL::ColorWriteMask ToMetalColorWriteMask(uint32_t mask);
MTL::SamplerMinMagFilter ToMetalMinMagFilter(RHISamplerFilter filter);
MTL::SamplerMipFilter ToMetalMipFilter(RHISamplerFilter filter);
MTL::SamplerAddressMode ToMetalAddressMode(RHISamplerAddressMode mode);
MTL::TextureUsage ToMetalTextureUsage(RHITextureUsage usage);

MetalRHIDevice *AsMetalDevice(IRHIDevice *device);
MTL::Texture *TextureFromImageView(void *image_view);
MetalRHITexture *AsMetalTexture(IRHITexture *texture);
MetalRHIBuffer *AsMetalBuffer(IRHIBuffer *buffer);
MetalRHISampler *AsMetalSampler(IRHISampler *sampler);

std::filesystem::path
SlangSourceForCompiledPath(const std::string &compiled_path);
std::vector<std::string>
MetalEntryPointCandidates(const std::string &entry_point);
MTL::Function *NewFunctionWithFallback(MTL::Library *library,
                                       const std::string &entry_point);

size_t TextureRowBytes(RHIFormat format, uint32_t width);
size_t TextureImageBytes(RHIFormat format, uint32_t width, uint32_t height);

} // namespace leisure
