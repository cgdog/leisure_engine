#include <array>
#include <filesystem>

#include "core/utf8_path.h"
#include "leisure/core/logger.h"
#include "leisure/rhi/rhi_constants.h"
#include "render/shader_artifact.h"
#include "webgpu_commands.h"

namespace leisure::webgpu {
namespace {

struct FaceConstants {
  uint32_t face;
  float roughness;
  float padding[2]{};
};
static_assert(sizeof(FaceConstants) == 16);

std::unique_ptr<Shader> LoadStage(Device& device,
                                  const std::filesystem::path& path,
                                  RHIShaderStage stage) {
  RHIShaderArtifact artifact;
  artifact.stage = stage;
  artifact.target = RHIShaderTarget::WGSL;
  artifact.source_path = PathToUtf8(path);
  if (!render_detail::LoadShaderArtifactPayload(artifact, false))
    return nullptr;
  auto shader = std::make_unique<Shader>(&device, artifact);
  return shader->IsValid() ? std::move(shader) : nullptr;
}

// Each cube face/mip is a separate 2D color attachment. Recording the whole
// bake in queue order lets later passes sample the completed environment cube.
bool RecordBake(Commands& commands, Shader& vertex,
                const std::filesystem::path& fragment_path, Texture& target,
                Texture* source, Sampler* sampler) {
  Device& device = commands.device;
  auto fragment = LoadStage(device, fragment_path, RHIShaderStage::Fragment);
  if (!fragment || !target.IsValid()) return false;

  RHIPipelineDesc desc;
  desc.vertex_shader = &vertex;
  desc.fragment_shader = fragment.get();
  desc.topology = Topology::TriangleList;
  desc.cull_mode = CullMode::None;
  desc.depth_test_enable = false;
  desc.depth_write_enable = false;
  desc.color_attachments = {{.format = target.GetFormat()}};
  if (source) {
    // Float32 filtering is optional. A point sampler still permits HDR input
    // on devices without the feature. Baked half-float cubes always filter.
    const bool nearest = !HasTextureFormatFeatures(
        device.GetTextureFormatFeatures(source->GetFormat()),
        TextureFormatFeature(RHITextureFormatFeature::LinearFiltering));
    desc.bind_group_bindings.push_back({
        .binding = 0,
        .sampler_binding = 1,
        .descriptor_type = RHIDescriptorType::CombinedImageSampler,
        .stage_flags = ShaderStage::Fragment,
        .texture_dimension = source->GetLayerCount() == 6
                                 ? RHISampledTextureDimension::TextureCube
                                 : RHISampledTextureDimension::Texture2D,
        .unfilterable_float = nearest,
    });
    desc.transient_shader_data_size = sizeof(FaceConstants);
    desc.transient_shader_data_stage_flags = ShaderStage::Fragment;
  }
  Pipeline pipeline(&device, desc);
  if (!pipeline.IsValid()) return false;
  Group group(pipeline.layout);
  if (source) {
    Pool pool(&device, 1, {RHIDescriptorType::CombinedImageSampler});
    pool.WriteImageSampler(&group, 0, source, sampler);
  }

  const uint32_t levels = target.GetMipLevels();
  for (uint32_t mip = 0; mip < levels; ++mip) {
    const float roughness = levels > 1 ? float(mip) / float(levels - 1) : 0.0f;
    for (uint32_t face = 0; face < target.GetLayerCount(); ++face) {
      const std::array views = {target.Attachment(face, mip)};
      if (!views.front() ||
          !commands.BeginPass(
              views, {}, RHIAttachmentOps::ClearColorStore(0, 0, 0, 1), {}) ||
          !commands.BindPipeline(&pipeline))
        return false;
      if (source) {
        const FaceConstants constants{face, roughness};
        if (!commands.BindBindGroup(&pipeline, &group, 0) ||
            !commands.SetTransientShaderData(&pipeline, ShaderStage::Fragment,
                                             0, sizeof(constants), &constants))
          return false;
      }
      if (!commands.Draw(3, 1, 0, 0) || !commands.EndPass()) return false;
      target.SetState(RHITextureState::ShaderRead, face, mip);
    }
  }
  return true;
}

}  // namespace

bool BakeIBL(IRHIDevice* owner, const std::string& shader_directory,
             const float* hdr, int width, int height, uint32_t cube_size,
             RHIEnvironmentIBLBakeResult* output) {
  Device* device = Cast<Device>(owner);
  if (!device || !hdr || width <= 0 || height <= 0 || !cube_size || !output)
    return false;
  constexpr auto cube_format = RHIFormat::R16G16B16A16_SFLOAT;
  const auto usage =
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled;
  constexpr uint32_t irradiance_size = 32;
  constexpr uint32_t prefilter_size = 128;
  constexpr uint32_t prefilter_levels = 5;
  constexpr uint32_t lut_size = 256;

  Texture panorama(device, uint32_t(width), uint32_t(height),
                   RHIFormat::R32G32B32A32_SFLOAT, RHITextureUsage::Sampled,
                   hdr);
  auto skybox = std::make_unique<Texture>(device, cube_size, cube_format, usage,
                                          1, nullptr);
  auto irradiance = std::make_unique<Texture>(device, irradiance_size,
                                              cube_format, usage, 1, nullptr);
  auto prefiltered = std::make_unique<Texture>(
      device, prefilter_size, cube_format, usage, prefilter_levels, nullptr);
  auto lut = std::make_unique<Texture>(
      device, lut_size, lut_size, RHIFormat::R16G16_SFLOAT, usage, nullptr);

  RHISamplerDesc clamp;
  clamp.address_mode_u = clamp.address_mode_v = clamp.address_mode_w =
      RHISamplerAddressMode::ClampToEdge;
  auto sampler = std::make_unique<Sampler>(device, clamp);
  auto diffuse_sampler = std::make_unique<Sampler>(device, clamp);
  auto lut_sampler = std::make_unique<Sampler>(device, clamp);
  clamp.max_lod = float(prefilter_levels - 1);
  auto specular_sampler = std::make_unique<Sampler>(device, clamp);
  if (!panorama.IsValid() || !sampler->IsValid() ||
      !diffuse_sampler->IsValid() || !lut_sampler->IsValid() ||
      !specular_sampler->IsValid())
    return false;

  const auto root = PathFromUtf8(shader_directory);
  auto vertex =
      LoadStage(*device, root / "post_processing/fullscreen.vert.slang",
                RHIShaderStage::Vertex);
  Commands commands(*device);
  RHISubmitInfo submission;
  submission.command_buffers.push_back(&commands);
  if (!vertex || !commands.Begin({}) ||
      !RecordBake(commands, *vertex, root / "equirect_to_cube.frag.slang",
                  *skybox, &panorama, sampler.get()) ||
      !RecordBake(commands, *vertex, root / "irradiance_convolution.frag.slang",
                  *irradiance, skybox.get(), sampler.get()) ||
      !RecordBake(commands, *vertex, root / "prefilter.frag.slang",
                  *prefiltered, skybox.get(), sampler.get()) ||
      !RecordBake(commands, *vertex, root / "brdf_lut.frag.slang", *lut,
                  nullptr, nullptr) ||
      !commands.End() || !device->queue.Submit(submission)) {
    LOG_ERROR("Failed to record or submit WebGPU IBL bake");
    return false;
  }

  // Subsequent draws use this same queue, so the browser need not wait for
  // GPU completion on the main thread before consuming these textures.
  output->skybox_texture = std::move(skybox);
  output->skybox_sampler = std::move(sampler);
  output->skybox_size = cube_size;
  output->irradiance_texture = std::move(irradiance);
  output->irradiance_sampler = std::move(diffuse_sampler);
  output->irradiance_size = irradiance_size;
  output->prefiltered_texture = std::move(prefiltered);
  output->prefiltered_sampler = std::move(specular_sampler);
  output->prefiltered_size = prefilter_size;
  output->prefiltered_mip_levels = prefilter_levels;
  output->brdf_lut_texture = std::move(lut);
  output->brdf_lut_sampler = std::move(lut_sampler);
  output->brdf_lut_size = lut_size;
  return true;
}

}  // namespace leisure::webgpu
