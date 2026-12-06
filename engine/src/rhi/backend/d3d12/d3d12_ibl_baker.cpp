#include "d3d12_rhi_internal.h"
#include "core/utf8_path.h"
#include "leisure/core/logger.h"
#include "leisure/rhi/rhi_factory.h"
#include "render/shader_compiler.h"

namespace leisure::d3d12_detail {

struct D3D12IBLBakeConstants {
  uint32_t face_index = 0;
  float roughness = 0.0f;
  float padding[2] = {0.0f, 0.0f};
};

struct D3D12IBLPipelineResources {
  std::unique_ptr<D3D12RHIShader> vertex_shader;
  std::unique_ptr<D3D12RHIShader> fragment_shader;
  std::unique_ptr<D3D12RHIPipeline> pipeline;
};

std::unique_ptr<D3D12RHIShader>
CreateD3D12IBLShader(const std::filesystem::path &path,
                     RHIShaderStage stage) {
  RHIShaderArtifact artifact;
  artifact.stage = stage;
  artifact.target = RHIShaderTarget::DXIL;
  artifact.source_path = PathToUtf8(path);
  artifact.entry_point = "main";
  std::filesystem::path packaged_path = path;
  packaged_path.replace_extension(".dxil");
  ShaderCompilerResult<std::vector<uint8_t>> compiled;
  if (ShaderCompiler::IsCachedArtifactCurrent(path, packaged_path)) {
    artifact.artifact_path = PathToUtf8(packaged_path);
    compiled = ShaderCompiler::ReadBinaryFile(artifact.artifact_path);
  } else {
    artifact.artifact_path =
        PathToUtf8(ShaderCompiler::BuildArtifactCachePath(artifact, ".dxil"));
    compiled = ShaderCompiler::CompileSlangToBinary(
        artifact.source_path, artifact.target, artifact.entry_point,
        artifact.artifact_path);
  }
  if (!compiled) {
    LOG_ERROR("Failed to compile D3D12 IBL shader '{}': {}", PathToUtf8(path),
              compiled.message);
    return nullptr;
  }
  artifact.binary = std::move(compiled.value);
  auto shader = std::make_unique<D3D12RHIShader>(artifact);
  return shader->IsValid() ? std::move(shader) : nullptr;
}

bool CreateD3D12IBLPipeline(
    D3D12RHIDevice *device, const std::filesystem::path &vertex_path,
    const std::filesystem::path &fragment_path, RHIFormat target_format,
    bool has_source_texture, bool has_constants,
    D3D12IBLPipelineResources *out) {
  if (!device || !out) {
    return false;
  }
  out->vertex_shader =
      CreateD3D12IBLShader(vertex_path, RHIShaderStage::Vertex);
  out->fragment_shader =
      CreateD3D12IBLShader(fragment_path, RHIShaderStage::Fragment);
  if (!out->vertex_shader || !out->fragment_shader) {
    return false;
  }

  RHIPipelineDesc desc{};
  desc.vertex_shader = out->vertex_shader.get();
  desc.fragment_shader = out->fragment_shader.get();
  desc.vertex_bindings.push_back({
      .binding = 0,
      .stride = sizeof(float) * 4u,
      .input_rate = InputRate::Vertex,
  });
  desc.vertex_attributes.push_back({
      .location = 0,
      .semantic = RHIVertexSemantic::Position,
      .binding = 0,
      .offset = 0,
      .format = RHIFormat::R32G32_SFLOAT,
  });
  desc.vertex_attributes.push_back({
      .location = 1,
      .semantic = RHIVertexSemantic::TexCoord,
      .binding = 0,
      .offset = sizeof(float) * 2u,
      .format = RHIFormat::R32G32_SFLOAT,
  });
  desc.topology = Topology::TriangleList;
  desc.cull_mode = CullMode::None;
  desc.depth_test_enable = false;
  desc.depth_write_enable = false;
  desc.color_attachments = {{.format = target_format}};
  if (has_constants) {
    desc.transient_shader_data_size = sizeof(D3D12IBLBakeConstants);
    desc.transient_shader_data_stage_flags = ShaderStage::Fragment;
    desc.fragment_transient_data_binding = 0;
  }
  if (has_source_texture) {
    desc.bind_group_bindings.push_back({
        .set = 0,
        .binding = 0,
        .descriptor_type = RHIDescriptorType::CombinedImageSampler,
        .descriptor_count = 1,
        .stage_flags = ShaderStage::Fragment,
    });
  }
  out->pipeline = std::make_unique<D3D12RHIPipeline>(device, desc);
  return out->pipeline->IsValid();
}

bool RecordD3D12IBLPass(D3D12RHICommandBuffer *command_buffer,
                        D3D12RHIPipeline *pipeline,
                        D3D12RHIBuffer *vertex_buffer,
                        D3D12RHITexture *target, uint32_t face, uint32_t mip,
                        uint32_t width, uint32_t height,
                        IRHIBindGroup *source_group,
                        const D3D12IBLBakeConstants *constants) {
  if (!command_buffer || !pipeline || !vertex_buffer || !target ||
      face >= target->GetLayerCount() || mip >= target->GetMipLevels() ||
      target->RTV(face, mip).ptr == 0) {
    return false;
  }
  RecordTextureTransition(command_buffer->NativeList(), target, face, mip,
                          RHITextureState::ColorAttachment);
  const D3D12_CPU_DESCRIPTOR_HANDLE rtv = target->RTV(face, mip);
  command_buffer->NativeList()->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
  constexpr float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  command_buffer->NativeList()->ClearRenderTargetView(rtv, clear_color, 0,
                                                       nullptr);
  if (!command_buffer->BindPipeline(pipeline) ||
      !command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                                   static_cast<float>(height), 0.0f, 1.0f) ||
      !command_buffer->SetScissor(0, 0, width, height) ||
      !command_buffer->BindVertexBuffer(0, vertex_buffer, 0) ||
      (source_group &&
       !command_buffer->BindBindGroup(pipeline, source_group, 0)) ||
      (constants &&
       !command_buffer->SetTransientShaderData(
           pipeline, ShaderStage::Fragment, 0, sizeof(*constants),
           constants)) ||
      !command_buffer->Draw(3, 1, 0, 0)) {
    return false;
  }
  RecordTextureTransition(command_buffer->NativeList(), target, face, mip,
                          RHITextureState::ShaderRead);
  return true;
}

bool SubmitD3D12IBLBake(D3D12RHIDevice *device,
                        D3D12RHICommandBuffer *command_buffer) {
  auto fence = device ? device->CreateTimelineFence(0) : nullptr;
  auto *queue = device ? device->GetQueue(RHIQueueType::Graphics) : nullptr;
  return fence && queue && command_buffer && command_buffer->End() &&
         queue->Submit({.command_buffers = {command_buffer},
                        .signal_fences = {{fence.get(), 1}}}) &&
         fence->Wait(1, UINT64_MAX);
}

} // namespace leisure::d3d12_detail

namespace leisure {
using namespace d3d12_detail;

bool BakeEnvironmentIBLWithD3D12(
    IRHIDevice *device, const std::string &engine_shader_directory,
    const float *hdr_data, int hdr_width, int hdr_height,
    uint32_t env_cube_size, RHIEnvironmentIBLBakeResult *out_result) {
  auto *native_device = AsD3D12<D3D12RHIDevice>(device);
  if (!native_device || !hdr_data || hdr_width <= 0 || hdr_height <= 0 ||
      env_cube_size == 0 || !out_result) {
    return false;
  }

  constexpr RHIFormat kEnvironmentFormat =
      RHIFormat::R16G16B16A16_SFLOAT;
  constexpr RHIFormat kLUTFormat = RHIFormat::R16G16_SFLOAT;
  constexpr uint32_t kIrradianceSize = 32;
  constexpr uint32_t kPrefilteredSize = 128;
  constexpr uint32_t kPrefilteredMipLevels = 5;
  constexpr uint32_t kBRDFLUTSize = 256;
  LOG_INFO("Baking D3D12 IBL textures on GPU: env={}x{}, irradiance={}x{}, "
           "prefilter={}x{} ({} mips), BRDF LUT={}x{}",
           env_cube_size, env_cube_size, kIrradianceSize, kIrradianceSize,
           kPrefilteredSize, kPrefilteredSize, kPrefilteredMipLevels,
           kBRDFLUTSize, kBRDFLUTSize);

  auto equirect_texture = CreateRHITexture(
      device, static_cast<uint32_t>(hdr_width),
      static_cast<uint32_t>(hdr_height), RHIFormat::R32G32B32A32_SFLOAT,
      RHITextureUsage::Sampled, hdr_data);
  auto environment = CreateRHICubeMap(
      device, env_cube_size, kEnvironmentFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, 1,
      nullptr);
  auto irradiance = CreateRHICubeMap(
      device, kIrradianceSize, kEnvironmentFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, 1,
      nullptr);
  auto prefiltered = CreateRHICubeMap(
      device, kPrefilteredSize, kEnvironmentFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
      kPrefilteredMipLevels, nullptr);
  auto brdf_lut = CreateRHITexture(
      device, kBRDFLUTSize, kBRDFLUTSize, kLUTFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, nullptr);

  RHISamplerDesc clamp_sampler_desc;
  clamp_sampler_desc.min_filter = RHISamplerFilter::Linear;
  clamp_sampler_desc.mag_filter = RHISamplerFilter::Linear;
  clamp_sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
  clamp_sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
  clamp_sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
  clamp_sampler_desc.max_lod = 0.0f;
  auto equirect_sampler = CreateRHISampler(device, clamp_sampler_desc);
  auto environment_sampler = CreateRHISampler(device, clamp_sampler_desc);
  if (!equirect_texture || !environment || !irradiance || !prefiltered ||
      !brdf_lut || !equirect_sampler || !environment_sampler) {
    LOG_ERROR("Failed to create D3D12 IBL bake resources");
    return false;
  }

  auto *native_equirect =
      AsD3D12<D3D12RHITexture>(equirect_texture.get());
  auto *native_environment = AsD3D12<D3D12RHITexture>(environment.get());
  auto *native_irradiance = AsD3D12<D3D12RHITexture>(irradiance.get());
  auto *native_prefiltered = AsD3D12<D3D12RHITexture>(prefiltered.get());
  auto *native_brdf_lut = AsD3D12<D3D12RHITexture>(brdf_lut.get());
  if (!native_equirect || !native_environment || !native_irradiance ||
      !native_prefiltered || !native_brdf_lut) {
    return false;
  }

  const std::filesystem::path shader_directory = PathFromUtf8(engine_shader_directory);
  D3D12IBLPipelineResources equirect_pipeline;
  D3D12IBLPipelineResources irradiance_pipeline;
  D3D12IBLPipelineResources prefilter_pipeline;
  D3D12IBLPipelineResources brdf_pipeline;
  if (!CreateD3D12IBLPipeline(
          native_device, shader_directory / "equirect_to_cube.vert.slang",
          shader_directory / "equirect_to_cube.frag.slang",
          kEnvironmentFormat, true, true, &equirect_pipeline) ||
      !CreateD3D12IBLPipeline(
          native_device,
          shader_directory / "irradiance_convolution.vert.slang",
          shader_directory / "irradiance_convolution.frag.slang",
          kEnvironmentFormat, true, true, &irradiance_pipeline) ||
      !CreateD3D12IBLPipeline(
          native_device, shader_directory / "prefilter.vert.slang",
          shader_directory / "prefilter.frag.slang", kEnvironmentFormat,
          true, true, &prefilter_pipeline) ||
      !CreateD3D12IBLPipeline(
          native_device, shader_directory / "brdf_lut.vert.slang",
          shader_directory / "brdf_lut.frag.slang", kLUTFormat, false, false,
          &brdf_pipeline)) {
    LOG_ERROR("Failed to create D3D12 IBL bake pipelines");
    return false;
  }

  // D3D12 maps NDC +Y to the framebuffer's top edge. Assign v=0 there so
  // native IBL render targets retain the engine's canonical top-left UV
  // orientation. Metal uses the same mapping; Vulkan's native IBL bake uses
  // a positive-height viewport, where NDC -Y maps to the top instead.
  constexpr std::array<float, 12> fullscreen_vertices = {
      -1.0f, -1.0f, 0.0f, 1.0f, 3.0f, -1.0f,
      2.0f,  1.0f,  -1.0f, 3.0f, 0.0f, -1.0f,
  };
  RHIBufferDesc vertex_desc;
  vertex_desc.size = sizeof(fullscreen_vertices);
  vertex_desc.usage = RHIBufferUsage::Vertex;
  vertex_desc.memory_class = RHIMemoryClass::GpuOnly;
  vertex_desc.initial_data = fullscreen_vertices.data();
  vertex_desc.debug_name = "D3D12 IBL fullscreen triangle";
  auto vertex_buffer =
      std::make_unique<D3D12RHIBuffer>(native_device, vertex_desc);
  if (!vertex_buffer->IsValid()) {
    return false;
  }

  D3D12RHIBindGroupPool bind_group_pool(native_device, 2);
  if (!bind_group_pool.IsValid()) {
    return false;
  }
  auto equirect_group =
      bind_group_pool.AllocateBindGroup(equirect_pipeline.pipeline.get(), 0);
  auto environment_group =
      bind_group_pool.AllocateBindGroup(irradiance_pipeline.pipeline.get(), 0);
  if (!equirect_group || !environment_group) {
    return false;
  }
  bind_group_pool.WriteImageSampler(equirect_group.get(), 0,
                                    equirect_texture.get(),
                                    equirect_sampler.get());
  bind_group_pool.WriteImageSampler(environment_group.get(), 0,
                                    environment.get(),
                                    environment_sampler.get());

  auto command_buffer =
      std::make_unique<D3D12RHICommandBuffer>(native_device,
                                              RHICommandBufferDesc{});
  if (!command_buffer->NativeList() || !command_buffer->Begin()) {
    return false;
  }
  for (uint32_t face = 0; face < 6; ++face) {
    D3D12IBLBakeConstants constants;
    constants.face_index = face;
    if (!RecordD3D12IBLPass(
            command_buffer.get(), equirect_pipeline.pipeline.get(),
            vertex_buffer.get(), native_environment, face, 0, env_cube_size,
            env_cube_size, equirect_group.get(), &constants)) {
      return false;
    }
  }
  for (uint32_t face = 0; face < 6; ++face) {
    D3D12IBLBakeConstants constants;
    constants.face_index = face;
    if (!RecordD3D12IBLPass(
            command_buffer.get(), irradiance_pipeline.pipeline.get(),
            vertex_buffer.get(), native_irradiance, face, 0,
            kIrradianceSize, kIrradianceSize, environment_group.get(),
            &constants)) {
      return false;
    }
  }
  for (uint32_t mip = 0; mip < kPrefilteredMipLevels; ++mip) {
    const uint32_t size = std::max(1u, kPrefilteredSize >> mip);
    for (uint32_t face = 0; face < 6; ++face) {
      D3D12IBLBakeConstants constants;
      constants.face_index = face;
      constants.roughness = static_cast<float>(mip) /
                            static_cast<float>(kPrefilteredMipLevels - 1);
      if (!RecordD3D12IBLPass(
              command_buffer.get(), prefilter_pipeline.pipeline.get(),
              vertex_buffer.get(), native_prefiltered, face, mip, size, size,
              environment_group.get(), &constants)) {
        return false;
      }
    }
  }
  if (!RecordD3D12IBLPass(
          command_buffer.get(), brdf_pipeline.pipeline.get(),
          vertex_buffer.get(), native_brdf_lut, 0, 0, kBRDFLUTSize,
          kBRDFLUTSize, nullptr, nullptr) ||
      !SubmitD3D12IBLBake(native_device, command_buffer.get())) {
    LOG_ERROR("Failed to submit D3D12 IBL bake commands");
    return false;
  }

  RHISamplerDesc prefilter_sampler_desc = clamp_sampler_desc;
  prefilter_sampler_desc.max_lod =
      static_cast<float>(kPrefilteredMipLevels - 1);
  out_result->skybox_texture = std::move(environment);
  out_result->skybox_sampler = std::move(environment_sampler);
  out_result->skybox_size = env_cube_size;
  out_result->irradiance_texture = std::move(irradiance);
  out_result->irradiance_sampler =
      CreateRHISampler(device, clamp_sampler_desc);
  out_result->irradiance_size = kIrradianceSize;
  out_result->prefiltered_texture = std::move(prefiltered);
  out_result->prefiltered_sampler =
      CreateRHISampler(device, prefilter_sampler_desc);
  out_result->prefiltered_size = kPrefilteredSize;
  out_result->prefiltered_mip_levels = kPrefilteredMipLevels;
  out_result->brdf_lut_texture = std::move(brdf_lut);
  out_result->brdf_lut_sampler =
      CreateRHISampler(device, clamp_sampler_desc);
  out_result->brdf_lut_size = kBRDFLUTSize;
  if (!out_result->irradiance_sampler || !out_result->prefiltered_sampler ||
      !out_result->brdf_lut_sampler) {
    return false;
  }
  LOG_INFO("D3D12 IBL textures baked successfully on GPU");
  return true;
}

} // namespace leisure
