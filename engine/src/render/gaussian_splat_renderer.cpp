#include "gaussian_splat_renderer.h"
#include "leisure/core/logger.h"
#include "leisure/core/performance_stats.h"
#include "leisure/render/render_graph.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "renderer_impl.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace leisure {
GaussianHandle Renderer::CreateGaussianAsset(const GaussianAssetData &data) {
  if (!device_)
    return {};
  if (!gaussian_renderer_)
    gaussian_renderer_ = std::make_unique<GaussianSplatRenderer>(*this);
  return gaussian_renderer_->Create(data);
}
void Renderer::DestroyGaussianAsset(GaussianHandle handle) {
  if (gaussian_renderer_)
    gaussian_renderer_->Destroy(handle);
}
SceneRenderGraphOutputs Renderer::AddGaussianSplatPasses(
    RenderGraph &graph, uint32_t image_index, const RenderFrameData &frame,
    SceneRenderGraphOutputs inputs, uint32_t width, uint32_t height) {
  if (!gaussian_renderer_ || frame.gaussians.empty())
    return inputs;
  if (!inputs.IsValid() || !width || !height)
    return {};
  return gaussian_renderer_->AddPasses(graph, image_index, frame, inputs, width,
                                       height);
}
namespace {
constexpr uint32_t kGroupSize = 256;
uint32_t Groups(uint32_t n) { return (n + kGroupSize - 1) / kGroupSize; }
RenderGraphBufferHandle Buffer(RenderGraph &g, uint32_t n, uint32_t stride,
                               const char *name) {
  return g.CreateBuffer({.size = size_t(n) * stride,
                         .structure_stride = stride,
                         .debug_name = name});
}
void Bind(PassParameters &p, const char *name, BufferHandle h, size_t bytes) {
  p.SetBuffer(name, h, 0, bytes);
}
bool SupportedTransform(const Mat4 &m) {
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r)
      if (!std::isfinite(m[c][r]))
        return false;
  Mat3 a(m);
  const float s2 = glm::dot(a[0], a[0]);
  if (s2 < 1e-12f || glm::determinant(a) <= 0)
    return false;
  Mat3 gram = glm::transpose(a) * a / s2;
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r)
      if (std::abs(gram[c][r] - (c == r ? 1.0f : 0.0f)) > 1e-4f)
        return false;
  return std::abs(m[0][3]) < 1e-6f && std::abs(m[1][3]) < 1e-6f &&
         std::abs(m[2][3]) < 1e-6f && std::abs(m[3][3] - 1) < 1e-6f;
}
} // namespace

GaussianSplatRenderer::~GaussianSplatRenderer() {
  for (uint32_t i = 0; i < assets_.size(); ++i)
    if (assets_[i].live)
      Destroy(GaussianHandle::FromParts(i, assets_[i].generation));
  CleanupPipelines();
}

void GaussianSplatRenderer::CleanupPipelines() {
  for (auto p :
       {project_, histogram_, scan_, scan_add_, scatter_, raster_, transfer_})
    if (p.IsValid())
      renderer_.DestroyTechnique(p);
  for (auto s : shaders_)
    renderer_.DestroyShaderModule(s);
  shaders_.clear();
  project_ = histogram_ = scan_ = scan_add_ = scatter_ = raster_ =
      transfer_ = {};
}

bool GaussianSplatRenderer::Initialize() {
  if (transfer_.IsValid())
    return true;
  auto shader = [&](const char *file) {
    auto h = renderer_.LoadShaderModule(
        std::string("engine://shaders/gaussian_splatting/") + file, "main");
    if (h.IsValid())
      shaders_.push_back(h);
    return h;
  };
  project_ = renderer_.CreateComputeTechnique(shader("project.slang"));
  histogram_ = renderer_.CreateComputeTechnique(shader("histogram.slang"));
  scan_ = renderer_.CreateComputeTechnique(shader("scan.slang"));
  scan_add_ = renderer_.CreateComputeTechnique(shader("scan_add.slang"));
  scatter_ = renderer_.CreateComputeTechnique(shader("scatter.slang"));
  GraphicsPipelineDesc desc;
  desc.vertex_shader = shader("splat.vert.slang");
  desc.fragment_shader = shader("splat.frag.slang");
  desc.color_attachment_format = RHIFormat::R16G16B16A16_SFLOAT;
  desc.cull_mode = CullMode::None;
  desc.depth_write_enable = false;
  desc.depth_compare_op = DepthCompareOp::LessOrEqual;
  desc.blend_enable = true;
  desc.source_color_blend_factor = BlendFactor::One;
  raster_ = renderer_.CreateGraphicsTechnique(desc);
  desc.vertex_shader = renderer_.LoadShaderModule(
      "engine://shaders/post_processing/fullscreen.vert.slang", "main");
  shaders_.push_back(desc.vertex_shader);
  desc.fragment_shader = shader("transfer.frag.slang");
  desc.depth_test_enable = false;
  desc.depth_attachment_format = RHIFormat::Undefined;
  desc.blend_enable = false;
  transfer_ = renderer_.CreateGraphicsTechnique(desc);
  const bool valid = project_.IsValid() && histogram_.IsValid() &&
                     scan_.IsValid() && scan_add_.IsValid() &&
                     scatter_.IsValid() && raster_.IsValid() &&
                     transfer_.IsValid();
  if (!valid)
    CleanupPipelines();
  return valid;
}

GaussianHandle GaussianSplatRenderer::Create(const GaussianAssetData &data) {
  const size_t n = data.geometry.size();
  const uint32_t coefficients = (data.sh_degree + 1) * (data.sh_degree + 1);
  if (data.sh_degree > 3 || data.sh_stride != ((coefficients * 3 + 3) & ~3u) ||
      n > 4'000'000 || data.sh.size() != n * data.sh_stride)
    return {};
  const uint64_t range =
      renderer_.device_->GetCapabilities().max_storage_buffer_range;
  if (range < std::max<size_t>(48, data.sh_stride * 4))
    return {};
  Asset asset;
  asset.live = true;
  asset.count = uint32_t(n);
  asset.degree = data.sh_degree;
  asset.stride = data.sh_stride;
  asset.basis = data.source_to_engine_basis;
  const uint32_t capacity = uint32_t(std::min<uint64_t>(
      65535 * 256, range / std::max(48u, data.sh_stride * 4)));
  for (uint32_t offset = 0; offset < n;) {
    const uint32_t count = std::min(capacity, uint32_t(n) - offset);
    Chunk chunk;
    chunk.count = count;
    chunk.geometry =
        renderer_.CreateBuffer({.size = size_t(count) * 48,
                                .structure_stride = 48,
                                .initial_data = data.geometry.data() + offset,
                                .debug_name = "Gaussian geometry"});
    chunk.sh = renderer_.CreateBuffer(
        {.size = size_t(count) * data.sh_stride * 4,
         .structure_stride = 4,
         .initial_data = data.sh.data() + size_t(offset) * data.sh_stride,
         .debug_name = "Gaussian SH"});
    asset.chunks.push_back(chunk);
    if (!chunk.geometry.IsValid() || !chunk.sh.IsValid()) {
      for (auto c : asset.chunks) {
        renderer_.RetireBuffer(c.geometry);
        renderer_.RetireBuffer(c.sh);
      }
      return {};
    }
    offset += count;
  }
  auto handle = renderer_.AllocateGaussianHandle();
  if (assets_.size() <= handle.index)
    assets_.resize(size_t(handle.index) + 1);
  asset.generation = handle.generation;
  assets_[handle.index] = std::move(asset);
  return handle;
}

void GaussianSplatRenderer::Destroy(GaussianHandle handle) {
  if (!handle.IsValid() || handle.index >= assets_.size())
    return;
  auto &asset = assets_[handle.index];
  if (!asset.live || asset.generation != handle.generation)
    return;
  for (auto c : asset.chunks) {
    renderer_.RetireBuffer(c.geometry);
    renderer_.RetireBuffer(c.sh);
  }
  asset.chunks.clear();
  asset.live = false;
  renderer_.ReleaseGaussianHandle(handle);
}

RenderGraphBufferView GaussianSplatRenderer::Scan(RenderGraph &graph,
                                                  RenderGraphBufferView input,
                                                  uint32_t count) {
  const uint32_t groups = Groups(count);
  const auto output = Buffer(graph, count, 4, "Gaussian scan");
  const auto sums = Buffer(graph, groups, 4, "Gaussian scan sums");
  struct Data {
    RenderGraphBufferView input, output, sums;
  };
  auto scanned = graph.AddPass<Data>(
      "GS Scan",
      [=](RenderGraphPassBuilder &b, Data &d) {
        d.input = b.ReadStorageBuffer(input);
        d.output = b.WriteStorageBuffer(output);
        d.sums = b.WriteStorageBuffer(sums);
      },
      [=, this](const Data &d, const RenderGraphContext &c) {
        PassParameters p;
        p.SetInt("count", count);
        Bind(p, "gInput", c.ResolveBuffer(d.input), size_t(count) * 4);
        Bind(p, "gOutput", c.ResolveBuffer(d.output), size_t(count) * 4);
        Bind(p, "gSums", c.ResolveBuffer(d.sums), size_t(groups) * 4);
        return renderer_.DispatchCompute(c.command_buffer, scan_, groups, 1, 1,
                                         p);
      });
  if (groups == 1)
    return scanned.output;
  auto prefixes = Scan(graph, scanned.sums, groups);
  auto combined = Buffer(graph, count, 4, "Gaussian scan offsets");
  return graph
      .AddPass<Data>(
          "GS Scan Add",
          [=](RenderGraphPassBuilder &b, Data &d) {
            d.input = b.ReadStorageBuffer(scanned.output);
            d.sums = b.ReadStorageBuffer(prefixes);
            d.output = b.WriteStorageBuffer(combined);
          },
          [=, this](const Data &d, const RenderGraphContext &c) {
            PassParameters p;
            p.SetInt("count", count);
            Bind(p, "gInput", c.ResolveBuffer(d.input), size_t(count) * 4);
            Bind(p, "gOutput", c.ResolveBuffer(d.output), size_t(count) * 4);
            Bind(p, "gSums", c.ResolveBuffer(d.sums), size_t(groups) * 4);
            return renderer_.DispatchCompute(c.command_buffer, scan_add_,
                                             groups, 1, 1, p);
          })
      .output;
}

RenderGraphTextureView
GaussianSplatRenderer::Transfer(RenderGraph &graph, uint32_t image_index,
                                RenderGraphTextureView input, bool encode,
                                uint32_t width, uint32_t height) {
  RenderTextureDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = RHIFormat::R16G16B16A16_SFLOAT;
  auto target = graph.CreateTexture(desc);
  struct Data {
    RenderGraphTextureView input, output;
  };
  return graph
      .AddPass<Data>(
          encode ? "GS Reference Encode" : "GS Reference Decode",
          [=](RenderGraphPassBuilder &b, Data &d) {
            d.input = b.ReadSampledTexture(input);
            d.output =
                b.WriteColor(target, RenderGraphAttachmentOps::DontCareStore());
          },
          [=, this](const Data &d, const RenderGraphContext &c) {
            FullscreenPassDesc p;
            p.technique = transfer_;
            p.color_target = c.ResolveTexture(d.output);
            p.color_attachment_ops = RenderGraphAttachmentOps::DontCareStore();
            p.parameters.SetTexture("gSource", c.ResolveTexture(d.input));
            p.parameters.SetInt("encode", encode ? 1 : 0);
            return renderer_.RenderFullscreenPass(c.command_buffer, image_index,
                                                  p);
          })
      .output;
}

RenderGraphBufferView GaussianSplatRenderer::SortGaussianKeys(
    RenderGraph &graph, RenderGraphBufferView keys, uint32_t count,
    uint32_t groups, bool sort_enabled) {
  for (uint32_t shift = 0; sort_enabled && shift < 32;
       shift += 4) {
    auto histogram = Buffer(graph, groups * 16, 4, "Gaussian histogram");
    struct SortData {
      RenderGraphBufferView keys, offsets, output;
    };
    const auto hist = graph.AddPass<SortData>(
        "GS Histogram",
        [=](RenderGraphPassBuilder &b, SortData &d) {
          d.keys = b.ReadStorageBuffer(keys);
          d.output = b.WriteStorageBuffer(histogram);
        },
        [=, this](const SortData &d, const RenderGraphContext &c) {
          PassParameters p;
          p.SetInt("count", count);
          p.SetInt("groups", groups);
          p.SetInt("shift", shift);
          Bind(p, "gKeys", c.ResolveBuffer(d.keys), size_t(count) * 8);
          Bind(p, "gHistogram", c.ResolveBuffer(d.output),
               size_t(groups) * 16 * 4);
          return renderer_.DispatchCompute(c.command_buffer, histogram_,
                                           groups, 1, 1, p);
        });
    auto offsets = Scan(graph, hist.output, groups * 16);
    auto output = Buffer(graph, count, 8, "Gaussian sorted keys");
    keys = graph
               .AddPass<SortData>(
                   "GS Stable Scatter",
                   [=](RenderGraphPassBuilder &b, SortData &d) {
                     d.keys = b.ReadStorageBuffer(keys);
                     d.offsets = b.ReadStorageBuffer(offsets);
                     d.output = b.WriteStorageBuffer(output);
                   },
                   [=, this](const SortData &d, const RenderGraphContext &c) {
                     PassParameters p;
                     p.SetInt("count", count);
                     p.SetInt("groups", groups);
                     p.SetInt("shift", shift);
                     Bind(p, "gKeys", c.ResolveBuffer(d.keys),
                          size_t(count) * 8);
                     Bind(p, "gOffsets", c.ResolveBuffer(d.offsets),
                          size_t(groups) * 16 * 4);
                     Bind(p, "gOutput", c.ResolveBuffer(d.output),
                          size_t(count) * 8);
                     return renderer_.DispatchCompute(
                         c.command_buffer, scatter_, groups, 1, 1, p);
                   })
               .output;
  }
  return keys;
}

bool GaussianSplatRenderer::AddProjectionPass(
    RenderGraph &graph, uint32_t image_index, const RenderFrameData &frame,
    const std::vector<GaussianSplatSubmission> &submissions,
    const RenderView &view, bool reference, uint32_t width, uint32_t height,
    GaussianProjection *out) {
  struct Job {
    Chunk chunk;
    uint32_t stride;
    PassParameters params;
  };
  std::vector<Job> jobs;
  uint32_t count = 0;
  const Vec4 viewport(view.viewport.x * width, view.viewport.y * height,
                      view.viewport.width * width,
                      view.viewport.height * height);
  if (viewport.z < 1 || viewport.w < 1)
    return true;
  for (const auto &instance : submissions) {
    if (!(instance.layer_mask & view.layer_mask) ||
        !instance.asset.IsValid() || instance.asset.index >= assets_.size())
      continue;
    const auto &asset = assets_[instance.asset.index];
    if (!asset.live || asset.generation != instance.asset.generation)
      continue;
    if (!SupportedTransform(instance.model)) {
      LOG_ERROR(
          "Gaussian instance requires positive uniform scale, no shear");
      continue;
    }
    const uint64_t total = uint64_t(count) + asset.count;
    const uint64_t limit = std::min<uint64_t>(
        4'000'000,
        renderer_.device_->GetCapabilities().max_storage_buffer_range / 64);
    if (total > limit) {
      LOG_ERROR("Gaussian view exceeds output storage budget ({} > {})",
                total, limit);
      return false;
    }
    for (auto chunk : asset.chunks) {
      PassParameters p;
      p.SetMatrix4("modelView", view.frame.view * instance.model);
      p.SetMatrix4("projection", view.frame.projection);
      p.SetVector4("sourceRow0", Vec4(asset.basis[0], 0));
      p.SetVector4("sourceRow1", Vec4(asset.basis[1], 0));
      p.SetVector4("sourceRow2", Vec4(asset.basis[2], 0));
      p.SetVector4("cameraLocal", glm::inverse(instance.model) *
                                      Vec4(view.frame.camera_pos, 1));
      p.SetVector4("viewport", viewport);
      p.SetVector4("tint", instance.tint);
      const auto &s = frame.gaussian_settings;
      p.SetVector4("quality", Vec4(std::max(s.filter_variance, 0.0f),
                                   std::clamp(s.alpha_min, 1e-6f, 0.99f),
                                   std::clamp(s.alpha_max, 0.0f, 0.999f),
                                   std::clamp(s.max_radius, 1.0f, 65536.0f)));
      p.SetInt("count", chunk.count);
      p.SetInt("outputOffset", count);
      p.SetInt("shStride", asset.stride);
      p.SetInt("degree",
               std::min(asset.degree, s.max_sh_degree) | (reference ? 4 : 0));
      jobs.push_back({chunk, asset.stride, std::move(p)});
      count += chunk.count;
    }
  }
  if (!count)
    return true;
  const auto projected = Buffer(graph, count, 64, "Gaussian projected");
  const auto key_buffer = Buffer(graph, count, 8, "Gaussian keys");
  struct ProjectData {
    RenderGraphBufferView projected, keys;
  };
  const auto projection = graph.AddPass<ProjectData>(
      "GS Project and SH",
      [=](RenderGraphPassBuilder &b, ProjectData &d) {
        for (const auto &job : jobs) {
          b.ReadStorageBuffer(job.chunk.geometry,
                              {0, size_t(job.chunk.count) * 48});
          b.ReadStorageBuffer(job.chunk.sh,
                              {0, size_t(job.chunk.count) * job.stride * 4});
        }
        d.projected = b.WriteStorageBuffer(projected);
        d.keys = b.WriteStorageBuffer(key_buffer);
      },
      [=, this](const ProjectData &d, const RenderGraphContext &c) {
        for (const auto &job : jobs) {
          auto p = job.params;
          Bind(p, "gGeometry", job.chunk.geometry,
               size_t(job.chunk.count) * 48);
          Bind(p, "gSH", job.chunk.sh,
               size_t(job.chunk.count) * job.stride * 4);
          Bind(p, "gProjected", c.ResolveBuffer(d.projected),
               size_t(count) * 64);
          Bind(p, "gKeys", c.ResolveBuffer(d.keys), size_t(count) * 8);
          if (!renderer_.DispatchCompute(c.command_buffer, project_,
                                         Groups(job.chunk.count), 1, 1, p))
            return false;
        }
        return true;
      });
  out->projected = projection.projected;
  out->keys = projection.keys;
  out->count = count;
  out->viewport = viewport;
  return true;
}

SceneRenderGraphOutputs GaussianSplatRenderer::AddPasses(
    RenderGraph &graph, uint32_t image_index, const RenderFrameData &frame,
    SceneRenderGraphOutputs inputs, uint32_t width, uint32_t height) {
  if (frame.gaussians.empty())
    return inputs;
  if (!Initialize()) {
    LOG_ERROR("Gaussian shader initialization failed");
    return {};
  }
  const bool reference =
      frame.gaussian_settings.color_mode == GaussianColorMode::ReferenceEncoded;
  if (reference)
    inputs.color_hdr =
        Transfer(graph, image_index, inputs.color_hdr, true, width, height);
  auto submissions = frame.gaussians;
  std::stable_sort(
      submissions.begin(), submissions.end(),
      [](const auto &a, const auto &b) { return a.stable_id < b.stable_id; });
  auto views = frame.views;
  if (views.empty()) {
    RenderView view;
    view.frame = frame.frame;
    views.push_back(view);
  }
  for (const auto &view : views) {
    GaussianProjection projection;
    if (!AddProjectionPass(graph, image_index, frame, submissions, view,
                           reference, width, height, &projection)) {
      return {};
    }
    if (!projection.count)
      continue;
    const uint32_t count = projection.count;
    const Vec4 viewport = projection.viewport;
    RenderGraphBufferView keys = SortGaussianKeys(
        graph, projection.keys, count, Groups(count),
        frame.gaussian_settings.sort);
    struct RasterData {
      RenderGraphTextureView color, depth;
      RenderGraphBufferView projected, keys;
    };
    const auto raster = graph.AddPass<RasterData>(
        "GS Raster",
        [=](RenderGraphPassBuilder &b, RasterData &d) {
          d.projected = b.ReadStorageBuffer(projection.projected);
          d.keys = b.ReadStorageBuffer(keys);
          d.color = b.WriteColor(inputs.color_hdr,
                                 RenderGraphAttachmentOps::LoadStore());
          d.depth = b.ReadDepthAttachment(inputs.depth);
        },
        [=, this](const RasterData &d, const RenderGraphContext &c) {
          return Raster(c, c.ResolveTexture(d.color), c.ResolveTexture(d.depth),
                        c.ResolveBuffer(d.projected), c.ResolveBuffer(d.keys),
                        count, viewport);
        });
    inputs.color_hdr = raster.color;
  }
  if (reference)
    inputs.color_hdr =
        Transfer(graph, image_index, inputs.color_hdr, false, width, height);
  return inputs;
}

bool GaussianSplatRenderer::Raster(const RenderGraphContext &c,
                                   TextureHandle color, TextureHandle depth,
                                   BufferHandle projected, BufferHandle keys,
                                   uint32_t count, Vec4 viewport) {
  auto &resource = renderer_.pipelines_.at(raster_.pipeline);
  auto *pipeline = renderer_.ResolveGraphicsPipeline(
      &resource, renderer_.ResolveTargetFormat(color), 1, true);
  if (!pipeline)
    return false;
  uint32_t width = 0, height = 0;
  renderer_.GetTextureLogicalExtent(color, &width, &height);
  auto depth_ops = RHIAttachmentOps::LoadStore();
  depth_ops.depth_read_only = true;
  if (!c.command_buffer->BeginTextureRendering(
          renderer_.ResolveTexture(color), renderer_.ResolveTexture(depth),
          width, height, RHIAttachmentOps::LoadStore(), depth_ops))
    return false;
  auto *cmd = c.command_buffer;
  cmd->SetViewport(viewport.x, viewport.y, viewport.z, viewport.w);
  cmd->SetScissor(uint32_t(viewport.x), uint32_t(viewport.y),
                  uint32_t(viewport.z), uint32_t(viewport.w));
  cmd->BindPipeline(pipeline);
  PassParameters p;
  Bind(p, "gProjected", projected, size_t(count) * 64);
  Bind(p, "gKeys", keys, size_t(count) * 8);
  bool ok = renderer_.BindMaterialResources(cmd, p, resource, pipeline, false);
  if (ok) {
    cmd->SetTransientShaderData(pipeline,
                                resource.layout.push_constant_stage_flags, 0,
                                sizeof(viewport), &viewport);
    ok = cmd->Draw(6, count, 0, 0);
    if (ok && renderer_.performance_stats_)
      renderer_.performance_stats_->RecordDrawCall(uint64_t(count) * 2);
  }
  return cmd->EndTextureRendering(renderer_.ResolveTexture(color),
                                  renderer_.ResolveTexture(depth)) &&
         ok;
}
} // namespace leisure
