#include "render/renderer_impl.h"

#include "../src/render/buffer_alignment.h"
#include "../src/render/buffer_retirement_queue.h"
#include "../src/render/texture_sampling_transform.h"
#include "../src/render/transient_pool_policy.h"

#include <gtest/gtest.h>
#include <type_traits>

namespace leisure {
namespace {

static_assert(!std::is_same_v<TextureHandle, MeshHandle>);
static_assert(!std::is_convertible_v<TextureHandle, MeshHandle>);

class RetirementTestBuffer final : public IRHIBuffer {
public:
    explicit RetirementTestBuffer(int* destruction_count) : destruction_count_(destruction_count) {}
    ~RetirementTestBuffer() override { ++*destruction_count_; }
    RHIBackend GetBackend() const noexcept override { return RHIBackend::Vulkan; }
    size_t GetSize() const override { return 16; }
    bool UpdateData(const void*, size_t, size_t) override { return false; }
    bool ReadData(void*, size_t, size_t) const override { return false; }
    bool IsValid() const override { return true; }
private:
    int* destruction_count_;
};

TEST(RendererBufferRetirementTest, NoSubmittedSlotReleasesNativeStorageImmediately) {
    int destructions=0;
    BufferRetirementQueue queue;
    queue.Retire(std::make_unique<RetirementTestBuffer>(&destructions),0);
    EXPECT_EQ(destructions,1);
    EXPECT_EQ(queue.Size(),0u);
}

TEST(RendererBufferRetirementTest, InFlightStorageSurvivesDuplicateAndUnrelatedSlotCompletions) {
    int destructions=0;
    BufferRetirementQueue queue;
    queue.Retire(std::make_unique<RetirementTestBuffer>(&destructions),3);
    queue.Complete(1);
    queue.Complete(1);
    queue.Complete(9);
    queue.Complete(0);
    EXPECT_EQ(destructions,0);
    EXPECT_EQ(queue.Size(),1u);
    queue.Complete(2);
    EXPECT_EQ(destructions,1);
    EXPECT_EQ(queue.Size(),0u);
}

TEST(RendererBufferRetirementTest, ANewEditMustWaitForCompletionsAfterItsOwnRetirement) {
    int first=0,second=0;
    BufferRetirementQueue queue;
    queue.Retire(std::make_unique<RetirementTestBuffer>(&first),2);
    queue.Complete(0);
    queue.Retire(std::make_unique<RetirementTestBuffer>(&second),2);
    queue.Complete(1);
    EXPECT_EQ(first,1);
    EXPECT_EQ(second,0);
    EXPECT_EQ(queue.Size(),1u);
    queue.Complete(0);
    EXPECT_EQ(second,1);
    EXPECT_EQ(queue.Size(),0u);
}

TEST(RendererBufferRetirementTest, ExplicitGpuIdleReleasesAllPendingNativeStorageOnce) {
    int destructions=0;
    BufferRetirementQueue queue;
    for (int i=0;i<16;++i)
        queue.Retire(std::make_unique<RetirementTestBuffer>(&destructions),3);
    queue.Complete(0);
    queue.Clear();
    queue.Clear();
    EXPECT_EQ(destructions,16);
    EXPECT_EQ(queue.Size(),0u);
}

class OwnershipTestTexture final : public IRHITexture {
public:
    explicit OwnershipTestTexture(int* destruction_count)
        : destruction_count_(destruction_count) {}
    ~OwnershipTestTexture() override {
        if (destruction_count_) {
            ++*destruction_count_;
        }
    }

    RHIBackend GetBackend() const noexcept override {
        return RHIBackend::Vulkan;
    }
    uint32_t GetWidth() const override { return 4; }
    uint32_t GetHeight() const override { return 4; }
    RHIFormat GetFormat() const override {
        return RHIFormat::R8G8B8A8_UNORM;
    }
    bool IsValid() const override { return true; }
    uint32_t GetLayerCount() const override { return 1; }
    uint32_t GetMipLevels() const override { return 1; }
    RHITextureState GetState(uint32_t, uint32_t) const override {
        return state_;
    }
    void SetState(RHITextureState state, uint32_t, uint32_t) override {
        state_ = state;
    }
    bool ReadData(void*, size_t, size_t, uint32_t, uint32_t) const override {
        return false;
    }

private:
    int* destruction_count_ = nullptr;
    RHITextureState state_ = RHITextureState::ShaderRead;
};

class OwnershipTestSampler final : public IRHISampler {
public:
    explicit OwnershipTestSampler(int* destruction_count)
        : destruction_count_(destruction_count) {}
    ~OwnershipTestSampler() override {
        if (destruction_count_) {
            ++*destruction_count_;
        }
    }

    RHIBackend GetBackend() const noexcept override {
        return RHIBackend::Vulkan;
    }
    bool IsValid() const override { return true; }

private:
    int* destruction_count_ = nullptr;
};

TEST(RendererTextureOwnershipTest, AdoptedTextureHasOneRendererOwner) {
    int texture_destructions = 0;
    int sampler_destructions = 0;
    Renderer renderer;
    auto texture =
        std::make_unique<OwnershipTestTexture>(&texture_destructions);
    auto sampler =
        std::make_unique<OwnershipTestSampler>(&sampler_destructions);
    IRHITexture* texture_pointer = texture.get();
    IRHISampler* sampler_pointer = sampler.get();

    const TextureHandle handle =
        renderer.AdoptTexture(std::move(texture), std::move(sampler));

    ASSERT_NE(handle, INVALID_TEXTURE);
    EXPECT_EQ(texture, nullptr);
    EXPECT_EQ(sampler, nullptr);
    TextureBindingInfo binding;
    ASSERT_TRUE(renderer.GetTextureBinding(handle, &binding));
    EXPECT_EQ(binding.texture, texture_pointer);
    EXPECT_EQ(binding.sampler, sampler_pointer);
    EXPECT_EQ(texture_destructions, 0);
    EXPECT_EQ(sampler_destructions, 0);

    renderer.DestroyTexture(handle);
    EXPECT_EQ(texture_destructions, 1);
    EXPECT_EQ(sampler_destructions, 1);
    EXPECT_FALSE(renderer.GetTextureBinding(handle, &binding));
}

TEST(RendererTextureOwnershipTest, BorrowedTextureKeepsExternalOwner) {
    int texture_destructions = 0;
    int sampler_destructions = 0;
    Renderer renderer;
    auto texture =
        std::make_unique<OwnershipTestTexture>(&texture_destructions);
    auto sampler =
        std::make_unique<OwnershipTestSampler>(&sampler_destructions);

    const TextureHandle handle = renderer.RegisterBorrowedTexture(
        texture.get(), sampler.get());

    ASSERT_NE(handle, INVALID_TEXTURE);
    renderer.DestroyTexture(handle);
    EXPECT_EQ(texture_destructions, 0);
    EXPECT_EQ(sampler_destructions, 0);

    texture.reset();
    sampler.reset();
    EXPECT_EQ(texture_destructions, 1);
    EXPECT_EQ(sampler_destructions, 1);
}

TEST(RendererTextureOwnershipTest, RetiringBeforeFirstFrameInvalidatesHandleAndReleasesOnce) {
    int textures=0,samplers=0;
    Renderer renderer;
    const auto handle=renderer.AdoptTexture(std::make_unique<OwnershipTestTexture>(&textures),
                                           std::make_unique<OwnershipTestSampler>(&samplers));
    ASSERT_NE(handle,INVALID_TEXTURE);
    renderer.RetireTexture(handle);
    TextureBindingInfo binding;
    EXPECT_FALSE(renderer.GetTextureBinding(handle,&binding));
    renderer.RetireTexture(handle);
    EXPECT_EQ(textures,1);
    EXPECT_EQ(samplers,1);
}

TEST(RendererHandleTest, ReusedTextureSlotRejectsStaleGeneration) {
    int texture_destructions = 0;
    int sampler_destructions = 0;
    Renderer renderer;

    const TextureHandle stale = renderer.AdoptTexture(
        std::make_unique<OwnershipTestTexture>(&texture_destructions),
        std::make_unique<OwnershipTestSampler>(&sampler_destructions));
    ASSERT_TRUE(stale.IsValid());
    renderer.DestroyTexture(stale);

    const TextureHandle current = renderer.AdoptTexture(
        std::make_unique<OwnershipTestTexture>(&texture_destructions),
        std::make_unique<OwnershipTestSampler>(&sampler_destructions));
    ASSERT_TRUE(current.IsValid());
    EXPECT_EQ(current.index, stale.index);
    EXPECT_NE(current.generation, stale.generation);

    TextureBindingInfo binding;
    EXPECT_FALSE(renderer.GetTextureBinding(stale, &binding));
    ASSERT_TRUE(renderer.GetTextureBinding(current, &binding));

    renderer.DestroyTexture(stale);
    EXPECT_TRUE(renderer.GetTextureBinding(current, &binding));
    EXPECT_EQ(texture_destructions, 1);
    EXPECT_EQ(sampler_destructions, 1);

    renderer.DestroyTexture(current);
    EXPECT_EQ(texture_destructions, 2);
    EXPECT_EQ(sampler_destructions, 2);
}

TEST(RendererOptimizationPolicyTest, AutomaticInstancingCanBeDisabled) {
    Renderer renderer;

    EXPECT_TRUE(renderer.IsAutomaticInstancingEnabled());
    renderer.SetAutomaticInstancingEnabled(false);
    EXPECT_FALSE(renderer.IsAutomaticInstancingEnabled());
    renderer.SetAutomaticInstancingEnabled(true);
    EXPECT_TRUE(renderer.IsAutomaticInstancingEnabled());
}

TEST(RendererOptimizationPolicyTest,
     AutomaticInstanceBatchOffsetsRespectStorageBufferAlignment) {
    constexpr size_t instance_size = 80;

    EXPECT_EQ(render_detail::StorageBufferElementAlignment(instance_size, 1),
              1u);
    EXPECT_EQ(render_detail::StorageBufferElementAlignment(instance_size, 64),
              4u);
    EXPECT_EQ(render_detail::AlignStorageBufferElementIndex(
                  3, instance_size, 64),
              4u);
    EXPECT_EQ(render_detail::AlignStorageBufferElementIndex(
                  4, instance_size, 64),
              4u);
    EXPECT_EQ((4u * instance_size) % 64u, 0u);
}

TEST(RendererOptimizationPolicyTest, DepthPassCullingIsExplicitlyOptIn) {
    DepthRenderPassDesc desc;

    EXPECT_FALSE(desc.frustum_culling);
    EXPECT_EQ(desc.culling_view_projection, Mat4(1.0f));
}

TEST(RendererTransientPoolTest, ExposesDefaultPolicyAndEmptyTelemetry) {
    Renderer renderer;

    const RenderGraphTransientPoolPolicy policy =
        renderer.GetRenderGraphTransientPoolPolicy();
    EXPECT_EQ(policy.texture_budget_bytes, size_t{64} * 1024 * 1024);
    EXPECT_EQ(policy.buffer_budget_bytes, size_t{16} * 1024 * 1024);
    EXPECT_EQ(policy.max_idle_releases, 120u);
    EXPECT_FALSE(policy.enable_oversized_texture_reuse);
    EXPECT_EQ(policy.max_texture_reuse_waste_pixels, 0u);
    EXPECT_EQ(policy.max_buffer_reuse_waste_bytes,
              size_t{1} * 1024 * 1024);

    const RenderGraphTransientPoolTelemetry telemetry =
        renderer.GetRenderGraphTransientPoolTelemetry();
    EXPECT_EQ(telemetry.policy.texture_budget_bytes,
              policy.texture_budget_bytes);
    EXPECT_EQ(telemetry.policy.buffer_budget_bytes,
              policy.buffer_budget_bytes);
    EXPECT_EQ(telemetry.policy.max_idle_releases,
              policy.max_idle_releases);
    EXPECT_EQ(telemetry.free_texture_count, 0u);
    EXPECT_EQ(telemetry.free_texture_bytes, 0u);
    EXPECT_EQ(telemetry.free_buffer_count, 0u);
    EXPECT_EQ(telemetry.free_buffer_bytes, 0u);
    EXPECT_EQ(telemetry.in_flight_texture_count, 0u);
    EXPECT_EQ(telemetry.in_flight_texture_bytes, 0u);
    EXPECT_EQ(telemetry.in_flight_buffer_count, 0u);
    EXPECT_EQ(telemetry.in_flight_buffer_bytes, 0u);
    EXPECT_EQ(telemetry.texture_allocations, 0u);
    EXPECT_EQ(telemetry.texture_reuses, 0u);
    EXPECT_EQ(telemetry.texture_oversized_reuses, 0u);
    EXPECT_EQ(telemetry.texture_sampled_oversized_reuse_rejections, 0u);
    EXPECT_EQ(telemetry.texture_evictions, 0u);
    EXPECT_EQ(telemetry.buffer_allocations, 0u);
    EXPECT_EQ(telemetry.buffer_reuses, 0u);
    EXPECT_EQ(telemetry.buffer_oversized_reuses, 0u);
    EXPECT_EQ(telemetry.buffer_evictions, 0u);
}

TEST(RendererTransientPoolTest, SetPolicyRoundTripsThroughTelemetry) {
    Renderer renderer;

    RenderGraphTransientPoolPolicy policy;
    policy.texture_budget_bytes = 4 * 1024 * 1024;
    policy.buffer_budget_bytes = 512 * 1024;
    policy.max_idle_releases = 3;
    policy.enable_oversized_texture_reuse = true;
    policy.max_texture_reuse_waste_pixels = 128 * 128;
    policy.max_buffer_reuse_waste_bytes = 64 * 1024;
    renderer.SetRenderGraphTransientPoolPolicy(policy);

    const RenderGraphTransientPoolPolicy observed_policy =
        renderer.GetRenderGraphTransientPoolPolicy();
    EXPECT_EQ(observed_policy.texture_budget_bytes,
              policy.texture_budget_bytes);
    EXPECT_EQ(observed_policy.buffer_budget_bytes,
              policy.buffer_budget_bytes);
    EXPECT_EQ(observed_policy.max_idle_releases,
              policy.max_idle_releases);
    EXPECT_EQ(observed_policy.enable_oversized_texture_reuse,
              policy.enable_oversized_texture_reuse);
    EXPECT_EQ(observed_policy.max_texture_reuse_waste_pixels,
              policy.max_texture_reuse_waste_pixels);
    EXPECT_EQ(observed_policy.max_buffer_reuse_waste_bytes,
              policy.max_buffer_reuse_waste_bytes);

    const RenderGraphTransientPoolTelemetry telemetry =
        renderer.GetRenderGraphTransientPoolTelemetry();
    EXPECT_EQ(telemetry.policy.texture_budget_bytes,
              policy.texture_budget_bytes);
    EXPECT_EQ(telemetry.policy.buffer_budget_bytes,
              policy.buffer_budget_bytes);
    EXPECT_EQ(telemetry.policy.max_idle_releases,
              policy.max_idle_releases);
    EXPECT_EQ(telemetry.policy.enable_oversized_texture_reuse,
              policy.enable_oversized_texture_reuse);
    EXPECT_EQ(telemetry.policy.max_texture_reuse_waste_pixels,
              policy.max_texture_reuse_waste_pixels);
    EXPECT_EQ(telemetry.policy.max_buffer_reuse_waste_bytes,
              policy.max_buffer_reuse_waste_bytes);
}

TEST(RendererTransientPoolTest, AllowsZeroBudgetsForImmediateFreePoolPruning) {
    Renderer renderer;

    RenderGraphTransientPoolPolicy policy;
    policy.texture_budget_bytes = 0;
    policy.buffer_budget_bytes = 0;
    policy.max_idle_releases = 0;
    policy.enable_oversized_texture_reuse = false;
    policy.max_texture_reuse_waste_pixels = 0;
    policy.max_buffer_reuse_waste_bytes = 0;
    renderer.SetRenderGraphTransientPoolPolicy(policy);

    const RenderGraphTransientPoolTelemetry telemetry =
        renderer.GetRenderGraphTransientPoolTelemetry();
    EXPECT_EQ(telemetry.policy.texture_budget_bytes, 0u);
    EXPECT_EQ(telemetry.policy.buffer_budget_bytes, 0u);
    EXPECT_EQ(telemetry.policy.max_idle_releases, 0u);
    EXPECT_FALSE(telemetry.policy.enable_oversized_texture_reuse);
    EXPECT_EQ(telemetry.policy.max_texture_reuse_waste_pixels, 0u);
    EXPECT_EQ(telemetry.policy.max_buffer_reuse_waste_bytes, 0u);
}

TEST(RendererTransientPoolTest, TextureReuseDefaultsToExactDescriptor) {
    RenderTextureDesc cached;
    cached.width = 256;
    cached.height = 128;
    cached.format = RHIFormat::R8G8B8A8_UNORM;
    cached.sampled = true;
    cached.filter = RHISamplerFilter::Linear;

    RenderTextureDesc requested = cached;
    EXPECT_TRUE(
        render_detail::CanReuseTransientTexture(cached, requested));

    requested.width = 128;
    EXPECT_FALSE(
        render_detail::CanReuseTransientTexture(cached, requested));

    requested = cached;
    requested.sampled = false;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(cached, requested),
        render_detail::TransientTextureReuseDecision::RejectViewMismatch);
    EXPECT_FALSE(
        render_detail::CanReuseTransientTexture(cached, requested));
}

TEST(RendererTransientPoolTest, TextureReuseCanAllowBoundedOversizedAllocation) {
    RenderGraphTransientPoolPolicy policy;
    policy.enable_oversized_texture_reuse = true;
    policy.max_texture_reuse_waste_pixels = 256 * 128;

    RenderTextureDesc cached;
    cached.width = 256;
    cached.height = 256;
    cached.format = RHIFormat::R8G8B8A8_UNORM;
    cached.sampled = false;
    cached.filter = RHISamplerFilter::Linear;

    RenderTextureDesc requested = cached;
    bool oversized = true;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::ReuseExact);
    EXPECT_TRUE(render_detail::CanReuseTransientTexture(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);

    requested.width = 128;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::ReuseOversized);
    EXPECT_TRUE(render_detail::CanReuseTransientTexture(
        cached, requested, policy, &oversized));
    EXPECT_TRUE(oversized);

    requested.width = 64;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::RejectWasteTooLarge);
    EXPECT_FALSE(render_detail::CanReuseTransientTexture(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);

    requested = cached;
    requested.format = RHIFormat::R8G8B8A8_SRGB;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::RejectViewMismatch);
    EXPECT_FALSE(render_detail::CanReuseTransientTexture(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);
}

TEST(RendererTransientPoolTest, TextureOversizedReuseRejectsSampledSubrects) {
    RenderGraphTransientPoolPolicy policy;
    policy.enable_oversized_texture_reuse = true;
    policy.max_texture_reuse_waste_pixels = 256 * 256;

    RenderTextureDesc cached;
    cached.width = 256;
    cached.height = 256;
    cached.format = RHIFormat::R8G8B8A8_UNORM;
    cached.sampled = true;
    cached.filter = RHISamplerFilter::Linear;

    RenderTextureDesc requested = cached;
    bool oversized = true;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::ReuseExact);
    EXPECT_TRUE(render_detail::CanReuseTransientTexture(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);

    requested.width = 128;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::
            RejectSampledOversizedRequiresView);
    EXPECT_FALSE(render_detail::CanReuseTransientTexture(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);
}

TEST(RendererTransientPoolTest,
     TextureOversizedReuseReportsDisabledAndTooSmallReasons) {
    RenderTextureDesc cached;
    cached.width = 128;
    cached.height = 128;
    cached.format = RHIFormat::R8G8B8A8_UNORM;
    cached.sampled = false;

    RenderTextureDesc requested = cached;
    requested.width = 64;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(cached, requested),
        render_detail::TransientTextureReuseDecision::
            RejectOversizedReuseDisabled);

    RenderGraphTransientPoolPolicy policy;
    policy.enable_oversized_texture_reuse = true;
    policy.max_texture_reuse_waste_pixels = 128 * 128;
    requested.width = 256;
    EXPECT_EQ(
        render_detail::EvaluateTransientTextureReuse(
            cached, requested, policy),
        render_detail::TransientTextureReuseDecision::RejectTooSmall);
}

TEST(RendererTransientPoolTest, ResolvesRenderTextureLogicalExtent) {
    RenderTextureDesc desc;
    desc.width = 128;
    desc.height = 64;

    uint32_t width = 0;
    uint32_t height = 0;
    EXPECT_TRUE(render_detail::ResolveTextureLogicalExtent(
        true, desc, 256, 128, &width, &height));
    EXPECT_EQ(width, 128u);
    EXPECT_EQ(height, 64u);

    width = 0;
    height = 0;
    EXPECT_TRUE(render_detail::ResolveTextureLogicalExtent(
        false, {}, 512, 256, &width, &height));
    EXPECT_EQ(width, 512u);
    EXPECT_EQ(height, 256u);

    width = 99;
    height = 77;
    desc.width = 257;
    EXPECT_FALSE(render_detail::ResolveTextureLogicalExtent(
        true, desc, 256, 128, &width, &height));
    EXPECT_EQ(width, 99u);
    EXPECT_EQ(height, 77u);

    desc.width = 0;
    desc.height = 64;
    EXPECT_FALSE(render_detail::ResolveTextureLogicalExtent(
        true, desc, 256, 128, &width, &height));
}

TEST(RendererTransientPoolTest, ResolvesTextureSamplingRegion) {
    RenderTextureDesc desc;
    desc.width = 128;
    desc.height = 64;

    TextureSamplingRegion region;
    EXPECT_TRUE(render_detail::ResolveTextureSamplingRegion(
        true, desc, 256, 128, &region));
    EXPECT_EQ(region.x, 0u);
    EXPECT_EQ(region.y, 0u);
    EXPECT_EQ(region.width, 128u);
    EXPECT_EQ(region.height, 64u);
    EXPECT_EQ(region.physical_width, 256u);
    EXPECT_EQ(region.physical_height, 128u);
    EXPECT_FLOAT_EQ(region.u_offset, 0.0f);
    EXPECT_FLOAT_EQ(region.v_offset, 0.0f);
    EXPECT_FLOAT_EQ(region.u_scale, 0.5f);
    EXPECT_FLOAT_EQ(region.v_scale, 0.5f);
    EXPECT_TRUE(region.subrect);

    region = {};
    EXPECT_TRUE(render_detail::ResolveTextureSamplingRegion(
        false, {}, 512, 256, &region));
    EXPECT_EQ(region.width, 512u);
    EXPECT_EQ(region.height, 256u);
    EXPECT_EQ(region.physical_width, 512u);
    EXPECT_EQ(region.physical_height, 256u);
    EXPECT_FLOAT_EQ(region.u_scale, 1.0f);
    EXPECT_FLOAT_EQ(region.v_scale, 1.0f);
    EXPECT_FALSE(region.subrect);

    EXPECT_FALSE(render_detail::ResolveTextureSamplingRegion(
        true, desc, 0, 128, &region));
    desc.width = 300;
    EXPECT_FALSE(render_detail::ResolveTextureSamplingRegion(
        true, desc, 256, 128, &region));
}

TEST(RendererTransientPoolTest, BuildsTextureSamplingUvTransform) {
    TextureSamplingRegion region;
    region.u_offset = 0.125f;
    region.v_offset = 0.25f;
    region.u_scale = 0.5f;
    region.v_scale = 0.75f;

    const Vec4 transform =
        render_detail::TextureSamplingRegionToUvTransform(region);
    EXPECT_FLOAT_EQ(transform.x, 0.125f);
    EXPECT_FLOAT_EQ(transform.y, 0.25f);
    EXPECT_FLOAT_EQ(transform.z, 0.5f);
    EXPECT_FLOAT_EQ(transform.w, 0.75f);

    const Vec4 identity =
        render_detail::IdentityTextureSamplingUvTransform();
    EXPECT_FLOAT_EQ(identity.x, 0.0f);
    EXPECT_FLOAT_EQ(identity.y, 0.0f);
    EXPECT_FLOAT_EQ(identity.z, 1.0f);
    EXPECT_FLOAT_EQ(identity.w, 1.0f);

    EXPECT_EQ(
        render_detail::TextureSamplingUvTransformParameterName("gTexture"),
        "gTextureUvTransform");
    EXPECT_EQ(
        render_detail::TextureSamplingUvTransformParameterName("gSource"),
        "gSourceUvTransform");
    EXPECT_EQ(
        render_detail::TextureSamplingUvTransformParameterName("gBloom"),
        "gBloomUvTransform");
}

TEST(RendererTransientPoolTest, BufferReuseAllowsBoundedOversizedAllocation) {
    RenderGraphTransientPoolPolicy policy;
    policy.max_buffer_reuse_waste_bytes = 256;

    RenderGraphBufferDesc cached;
    cached.size = 1024;
    cached.usage = RHIBufferUsage::Storage;

    RenderGraphBufferDesc requested = cached;
    bool oversized = true;
    EXPECT_TRUE(render_detail::CanReuseTransientBuffer(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);

    requested.size = 800;
    EXPECT_TRUE(render_detail::CanReuseTransientBuffer(
        cached, requested, policy, &oversized));
    EXPECT_TRUE(oversized);

    requested.size = 512;
    EXPECT_FALSE(render_detail::CanReuseTransientBuffer(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);

    requested.size = 800;
    requested.usage = RHIBufferUsage::Uniform;
    EXPECT_FALSE(render_detail::CanReuseTransientBuffer(
        cached, requested, policy, &oversized));
    EXPECT_FALSE(oversized);
}

}  // namespace
}  // namespace leisure
