#include "leisure/core/gaussian_asset.h"
#include "leisure/core/resource_locator.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_factory.h"
#include "render/renderer_impl.h"
#include "render/shader_compiler.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>
#include <numeric>
#include <random>

namespace leisure {
namespace {
using NativeBuffer = std::unique_ptr<IRHIBuffer>;
struct Kernel {
  std::unique_ptr<IRHIShader> shader;
  std::unique_ptr<IRHIPipeline> pipeline;
  std::unique_ptr<IRHIBindGroupLayout> layout;
  std::vector<RHIDescriptorType> types;
  uint32_t push_size = 0;
};
class GaussianGPU : public ::testing::TestWithParam<RHIBackend> {
protected:
  std::unique_ptr<IRHIDevice> device;
  std::unordered_map<IRHIBuffer *, RHIBufferState> states;
  void SetUp() override {
    RHIDeviceConfig c;
    c.backend = GetParam();
    c.enable_presentation = false;
    c.enable_debug_validation = true;
    device = CreateRHIDevice(c);
    ASSERT_TRUE(device);
    ASSERT_TRUE(device->Initialize());
  }
  NativeBuffer Buffer(size_t count, uint32_t stride,
                      const void *initial = nullptr) {
    auto b = CreateRHIBuffer(device.get(), {.size = count * stride,
                                            .structure_stride = stride,
                                            .initial_data = initial});
    EXPECT_TRUE(b && b->IsValid());
    if (b)
      states[b.get()] = RHIBufferState::Undefined;
    return b;
  }
  Kernel Load(const char *name, std::initializer_list<RHIDescriptorType> types,
              uint32_t push_size) {
    Kernel k;
    k.types = types;
    k.push_size = push_size;
    const auto path = std::filesystem::path(LEISURE_GAUSSIAN_SHADER_DIR) / name;
    RHIShaderArtifact a;
    a.stage = RHIShaderStage::Compute;
    a.source_path = path.generic_string();
    a.target = GetParam() == RHIBackend::D3D12 ? RHIShaderTarget::DXIL
                                               : RHIShaderTarget::SPIRV;
    auto compiled =
        ShaderCompiler::CompileSlangToBinary(a.source_path, a.target, "main");
    EXPECT_TRUE(compiled);
    if (!compiled)
      return k;
    a.binary = std::move(compiled.value);
    k.shader = CreateRHIShader(device.get(), a);
    EXPECT_TRUE(k.shader && k.shader->IsValid());
    RHIPipelineDesc p;
    p.compute_shader = k.shader.get();
    p.transient_shader_data_size = push_size;
    p.transient_shader_data_stage_flags = ShaderStage::Compute;
    uint32_t binding = 0;
    for (auto type : types)
      p.bind_group_bindings.push_back({.binding = binding++,
                                       .descriptor_type = type,
                                       .descriptor_count = 1,
                                       .stage_flags = ShaderStage::Compute});
    k.layout = CreateRHIBindGroupLayout(device.get(), p.bind_group_bindings);
    k.pipeline = CreateRHIPipeline(device.get(), p);
    EXPECT_TRUE(k.pipeline && k.pipeline->IsValid());
    return k;
  }
  bool Dispatch(Kernel &k, std::initializer_list<IRHIBuffer *> buffers,
                uint32_t groups, const void *params) {
    auto pool =
        CreateRHIBindGroupPool(device.get(), 8,
                               {RHIDescriptorType::ReadOnlyStorageBuffer,
                                RHIDescriptorType::ReadWriteStorageBuffer});
    auto group = pool->AllocateBindGroup(k.layout.get());
    auto cmd = device->CreateCommandBuffer();
    if (!cmd || !cmd->Begin())
      return false;
    std::vector<RHIBufferBarrier> barriers;
    uint32_t binding = 0;
    for (auto *b : buffers) {
      auto type = k.types[binding];
      auto after = type == RHIDescriptorType::ReadOnlyStorageBuffer
                       ? RHIBufferState::ShaderRead
                       : RHIBufferState::ShaderWrite;
      barriers.push_back(
          {.buffer = b, .before_state = states[b], .after_state = after});
      states[b] = after;
      pool->WriteBuffer(group.get(), binding++, b, 0, b->GetSize(), type);
    }
    if (!cmd->ResourceBarrier({}, barriers) ||
        !cmd->BindPipeline(k.pipeline.get()) ||
        !cmd->BindBindGroup(k.pipeline.get(), group.get(), 0) ||
        !cmd->SetTransientShaderData(k.pipeline.get(), ShaderStage::Compute, 0,
                                     k.push_size, params) ||
        !cmd->Dispatch(groups, 1, 1) || !cmd->ComputeMemoryBarrier() ||
        !cmd->End())
      return false;
    auto fence = device->CreateTimelineFence(0);
    return device->GetQueue(RHIQueueType::Graphics)
               ->Submit({.command_buffers = {cmd.get()},
                         .signal_fences = {{fence.get(), 1}}}) &&
           fence->Wait(1);
  }
};
constexpr auto R = RHIDescriptorType::ReadOnlyStorageBuffer;
constexpr auto W = RHIDescriptorType::ReadWriteStorageBuffer;

double AssociatedLegendre(int degree, int order, double x) {
  double pmm = 1.0;
  if (order > 0) {
    const double root = std::sqrt(1.0 - x * x);
    for (int i = 1; i <= order; ++i)
      pmm *= (2 * i - 1) * root;
  }
  if (degree == order)
    return pmm;

  double previous = pmm;
  double current = (2 * order + 1) * x * pmm;
  if (degree == order + 1)
    return current;

  for (int l = order + 2; l <= degree; ++l) {
    const double next =
        ((2 * l - 1) * x * current - (l + order - 1) * previous) / (l - order);
    previous = current;
    current = next;
  }
  return current;
}

TEST_P(GaussianGPU, ProjectionBindingRegistersRemainDistinctAfterReflection) {
  ResourceLocator locator;
  ASSERT_TRUE(locator.Mount(
      {.scheme = "test",
       .root = std::filesystem::path(LEISURE_GAUSSIAN_SHADER_DIR)}));
  Renderer renderer(locator);
  ShaderLayout layout;
  RHIShaderStage stage{};
  const std::string path = "test://project.slang";
  ASSERT_TRUE(renderer.ReflectShaderModuleLayoutForBackend(
      path, "main", GetParam(), &layout, &stage));
  EXPECT_EQ(layout.push_constant_size, 256u);
  const std::array<const char *, 4> names = {"gGeometry", "gSH", "gProjected",
                                             "gKeys"};
  for (uint32_t i = 0; i < names.size(); ++i) {
    auto binding = std::find_if(
        layout.descriptor_bindings.begin(), layout.descriptor_bindings.end(),
        [&](const auto &b) { return b.name == names[i]; });
    ASSERT_NE(binding, layout.descriptor_bindings.end());
    EXPECT_EQ(binding->binding, i);
    EXPECT_EQ(binding->descriptor_type, i < 2 ? R : W);
  }
}

TEST_P(GaussianGPU,
       EveryShBasisMatchesIndependentLegendreReferenceAfterBasisChange) {
  auto kernel = Load("project.slang", {R, R, W, W}, 256);
  struct Params {
    Mat4 mv, projection;
    Vec4 basis[3], camera, viewport, tint, quality;
    uint32_t count, offset, stride, degree;
  };
  Params p{};
  p.mv = Mat4(1);
  p.projection = glm::perspective(Radians(60.0f), 1.5f, .1f, 100.f);
  p.basis[0] = Vec4(0, 1, 0, 0);
  p.basis[1] = Vec4(1, 0, 0, 0);
  p.basis[2] = Vec4(0, 0, 1, 0);
  p.camera = Vec4(.2f, .3f, .1f, 1);
  p.viewport = Vec4(0, 0, 900, 600);
  p.tint = Vec4(1);
  p.quality = Vec4(.3f, 1.f / 255, .99f, 16384);
  p.count = 16;
  p.stride = 48;
  p.degree = 7; // SH3, encoded reference color.
  std::vector<GaussianGeometry> geometry(
      16,
      {Vec4(.4f, -.2f, -3, .8f), Vec4(.01f, 0, 0, .01f), Vec4(0, .01f, 0, 0)});
  std::vector<float> sh(16 * 48, 0);
  for (uint32_t i = 0; i < 16; ++i)
    sh[i * 48 + i * 3] = .1f;
  auto g = Buffer(16, 48, geometry.data()), s = Buffer(sh.size(), 4, sh.data()),
       out = Buffer(16, 64), keys = Buffer(16, 8);
  ASSERT_TRUE(
      Dispatch(kernel, {g.get(), s.get(), out.get(), keys.get()}, 1, &p));
  std::array<Vec4, 64> actual{};
  ASSERT_TRUE(out->ReadData(actual.data(), sizeof(actual)));
  auto d =
      glm::normalize(glm::dvec3(-.5, .2, -3.1)); // B^T * (center - camera).
  const double phi = std::atan2(d.y, d.x);
  for (int l = 0; l <= 3; ++l)
    for (int m = -l; m <= l; ++m) {
      const int a = std::abs(m), index = l * l + l + m;
      double y = std::sqrt((2 * l + 1) / (4 * std::numbers::pi) *
                           std::tgamma(l - a + 1) / std::tgamma(l + a + 1));
      y *= AssociatedLegendre(l, a, d.z) * (a % 2 ? -1 : 1);
      if (m)
        y *= std::sqrt(2.) * (m < 0 ? std::sin(a * phi) : std::cos(a * phi));
      EXPECT_NEAR(actual[index * 4 + 2].x, .5 + .1 * y, 1e-6)
          << "l=" << l << " m=" << m;
      EXPECT_NEAR(actual[index * 4 + 2].y, .5, 1e-6);
    }
}

TEST_P(GaussianGPU, ProjectionMatchesDoubleJacobianAndSh) {
  auto kernel = Load("project.slang", {R, R, W, W}, 256);
  struct Params {
    Mat4 mv, projection;
    Vec4 basis[3], camera, viewport, tint, quality;
    uint32_t count, offset, stride, degree;
  };
  static_assert(sizeof(Params) == 256);
  Params p{};
  p.mv = Mat4(1);
  p.projection = glm::perspective(Radians(60.0f), 1.5f, 0.1f, 100.0f);
  p.basis[0] = Vec4(1, 0, 0, 0);
  p.basis[1] = Vec4(0, 1, 0, 0);
  p.basis[2] = Vec4(0, 0, 1, 0);
  p.viewport = Vec4(31, 17, 900, 600);
  p.tint = Vec4(1);
  p.quality = Vec4(0.3f, 1.0f / 255, 0.99f, 16384);
  p.count = 3;
  p.stride = 4;
  GaussianGeometry geometry[3] = {
      {Vec4(0.2f, -0.1f, -3, 0.8f), Vec4(.09f, .02f, .01f, .04f),
       Vec4(.005f, .02f, 0, 0)},
      {Vec4(0, 0, 1, 0.8f), Vec4(.1f, 0, 0, .1f), Vec4(0, .1f, 0, 0)},
      {Vec4(0, 0, -0.05f, 0.8f), Vec4(.1f, 0, 0, .1f), Vec4(0, .1f, 0, 0)}};
  float sh[12]{};
  auto g = Buffer(3, 48, geometry), s = Buffer(12, 4, sh), out = Buffer(3, 64),
       keys = Buffer(3, 8);
  ASSERT_TRUE(
      Dispatch(kernel, {g.get(), s.get(), out.get(), keys.get()}, 1, &p));
  std::array<Vec4, 12> projected{};
  ASSERT_TRUE(out->ReadData(projected.data(), sizeof(projected)));
  glm::dmat4 projection(p.projection);
  glm::dvec4 clip =
      projection * glm::dvec4(geometry[0].center_opacity.x,
                              geometry[0].center_opacity.y, -3, 1);
  glm::dvec3 row0(projection[0][0], projection[1][0], projection[2][0]);
  glm::dvec3 row1(projection[0][1], projection[1][1], projection[2][1]);
  glm::dvec3 row3(projection[0][3], projection[1][3], projection[2][3]);
  auto jx = 450.0 * (row0 * clip.w - clip.x * row3) / (clip.w * clip.w);
  auto jy = -300.0 * (row1 * clip.w - clip.y * row3) / (clip.w * clip.w);
  glm::dmat3 covariance(.09, .02, .01, .02, .04, .005, .01, .005, .02);
  const double xx = glm::dot(jx, covariance * jx) + .3,
               xy = glm::dot(jx, covariance * jy),
               yy = glm::dot(jy, covariance * jy) + .3;
  const double det = xx * yy - xy * xy;
  EXPECT_NEAR(projected[0].x, 31 + (clip.x / clip.w + 1) * 450, 1e-4);
  EXPECT_NEAR(projected[0].y, 17 + (1 - clip.y / clip.w) * 300, 1e-4);
  EXPECT_EQ(projected[0].w, 1);
  EXPECT_EQ(projected[4].w, 0);
  EXPECT_EQ(projected[8].w, 0);
  EXPECT_NEAR(projected[1].x, yy / det, 1e-7);
  EXPECT_NEAR(projected[1].y, -xy / det, 1e-7);
  EXPECT_NEAR(projected[1].z, xx / det, 1e-7);
  EXPECT_NEAR(projected[2].x, 0.21404114, 1e-6);
  EXPECT_NEAR(projected[2].w, 0.8, 1e-6);
}

TEST_P(GaussianGPU,
       StableRadixMatchesCpuIncludingMultilevelScanAndInvalidTail) {
  auto hist = Load("histogram.slang", {R, W}, 16),
       scan = Load("scan.slang", {R, W, W}, 16);
  auto add = Load("scan_add.slang", {R, R, W}, 16),
       scatter = Load("scatter.slang", {R, R, W}, 16);
  std::function<NativeBuffer(IRHIBuffer *, uint32_t)> prefix =
      [&](IRHIBuffer *input, uint32_t n) {
        uint32_t groups = (n + 255) / 256;
        UVec4 p(n, 0, 0, 0);
        auto output = Buffer(n, 4), sums = Buffer(groups, 4);
        EXPECT_TRUE(
            Dispatch(scan, {input, output.get(), sums.get()}, groups, &p));
        if (groups == 1)
          return output;
        auto offsets = prefix(sums.get(), groups);
        auto combined = Buffer(n, 4);
        EXPECT_TRUE(Dispatch(add, {output.get(), offsets.get(), combined.get()},
                             groups, &p));
        return combined;
      };
  std::mt19937 rng(1234);
  // Include partial/full bitmask words and workgroups as well as multi-level
  // scans; compare both keys and original indices to the CPU stable sort.
  for (uint32_t n : {1u, 31u, 32u, 33u, 255u, 256u, 257u, 65537u,
                     1'048'577u}) {
    std::vector<UVec2> source(n);
    for (uint32_t i = 0; i < n; ++i)
      source[i] = UVec2(i % 11 == 0 ? UINT32_MAX : rng() % 997, i);
    auto expected = source;
    std::stable_sort(expected.begin(), expected.end(),
                     [](auto a, auto b) { return a.x < b.x; });
    auto keys = Buffer(n, 8, source.data()), output = Buffer(n, 8);
    uint32_t groups = (n + 255) / 256;
    for (uint32_t shift = 0; shift < 32; shift += 4) {
      UVec4 p(n, groups, shift, 0);
      auto counts = Buffer(groups * 16, 4);
      ASSERT_TRUE(Dispatch(hist, {keys.get(), counts.get()}, groups, &p));
      auto offsets = prefix(counts.get(), groups * 16);
      ASSERT_TRUE(Dispatch(scatter, {keys.get(), offsets.get(), output.get()},
                           groups, &p));
      keys.swap(output);
    }
    std::vector<UVec2> actual(n);
    ASSERT_TRUE(keys->ReadData(actual.data(), size_t(n) * 8));
    ASSERT_EQ(actual, expected) << "count " << n;
  }
}
#ifdef _WIN32
INSTANTIATE_TEST_SUITE_P(Backends, GaussianGPU,
                         ::testing::Values(RHIBackend::D3D12,
                                           RHIBackend::Vulkan));
#else
INSTANTIATE_TEST_SUITE_P(Backends, GaussianGPU,
                         ::testing::Values(RHIBackend::Vulkan));
#endif
} // namespace
} // namespace leisure
