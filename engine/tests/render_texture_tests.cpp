#include <leisure/render/render_texture.h>
#include <leisure/rhi/rhi_command_buffer.h>
#include <leisure/rhi/rhi_device.h>

#include <gtest/gtest.h>

#include <unordered_map>

namespace leisure {
namespace {

class FakeRHIDevice final : public IRHIDevice {
public:
    bool Initialize() override { return true; }
    RHIBackend GetBackend() const override { return RHIBackend::Vulkan; }
    void WaitIdle() override {}
    std::string GetDeviceName() const override { return "Fake RHI Device"; }
    uint32_t GetGraphicsQueueFamilyIndex() const override { return 0; }
    bool SupportsTextureFormat(RHITextureFormat format) const override {
        return HasTextureFormatFeatures(
            GetTextureFormatFeatures(format),
            TextureFormatFeature(RHITextureFormatFeature::Sampled));
    }
    RHITextureFormatFeatureFlags
    GetTextureFormatFeatures(RHITextureFormat format) const override {
        auto iter = format_features_.find(format);
        return iter != format_features_.end() ? iter->second : 0u;
    }
    RHIBackendCapabilities GetCapabilities() const override { return {}; }
    std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer() override {
        return nullptr;
    }
    std::unique_ptr<IRenderer> CreateRenderer() override { return nullptr; }

    void SetTextureFormatFeatures(RHITextureFormat format,
                                  RHITextureFormatFeatureFlags features) {
        format_features_[format] = features;
    }

private:
    std::unordered_map<RHITextureFormat, RHITextureFormatFeatureFlags>
        format_features_;
};

constexpr RHITextureFormatFeatureFlags kSampledColorTarget =
    TextureFormatFeature(RHITextureFormatFeature::Sampled) |
    TextureFormatFeature(RHITextureFormatFeature::ColorAttachment) |
    TextureFormatFeature(RHITextureFormatFeature::LinearFiltering);

TEST(RenderTextureFormatChoiceTest, ChoosesRequestedSampledColorFormat) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(RHITextureFormat::R16G16B16A16_SFLOAT,
                                    kSampledColorTarget);

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_TRUE(choice.supported);
    EXPECT_EQ(choice.requested_format, RHITextureFormat::R16G16B16A16_SFLOAT);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R16G16B16A16_SFLOAT);
    EXPECT_TRUE(choice.sampled);
}

TEST(RenderTextureFormatChoiceTest, FallsBackFromHdrToUnormColorTarget) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled));
    device.SetTextureFormatFeatures(RHITextureFormat::R8G8B8A8_UNORM,
                                    kSampledColorTarget);

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_TRUE(choice.supported);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R8G8B8A8_UNORM);
}

TEST(RenderTextureFormatChoiceTest, RequiresSampledFeatureWhenSampled) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::ColorAttachment));

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
    desc.sampled = true;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_FALSE(choice.supported);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R16G16B16A16_SFLOAT);
}

TEST(RenderTextureFormatChoiceTest, AllowsUnsampledColorAttachmentOnly) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::ColorAttachment));

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
    desc.sampled = false;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_TRUE(choice.supported);
    EXPECT_FALSE(choice.sampled);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R16G16B16A16_SFLOAT);
}

TEST(RenderTextureFormatChoiceTest, RequiresLinearFilteringForLinearSampling) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::ColorAttachment));
    device.SetTextureFormatFeatures(
        RHITextureFormat::R8G8B8A8_UNORM,
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::ColorAttachment));

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
    desc.filter = RHISamplerFilter::Linear;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_FALSE(choice.supported);
}

TEST(RenderTextureFormatChoiceTest, NearestSamplingDoesNotRequireLinearFilter) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::R16G16B16A16_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::ColorAttachment));

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::R16G16B16A16_SFLOAT;
    desc.filter = RHISamplerFilter::Nearest;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_TRUE(choice.supported);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::R16G16B16A16_SFLOAT);
}

TEST(RenderTextureFormatChoiceTest, ChoosesSupportedDepthAttachment) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::D32_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::DepthAttachment));

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::D32_SFLOAT;
    desc.filter = RHISamplerFilter::Nearest;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_TRUE(choice.supported);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::D32_SFLOAT);
}

TEST(RenderTextureFormatChoiceTest, FailsUnsupportedDepthAttachment) {
    FakeRHIDevice device;
    device.SetTextureFormatFeatures(
        RHITextureFormat::D32_SFLOAT,
        TextureFormatFeature(RHITextureFormatFeature::Sampled));

    RenderTextureDesc desc;
    desc.format = RHITextureFormat::D32_SFLOAT;
    desc.filter = RHISamplerFilter::Nearest;

    const RenderTextureFormatChoice choice =
        ChooseRenderTextureFormat(&device, desc);

    EXPECT_FALSE(choice.supported);
    EXPECT_EQ(choice.selected_format, RHITextureFormat::D32_SFLOAT);
}

TEST(RenderTextureFormatChoiceTest, MapsTextureFormatsToPipelineFormats) {
    EXPECT_EQ(
        ToPipelineAttachmentFormat(RHITextureFormat::R16G16B16A16_SFLOAT),
        RHIFormat::R16G16B16A16_SFLOAT);
    EXPECT_EQ(
        ToPipelineAttachmentFormat(RHITextureFormat::R8G8B8A8_SRGB),
        RHIFormat::R8G8B8A8_SRGB);
    EXPECT_EQ(
        ToPipelineAttachmentFormat(RHITextureFormat::B8G8R8A8_SRGB),
        RHIFormat::B8G8R8A8_SRGB);
    EXPECT_EQ(ToPipelineAttachmentFormat(RHITextureFormat::D32_SFLOAT),
              RHIFormat::D32_SFLOAT);
}

} // namespace
} // namespace leisure
