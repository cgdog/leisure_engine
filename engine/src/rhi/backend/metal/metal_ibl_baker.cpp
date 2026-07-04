#include "rhi/backend/metal/metal_ibl_baker.h"

#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_texture.h"
#include "rhi/backend/metal/metal_rhi_backend.h"
#include "render/shader_compiler.h"

#include <leisure/core/logger.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace leisure {
namespace {

struct BakePushConstants {
    uint32_t face_index = 0;
    float roughness = 0.0f;
    float padding[2] = {0.0f, 0.0f};
};

struct FullscreenVertex {
    float position[2];
    float texcoord[2];
};

struct MetalPipelineResource {
    MetalPtr<MTL::RenderPipelineState> pipeline;
};

std::string ToString(NS::String* value) {
    return value ? std::string(value->utf8String()) : std::string();
}

[[maybe_unused]] std::string ToString(NS::Error* error) {
    return error ? ToString(error->localizedDescription()) : std::string();
}

MetalRHIDevice* AsMetalDevice(IRHIDevice* device) {
    return dynamic_cast<MetalRHIDevice*>(device);
}

MetalRHITexture* AsMetalTexture(IRHITexture* texture) {
    return dynamic_cast<MetalRHITexture*>(texture);
}

MetalRHISampler* AsMetalSampler(IRHISampler* sampler) {
    return dynamic_cast<MetalRHISampler*>(sampler);
}

MTL::Function* NewFunctionWithFallback(MTL::Library* library) {
    if (!library) {
        return nullptr;
    }
    constexpr const char* kCandidates[] = {"main_0", "main"};
    for (const char* candidate : kCandidates) {
        NS::String* name =
            NS::String::string(candidate, NS::UTF8StringEncoding);
        MTL::Function* function = library->newFunction(name);
        if (function) {
            return function;
        }
    }
    return nullptr;
}

std::filesystem::path FindShaderPath(const std::string& hdr_path,
                                     const char* shader_file) {
    std::vector<std::filesystem::path> candidates;
    candidates.push_back(
        std::filesystem::current_path() / "shaders" / shader_file);
    candidates.push_back(
        std::filesystem::current_path() / "engine" / "shaders" /
        shader_file);

    std::filesystem::path env_path(hdr_path);
    if (env_path.has_parent_path()) {
        std::filesystem::path runtime_or_repo_root =
            env_path.parent_path().parent_path().parent_path();
        candidates.push_back(runtime_or_repo_root / "shaders" / shader_file);
        candidates.push_back(
            runtime_or_repo_root / "engine" / "shaders" / shader_file);
    }

    for (const auto& candidate : candidates) {
        if (std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    return candidates.front();
}

RHIShaderStage StageForShaderPath(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    if (name.find(".frag") != std::string::npos ||
        name.find("fragment") != std::string::npos ||
        name.find("pixel") != std::string::npos) {
        return RHIShaderStage::Fragment;
    }
    return RHIShaderStage::Vertex;
}

MetalPtr<MTL::Library> CreateLibrary(MetalRHIDevice* device,
                                     const std::filesystem::path& path) {
    if (!device || !device->NativeDevice()) {
        return {};
    }

    std::string msl_source;
    try {
        RHIShaderArtifact artifact;
        artifact.stage = StageForShaderPath(path);
        artifact.target = RHIShaderTarget::MetalMSL;
        artifact.source_path = path.string();
        artifact.entry_point = "main";

        const std::filesystem::path cached_msl_path =
            ShaderCompiler::BuildArtifactCachePath(artifact, ".metal");
        msl_source = ShaderCompiler::CompileSlangToMSL(
            path.string(), "main", cached_msl_path.string());
    } catch (const std::exception& error) {
        LOG_ERROR("Failed to compile Metal IBL shader '{}': {}",
                  path.string(), error.what());
        return {};
    }

    NS::Error* error = nullptr;
    NS::String* source =
        NS::String::string(msl_source.c_str(), NS::UTF8StringEncoding);
    MetalPtr<MTL::Library> library(
        device->NativeDevice()->newLibrary(source, nullptr, &error));
    if (!library) {
        LOG_ERROR("Failed to create Metal IBL shader library '{}': {}",
                  path.string(), ToString(error));
    }
    return library;
}

MetalPipelineResource CreateFullscreenPipeline(
    MetalRHIDevice* device,
    const std::filesystem::path& vertex_shader_path,
    const std::filesystem::path& fragment_shader_path,
    RHITextureFormat color_format) {
    MetalPipelineResource resource;
    if (!device || !device->NativeDevice()) {
        return resource;
    }

    MetalPtr<MTL::Library> vertex_library =
        CreateLibrary(device, vertex_shader_path);
    MetalPtr<MTL::Library> fragment_library =
        CreateLibrary(device, fragment_shader_path);
    MetalPtr<MTL::Function> vertex_function(
        NewFunctionWithFallback(vertex_library.get()));
    MetalPtr<MTL::Function> fragment_function(
        NewFunctionWithFallback(fragment_library.get()));
    if (!vertex_function || !fragment_function) {
        LOG_ERROR("Failed to find Metal IBL shader entry functions: {}, {}",
                  vertex_shader_path.string(), fragment_shader_path.string());
        return resource;
    }

    MetalPtr<MTL::VertexDescriptor> vertex_desc(
        MTL::VertexDescriptor::alloc()->init());
    auto* position_attr = vertex_desc->attributes()->object(0);
    position_attr->setFormat(MTL::VertexFormatFloat2);
    position_attr->setOffset(offsetof(FullscreenVertex, position));
    position_attr->setBufferIndex(0);
    auto* texcoord_attr = vertex_desc->attributes()->object(1);
    texcoord_attr->setFormat(MTL::VertexFormatFloat2);
    texcoord_attr->setOffset(offsetof(FullscreenVertex, texcoord));
    texcoord_attr->setBufferIndex(0);
    auto* layout = vertex_desc->layouts()->object(0);
    layout->setStride(sizeof(FullscreenVertex));
    layout->setStepRate(1);
    layout->setStepFunction(MTL::VertexStepFunctionPerVertex);

    MetalPtr<MTL::RenderPipelineDescriptor> pipeline_desc(
        MTL::RenderPipelineDescriptor::alloc()->init());
    pipeline_desc->setVertexFunction(vertex_function.get());
    pipeline_desc->setFragmentFunction(fragment_function.get());
    pipeline_desc->setVertexDescriptor(vertex_desc.get());
    pipeline_desc->setSampleCount(1);
    pipeline_desc->colorAttachments()->object(0)->setPixelFormat(
        ToMetalPixelFormat(color_format));

    NS::Error* error = nullptr;
    resource.pipeline.reset(
        device->NativeDevice()->newRenderPipelineState(
            pipeline_desc.get(), &error));
    if (!resource.pipeline) {
        LOG_ERROR("Failed to create Metal IBL bake pipeline '{} + {}': {}",
                  vertex_shader_path.string(), fragment_shader_path.string(),
                  ToString(error));
    }
    return resource;
}

MetalPtr<MTL::Buffer> CreateFullscreenVertexBuffer(MetalRHIDevice* device) {
    static constexpr FullscreenVertex vertices[3] = {
        {{-1.0f, -1.0f}, {0.0f, 1.0f}},
        {{ 3.0f, -1.0f}, {2.0f, 1.0f}},
        {{-1.0f,  3.0f}, {0.0f, -1.0f}},
    };

    if (!device || !device->NativeDevice()) {
        return {};
    }
    MetalPtr<MTL::Buffer> buffer(device->NativeDevice()->newBuffer(
        vertices, sizeof(vertices), MTL::ResourceStorageModeShared));
    if (!buffer) {
        LOG_ERROR("Failed to create Metal IBL fullscreen vertex buffer");
    }
    return buffer;
}

MetalPtr<MTL::Texture> CreateFaceMipView(MetalRHITexture* texture,
                                         RHITextureFormat format,
                                         uint32_t face,
                                         uint32_t mip) {
    if (!texture || !texture->NativeTexture()) {
        return {};
    }
    return MetalPtr<MTL::Texture>(
        texture->NativeTexture()->newTextureView(
            ToMetalPixelFormat(format), MTL::TextureType2D,
            NS::Range::Make(mip, 1), NS::Range::Make(face, 1)));
}

void SetViewportAndScissor(MTL::RenderCommandEncoder* encoder,
                           uint32_t width,
                           uint32_t height) {
    encoder->setViewport(MTL::Viewport{
        .originX = 0.0,
        .originY = 0.0,
        .width = static_cast<double>(width),
        .height = static_cast<double>(height),
        .znear = 0.0,
        .zfar = 1.0,
    });
    encoder->setScissorRect(MTL::ScissorRect{
        .x = 0,
        .y = 0,
        .width = width,
        .height = height,
    });
}

bool RenderFullscreen(MTL::CommandBuffer* command_buffer,
                      const MetalPipelineResource& pipeline,
                      MTL::Buffer* vertex_buffer,
                      MTL::Texture* target,
                      uint32_t width,
                      uint32_t height,
                      MTL::Texture* source_texture,
                      MTL::SamplerState* source_sampler,
                      const BakePushConstants* push_constants) {
    if (!command_buffer || !pipeline.pipeline || !vertex_buffer || !target) {
        return false;
    }

    MTL::RenderPassDescriptor* pass_desc =
        MTL::RenderPassDescriptor::renderPassDescriptor();
    if (!pass_desc) {
        return false;
    }
    auto* color_attachment = pass_desc->colorAttachments()->object(0);
    color_attachment->setTexture(target);
    color_attachment->setLoadAction(MTL::LoadActionClear);
    color_attachment->setStoreAction(MTL::StoreActionStore);
    color_attachment->setClearColor(MTL::ClearColor::Make(0.0, 0.0, 0.0, 1.0));

    MTL::RenderCommandEncoder* encoder =
        command_buffer->renderCommandEncoder(pass_desc);
    if (!encoder) {
        return false;
    }
    encoder->setRenderPipelineState(pipeline.pipeline.get());
    SetViewportAndScissor(encoder, width, height);
    encoder->setVertexBuffer(vertex_buffer, 0, 0);
    if (source_texture) {
        encoder->setFragmentTexture(source_texture, 0);
    }
    if (source_sampler) {
        encoder->setFragmentSamplerState(source_sampler, 0);
    }
    if (push_constants) {
        encoder->setFragmentBytes(
            push_constants, sizeof(BakePushConstants), 0);
    }
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle,
                            static_cast<NS::UInteger>(0),
                            static_cast<NS::UInteger>(3));
    encoder->endEncoding();
    return true;
}

bool RenderCubeMapPass(MTL::CommandBuffer* command_buffer,
                       MetalRHITexture* target,
                       RHITextureFormat target_format,
                       uint32_t base_size,
                       uint32_t mip_levels,
                       const MetalPipelineResource& pipeline,
                       MTL::Buffer* vertex_buffer,
                       MTL::Texture* source_texture,
                       MTL::SamplerState* source_sampler) {
    if (!target || !target->NativeTexture()) {
        return false;
    }

    for (uint32_t mip = 0; mip < mip_levels; ++mip) {
        const uint32_t size = std::max(1u, base_size >> mip);
        const float roughness = mip_levels > 1 ?
            static_cast<float>(mip) / static_cast<float>(mip_levels - 1) :
            0.0f;

        for (uint32_t face = 0; face < 6; ++face) {
            MetalPtr<MTL::Texture> face_view =
                CreateFaceMipView(target, target_format, face, mip);
            if (!face_view) {
                LOG_ERROR(
                    "Failed to create Metal IBL cubemap face view "
                    "(face={}, mip={})",
                    face, mip);
                return false;
            }

            BakePushConstants push_constants;
            push_constants.face_index = face;
            push_constants.roughness = roughness;
            if (!RenderFullscreen(command_buffer, pipeline, vertex_buffer,
                                  face_view.get(), size, size, source_texture,
                                  source_sampler, &push_constants)) {
                return false;
            }
        }
    }

    for (uint32_t layer = 0; layer < target->GetLayerCount(); ++layer) {
        target->SetState(RHITextureState::ShaderRead, layer);
    }
    return true;
}

bool RenderTexture2DPass(MTL::CommandBuffer* command_buffer,
                         IRHITexture* target,
                         uint32_t width,
                         uint32_t height,
                         const MetalPipelineResource& pipeline,
                         MTL::Buffer* vertex_buffer) {
    auto* metal_target = AsMetalTexture(target);
    if (!metal_target || !metal_target->NativeTexture()) {
        return false;
    }
    if (!RenderFullscreen(command_buffer, pipeline, vertex_buffer,
                          metal_target->NativeTexture(), width, height,
                          nullptr, nullptr, nullptr)) {
        return false;
    }
    target->SetState(RHITextureState::ShaderRead);
    return true;
}

}  // namespace

bool BakeEnvironmentIBLWithMetal(IRHIDevice* device,
                                 const std::string& hdr_path,
                                 const float* hdr_data,
                                 int hdr_width,
                                 int hdr_height,
                                 uint32_t env_cube_size,
                                 RHIEnvironmentIBLBakeResult* out_result) {
    if (!device || !hdr_data || hdr_width <= 0 || hdr_height <= 0 ||
        env_cube_size == 0 || !out_result) {
        return false;
    }

    auto* metal_device = AsMetalDevice(device);
    if (!metal_device || !metal_device->NativeDevice() ||
        !metal_device->NativeQueue()) {
        LOG_ERROR("Invalid Metal device handles for IBL baking");
        return false;
    }

    const RHITextureFormat env_format = RHITextureFormat::R16G16B16A16_SFLOAT;
    const RHITextureFormat lut_format = RHITextureFormat::R16G16_SFLOAT;
    constexpr uint32_t kIrradianceSize = 32;
    constexpr uint32_t kPrefilteredSize = 128;
    constexpr uint32_t kPrefilteredMipLevels = 5;
    constexpr uint32_t kBRDFLUTSize = 256;

    LOG_INFO("Baking IBL textures on GPU: env={}x{}, irradiance={}x{}, "
             "prefilter={}x{} ({} mips), BRDF LUT={}x{}",
             env_cube_size, env_cube_size, kIrradianceSize, kIrradianceSize,
             kPrefilteredSize, kPrefilteredSize, kPrefilteredMipLevels,
             kBRDFLUTSize, kBRDFLUTSize);

    auto equirect_texture = CreateRHITexture(
        device, static_cast<uint32_t>(hdr_width),
        static_cast<uint32_t>(hdr_height),
        RHITextureFormat::R32G32B32A32_SFLOAT, RHITextureUsage::Sampled,
        hdr_data);

    RHISamplerDesc clamp_sampler_desc;
    clamp_sampler_desc.min_filter = RHISamplerFilter::Linear;
    clamp_sampler_desc.mag_filter = RHISamplerFilter::Linear;
    clamp_sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
    clamp_sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
    clamp_sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
    clamp_sampler_desc.max_lod = 0.0f;

    auto equirect_sampler = CreateRHISampler(device, clamp_sampler_desc);
    auto env_cube = CreateRHICubeMap(
        device, env_cube_size, env_format,
        RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, 1,
        nullptr);
    auto env_sampler = CreateRHISampler(device, clamp_sampler_desc);
    auto irradiance_texture = CreateRHICubeMap(
        device, kIrradianceSize, env_format,
        RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, 1,
        nullptr);
    auto prefiltered_texture = CreateRHICubeMap(
        device, kPrefilteredSize, env_format,
        RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
        kPrefilteredMipLevels, nullptr);
    auto brdf_lut_texture = CreateRHITexture(
        device, kBRDFLUTSize, kBRDFLUTSize, lut_format,
        RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, nullptr);

    if (!equirect_texture || !equirect_sampler || !env_cube || !env_sampler ||
        !irradiance_texture || !prefiltered_texture || !brdf_lut_texture) {
        LOG_ERROR("Failed to create Metal IBL bake textures");
        return false;
    }

    auto* equirect_metal_texture = AsMetalTexture(equirect_texture.get());
    auto* env_metal_texture = AsMetalTexture(env_cube.get());
    auto* irradiance_metal_texture = AsMetalTexture(irradiance_texture.get());
    auto* prefiltered_metal_texture = AsMetalTexture(prefiltered_texture.get());
    auto* equirect_metal_sampler = AsMetalSampler(equirect_sampler.get());
    auto* env_metal_sampler = AsMetalSampler(env_sampler.get());
    if (!equirect_metal_texture || !equirect_metal_sampler ||
        !env_metal_texture || !irradiance_metal_texture ||
        !prefiltered_metal_texture || !env_metal_sampler) {
        LOG_ERROR("Failed to access Metal IBL bake resources");
        return false;
    }

    const std::filesystem::path equirect_vert =
        FindShaderPath(hdr_path, "equirect_to_cube.vert.slang");
    const std::filesystem::path equirect_frag =
        FindShaderPath(hdr_path, "equirect_to_cube.frag.slang");
    const std::filesystem::path irradiance_vert =
        FindShaderPath(hdr_path, "irradiance_convolution.vert.slang");
    const std::filesystem::path irradiance_frag =
        FindShaderPath(hdr_path, "irradiance_convolution.frag.slang");
    const std::filesystem::path prefilter_vert =
        FindShaderPath(hdr_path, "prefilter.vert.slang");
    const std::filesystem::path prefilter_frag =
        FindShaderPath(hdr_path, "prefilter.frag.slang");
    const std::filesystem::path brdf_vert =
        FindShaderPath(hdr_path, "brdf_lut.vert.slang");
    const std::filesystem::path brdf_frag =
        FindShaderPath(hdr_path, "brdf_lut.frag.slang");

    MetalPipelineResource equirect_pipeline = CreateFullscreenPipeline(
        metal_device, equirect_vert, equirect_frag, env_format);
    MetalPipelineResource irradiance_pipeline = CreateFullscreenPipeline(
        metal_device, irradiance_vert, irradiance_frag, env_format);
    MetalPipelineResource prefilter_pipeline = CreateFullscreenPipeline(
        metal_device, prefilter_vert, prefilter_frag, env_format);
    MetalPipelineResource brdf_pipeline = CreateFullscreenPipeline(
        metal_device, brdf_vert, brdf_frag, lut_format);
    MetalPtr<MTL::Buffer> fullscreen_vertex_buffer =
        CreateFullscreenVertexBuffer(metal_device);

    if (!equirect_pipeline.pipeline || !irradiance_pipeline.pipeline ||
        !prefilter_pipeline.pipeline || !brdf_pipeline.pipeline ||
        !fullscreen_vertex_buffer) {
        return false;
    }

    MTL::CommandBuffer* command_buffer =
        metal_device->NativeQueue()->commandBuffer();
    if (!command_buffer) {
        LOG_ERROR("Failed to create Metal IBL bake command buffer");
        return false;
    }
    command_buffer->retain();

    bool ok = true;
    ok = ok && RenderCubeMapPass(
        command_buffer, env_metal_texture, env_format, env_cube_size, 1,
        equirect_pipeline, fullscreen_vertex_buffer.get(),
        equirect_metal_texture->NativeTexture(),
        equirect_metal_sampler->NativeSampler());
    ok = ok && RenderCubeMapPass(
        command_buffer, irradiance_metal_texture, env_format,
        kIrradianceSize, 1, irradiance_pipeline,
        fullscreen_vertex_buffer.get(), env_metal_texture->NativeTexture(),
        env_metal_sampler->NativeSampler());
    ok = ok && RenderCubeMapPass(
        command_buffer, prefiltered_metal_texture, env_format,
        kPrefilteredSize, kPrefilteredMipLevels, prefilter_pipeline,
        fullscreen_vertex_buffer.get(), env_metal_texture->NativeTexture(),
        env_metal_sampler->NativeSampler());
    ok = ok && RenderTexture2DPass(
        command_buffer, brdf_lut_texture.get(), kBRDFLUTSize, kBRDFLUTSize,
        brdf_pipeline, fullscreen_vertex_buffer.get());

    if (ok) {
        command_buffer->commit();
        command_buffer->waitUntilCompleted();
        if (command_buffer->status() == MTL::CommandBufferStatusError) {
            LOG_ERROR("Metal IBL bake command buffer failed: {}",
                      ToString(command_buffer->error()));
            ok = false;
        }
    }
    command_buffer->release();

    if (!ok) {
        LOG_ERROR("Failed to submit Metal IBL bake commands");
        return false;
    }

    RHISamplerDesc prefilter_sampler_desc = clamp_sampler_desc;
    prefilter_sampler_desc.max_lod =
        static_cast<float>(kPrefilteredMipLevels - 1);

    out_result->skybox_texture = std::move(env_cube);
    out_result->skybox_sampler = std::move(env_sampler);
    out_result->skybox_size = env_cube_size;

    out_result->irradiance_texture = std::move(irradiance_texture);
    out_result->irradiance_sampler =
        CreateRHISampler(device, clamp_sampler_desc);
    out_result->irradiance_size = kIrradianceSize;

    out_result->prefiltered_texture = std::move(prefiltered_texture);
    out_result->prefiltered_sampler =
        CreateRHISampler(device, prefilter_sampler_desc);
    out_result->prefiltered_size = kPrefilteredSize;
    out_result->prefiltered_mip_levels = kPrefilteredMipLevels;

    out_result->brdf_lut_texture = std::move(brdf_lut_texture);
    out_result->brdf_lut_sampler =
        CreateRHISampler(device, clamp_sampler_desc);
    out_result->brdf_lut_size = kBRDFLUTSize;

    LOG_INFO("IBL textures baked successfully on GPU");
    return true;
}

}  // namespace leisure
