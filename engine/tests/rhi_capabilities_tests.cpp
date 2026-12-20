#include <leisure/core/engine.h>
#include <leisure/render/renderer.h>
#include <leisure/rhi/rhi_command_buffer.h>
#include <leisure/rhi/rhi_device.h>
#include <leisure/rhi/rhi_factory.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <unordered_map>

namespace leisure {
namespace {

TEST(RHIBackendSelectionTest, ConfigDefaultsToPlatformBackend) {
    const EngineConfig engine_config;
    const RHIDeviceConfig device_config;

    EXPECT_EQ(engine_config.graphics_backend,
              GetPlatformDefaultRHIBackend());
    EXPECT_EQ(device_config.backend, GetPlatformDefaultRHIBackend());
#if defined(NDEBUG)
    EXPECT_FALSE(engine_config.enable_graphics_debug_validation);
#else
    EXPECT_TRUE(engine_config.enable_graphics_debug_validation);
#endif
}

TEST(RHIBackendSelectionTest, PrefersHighPerformanceWithoutPinningAnAdapter) {
    const EngineConfig engine_config;
    const RHIDeviceConfig device_config;
    EXPECT_EQ(engine_config.graphics_adapter_preference,
              RHIAdapterPreference::HighPerformance);
    EXPECT_EQ(device_config.adapter_preference,
              RHIAdapterPreference::HighPerformance);
    EXPECT_FALSE(engine_config.graphics_adapter_index.has_value());
    EXPECT_FALSE(device_config.adapter_index.has_value());
}

TEST(RHIBackendSelectionTest, BuildIncludesEveryPlatformBackend) {
#if defined(__EMSCRIPTEN__)
    EXPECT_TRUE(IsRHIBackendSupported(RHIBackend::WebGPU));
    EXPECT_EQ(GetPlatformDefaultRHIBackend(), RHIBackend::WebGPU);
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::D3D12));
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::Vulkan));
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::Metal));
#elif defined(_WIN32)
    EXPECT_TRUE(IsRHIBackendSupported(RHIBackend::D3D12));
    EXPECT_TRUE(IsRHIBackendSupported(RHIBackend::Vulkan));
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::Metal));
#elif defined(__APPLE__)
    EXPECT_TRUE(IsRHIBackendSupported(RHIBackend::Metal));
    EXPECT_TRUE(IsRHIBackendSupported(RHIBackend::Vulkan));
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::D3D12));
#else
    EXPECT_TRUE(IsRHIBackendSupported(RHIBackend::Vulkan));
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::Metal));
    EXPECT_FALSE(IsRHIBackendSupported(RHIBackend::D3D12));
#endif
}

TEST(RHIBackendSelectionTest, RegistryAndShaderTargetsAreConsistent) {
    const auto backends = GetSupportedRHIBackends();
    EXPECT_FALSE(backends.empty());
    for (auto backend : {RHIBackend::Vulkan, RHIBackend::Metal, RHIBackend::D3D12,
                         RHIBackend::WebGPU}) {
        const bool supported = IsRHIBackendSupported(backend);
        EXPECT_EQ(std::count(backends.begin(), backends.end(), backend),
                  supported ? 1 : 0);
        EXPECT_EQ(GetRHIBackendSupportError(backend).empty(), supported);
        EXPECT_NE(RHIShaderTargetForBackend(backend), RHIShaderTarget::Unknown);
    }
    EXPECT_STREQ(GetRHIBackendName(RHIBackend::WebGPU), "WebGPU");
    EXPECT_EQ(RHIShaderTargetForBackend(RHIBackend::WebGPU), RHIShaderTarget::WGSL);
}

class FakeRHIDevice final : public IRHIDevice {
public:
    explicit FakeRHIDevice(RHIBackendCapabilities capabilities)
        : capabilities_(capabilities) {}

    bool Initialize() override { return true; }
    RHIBackend GetBackend() const noexcept override {
      return RHIBackend::Vulkan;
    }
    void WaitIdle() override {}
    std::string GetDeviceName() const override { return "Fake RHI Device"; }
    IRHICommandQueue* GetQueue(RHIQueueType) const override { return nullptr; }
    std::unique_ptr<IRHITimelineFence>
    CreateTimelineFence(uint64_t) override { return nullptr; }
    bool SupportsTextureFormat(RHIFormat format) const override {
        return HasTextureFormatFeatures(
            GetTextureFormatFeatures(format),
            TextureFormatFeature(RHITextureFormatFeature::Sampled));
    }
    RHITextureFormatFeatureFlags GetTextureFormatFeatures(
        RHIFormat format) const override {
        auto iter = format_features_.find(format);
        return iter != format_features_.end() ? iter->second : 0u;
    }
    RHIBackendCapabilities GetCapabilities() const override {
        return capabilities_;
    }
    std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
        const RHICommandBufferDesc&) override {
        return nullptr;
    }
    void SetTextureFormatFeatures(
        RHIFormat format,
        RHITextureFormatFeatureFlags features) {
        format_features_[format] = features;
    }

private:
    RHIBackendCapabilities capabilities_{};
    std::unordered_map<RHIFormat, RHITextureFormatFeatureFlags>
        format_features_;
};

TEST(RHIBackendCapabilitiesTest, DefaultsAreConservative) {
    const RHIBackendCapabilities capabilities{};

    EXPECT_FALSE(capabilities.supports_compute);
    EXPECT_FALSE(capabilities.supports_wireframe);
    EXPECT_FALSE(capabilities.supports_buffer_readback);
    EXPECT_FALSE(capabilities.supports_texture_readback);
    EXPECT_FALSE(capabilities.supports_depth_sampling);
    EXPECT_FALSE(capabilities.supports_mrt);
    EXPECT_FALSE(capabilities.supports_timestamp_queries);
    EXPECT_FALSE(capabilities.supports_secondary_command_buffers);
    EXPECT_FALSE(capabilities.supports_descriptor_indexing);
    EXPECT_FALSE(capabilities.supports_bindless_resources);
    EXPECT_FALSE(capabilities.supports_swapchain_capture);
    EXPECT_FALSE(capabilities.supports_compressed_texture_family_bc);
    EXPECT_FALSE(capabilities.supports_compressed_texture_family_etc2);
    EXPECT_FALSE(capabilities.supports_compressed_texture_family_astc);
    EXPECT_EQ(capabilities.max_color_attachments, 1u);
    EXPECT_EQ(capabilities.max_texture_dimension_2d, 0u);
    EXPECT_EQ(capabilities.max_storage_buffer_range, 0u);
    EXPECT_EQ(capabilities.min_storage_buffer_offset_alignment, 1u);
}

TEST(RHITimestampQueryPoolTest, DefaultDeviceImplementationReturnsNull) {
    RHIBackendCapabilities capabilities{};
    capabilities.supports_timestamp_queries = true;
    FakeRHIDevice device(capabilities);

    EXPECT_EQ(device.CreateTimestampQueryPool(2), nullptr);
}

TEST(RHIBackendCapabilitiesTest, DeviceExposesBackendReportedCapabilities) {
    RHIBackendCapabilities expected{};
    expected.supports_compute = true;
    expected.supports_depth_sampling = true;
    expected.supports_mrt = true;
    expected.supports_secondary_command_buffers = true;
    expected.supports_descriptor_indexing = true;
    expected.supports_bindless_resources = true;
    expected.supports_swapchain_capture = true;
    expected.supports_compressed_texture_family_bc = true;
    expected.max_color_attachments = 8;
    expected.max_texture_dimension_2d = 16384;
    expected.max_storage_buffer_range = 256ull * 1024ull * 1024ull;
    expected.min_storage_buffer_offset_alignment = 256;

    FakeRHIDevice device(expected);
    const RHIBackendCapabilities actual = device.GetCapabilities();

    EXPECT_TRUE(actual.supports_compute);
    EXPECT_TRUE(actual.supports_depth_sampling);
    EXPECT_TRUE(actual.supports_mrt);
    EXPECT_TRUE(actual.supports_secondary_command_buffers);
    EXPECT_TRUE(actual.supports_descriptor_indexing);
    EXPECT_TRUE(actual.supports_bindless_resources);
    EXPECT_TRUE(actual.supports_swapchain_capture);
    EXPECT_TRUE(actual.supports_compressed_texture_family_bc);
    EXPECT_EQ(actual.max_color_attachments, expected.max_color_attachments);
    EXPECT_EQ(actual.max_texture_dimension_2d,
              expected.max_texture_dimension_2d);
    EXPECT_EQ(actual.max_storage_buffer_range,
              expected.max_storage_buffer_range);
    EXPECT_EQ(actual.min_storage_buffer_offset_alignment,
              expected.min_storage_buffer_offset_alignment);
}

TEST(RHITextureFormatFeaturesTest, HelpersCheckRequiredFeatureSets) {
    const RHITextureFormatFeatureFlags sampled =
        TextureFormatFeature(RHITextureFormatFeature::Sampled);
    const RHITextureFormatFeatureFlags renderable =
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
        TextureFormatFeature(RHITextureFormatFeature::ColorAttachment);

    EXPECT_TRUE(HasTextureFormatFeatures(renderable, sampled));
    EXPECT_TRUE(HasTextureFormatFeatures(renderable, renderable));
    EXPECT_FALSE(HasTextureFormatFeatures(sampled, renderable));
}

TEST(RHITextureFormatFeaturesTest, FormatsAndFeaturesHaveStableNames) {
    EXPECT_STREQ(RHIFormatName(RHIFormat::R8G8B8A8_SRGB),
                 "R8G8B8A8_SRGB");
    EXPECT_STREQ(
        RHIFormatName(RHIFormat::BC7_UNORM_BLOCK),
        "BC7_UNORM_BLOCK");
    EXPECT_STREQ(
        RHITextureFormatFeatureName(RHITextureFormatFeature::TransferDst),
        "TransferDst");

    EXPECT_EQ(RHITextureFormatFeatureFlagsToString(0u), "None");
    EXPECT_EQ(
        RHITextureFormatFeatureFlagsToString(
            TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::TransferDst)),
        "Sampled|TransferDst");
}

TEST(RHITextureFormatFeaturesTest, ChoosesFirstCandidateWithRequiredFeatures) {
    RHIBackendCapabilities capabilities{};
    FakeRHIDevice device(capabilities);
    device.SetTextureFormatFeatures(
        RHIFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled));
    device.SetTextureFormatFeatures(
        RHIFormat::R8G8B8A8_UNORM,
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::ColorAttachment));

    const RHIFormat selected = ChooseSupportedTextureFormat(
        device,
        {RHIFormat::R16G16B16A16_SFLOAT,
         RHIFormat::R8G8B8A8_UNORM},
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::ColorAttachment),
        RHIFormat::B8G8R8A8_UNORM);

    EXPECT_EQ(selected, RHIFormat::R8G8B8A8_UNORM);
}

TEST(RHITextureFormatFeaturesTest, ChoosesFallbackWhenNoCandidateMatches) {
    RHIBackendCapabilities capabilities{};
    FakeRHIDevice device(capabilities);
    device.SetTextureFormatFeatures(
        RHIFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled));

    const RHIFormat selected = ChooseSupportedTextureFormat(
        device,
        {RHIFormat::R16G16B16A16_SFLOAT},
        TextureFormatFeature(RHITextureFormatFeature::ColorAttachment),
        RHIFormat::B8G8R8A8_UNORM);

    EXPECT_EQ(selected, RHIFormat::B8G8R8A8_UNORM);
}

}  // namespace
}  // namespace leisure
