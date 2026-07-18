#include <leisure/rhi/rhi_factory.h>
#include <leisure/rhi/rhi_command_buffer.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

std::string BackendTestName(
    const ::testing::TestParamInfo<RHIBackend>& info) {
    return GetRHIBackendName(info.param);
}

class RHITextureReadbackTest : public ::testing::TestWithParam<RHIBackend> {};

TEST_P(RHITextureReadbackTest, UploadAndReadbackRoundTrip) {
    RHIDeviceConfig config{};
    config.backend = GetParam();
    config.application_name = "leisure_rhi_texture_readback_tests";
    config.enable_debug_validation = false;
    config.enable_presentation = false;

    auto device = CreateRHIDevice(config);
    ASSERT_NE(device, nullptr);
    if (!device->Initialize()) {
        GTEST_SKIP() << "Could not initialize "
                     << GetRHIBackendName(config.backend) << " device";
    }

    const RHIBackendCapabilities capabilities = device->GetCapabilities();
    if (!capabilities.supports_texture_readback) {
        GTEST_SKIP() << GetRHIBackendName(config.backend)
                     << " does not report texture readback support";
    }

    constexpr uint32_t width = 3;
    constexpr uint32_t height = 2;
    constexpr size_t pixel_size = 4;
    constexpr std::array<uint8_t, width * height * pixel_size> pixels = {
        0x10, 0x11, 0x12, 0xff, 0x20, 0x21, 0x22, 0xff,
        0x30, 0x31, 0x32, 0xff, 0x40, 0x41, 0x42, 0xff,
        0x50, 0x51, 0x52, 0xff, 0x60, 0x61, 0x62, 0xff};

    auto texture = CreateRHITexture(
        device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
        RHITextureUsage::Sampled | RHITextureUsage::TransferSrc,
        pixels.data());
    ASSERT_NE(texture, nullptr);
    ASSERT_TRUE(texture->IsValid());

    std::array<uint8_t, pixels.size()> readback{};
    ASSERT_TRUE(texture->ReadData(readback.data(), readback.size()));
    EXPECT_EQ(readback, pixels);

    constexpr size_t row_bytes = 16;
    std::vector<uint8_t> strided(row_bytes * height, 0xcc);
    ASSERT_TRUE(texture->ReadData(strided.data(), strided.size(), row_bytes));
    for (uint32_t y = 0; y < height; ++y) {
        const size_t source_offset =
            static_cast<size_t>(y) * width * pixel_size;
        const size_t dest_offset = static_cast<size_t>(y) * row_bytes;
        for (size_t index = 0; index < width * pixel_size; ++index) {
            EXPECT_EQ(strided[dest_offset + index],
                      pixels[source_offset + index]);
        }
    }

    std::array<uint8_t, pixels.size() - 1> too_small{};
    EXPECT_FALSE(texture->ReadData(too_small.data(), too_small.size()));
    EXPECT_FALSE(texture->ReadData(nullptr, readback.size()));
}

TEST_P(RHITextureReadbackTest, ReadbackRequiresTransferSrcUsage) {
    RHIDeviceConfig config{};
    config.backend = GetParam();
    config.application_name = "leisure_rhi_texture_readback_tests";
    config.enable_debug_validation = false;
    config.enable_presentation = false;

    auto device = CreateRHIDevice(config);
    ASSERT_NE(device, nullptr);
    if (!device->Initialize()) {
        GTEST_SKIP() << "Could not initialize "
                     << GetRHIBackendName(config.backend) << " device";
    }

    constexpr std::array<uint8_t, 4> pixel = {0x01, 0x02, 0x03, 0xff};
    auto texture = CreateRHITexture(
        device.get(), 1, 1, RHIFormat::R8G8B8A8_UNORM,
        RHITextureUsage::Sampled, pixel.data());
    ASSERT_NE(texture, nullptr);

    std::array<uint8_t, pixel.size()> readback{};
    EXPECT_FALSE(texture->ReadData(readback.data(), readback.size()));
}

TEST_P(RHITextureReadbackTest, RenderTargetClearReadbackRoundTrip) {
    RHIDeviceConfig config{};
    config.backend = GetParam();
    config.application_name = "leisure_rhi_texture_readback_tests";
    config.enable_debug_validation = false;
    config.enable_presentation = false;

    auto device = CreateRHIDevice(config);
    ASSERT_NE(device, nullptr);
    if (!device->Initialize()) {
        GTEST_SKIP() << "Could not initialize "
                     << GetRHIBackendName(config.backend) << " device";
    }

    const RHIBackendCapabilities capabilities = device->GetCapabilities();
    if (!capabilities.supports_texture_readback) {
        GTEST_SKIP() << GetRHIBackendName(config.backend)
                     << " does not report texture readback support";
    }

    constexpr uint32_t width = 4;
    constexpr uint32_t height = 3;
    constexpr size_t pixel_size = 4;
    auto texture = CreateRHITexture(
        device.get(), width, height, RHIFormat::R8G8B8A8_UNORM,
        RHITextureUsage::Sampled | RHITextureUsage::ColorAttachment |
            RHITextureUsage::TransferSrc);
    ASSERT_NE(texture, nullptr);
    ASSERT_TRUE(texture->IsValid());

    auto command_buffer = device->CreateCommandBuffer();
    ASSERT_NE(command_buffer, nullptr);
    constexpr float clear_color[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    ASSERT_TRUE(command_buffer->Begin());
    ASSERT_TRUE(command_buffer->BeginTextureRendering(
        texture.get(), nullptr, width, height, clear_color));
    ASSERT_TRUE(command_buffer->EndTextureRendering(texture.get(), nullptr));
    ASSERT_TRUE(command_buffer->End());

    auto fence = device->CreateTimelineFence(0);
    ASSERT_NE(fence, nullptr);
    auto* queue = device->GetQueue(RHIQueueType::Graphics);
    ASSERT_NE(queue, nullptr);
    ASSERT_TRUE(queue->Submit({
        .command_buffers = {command_buffer.get()},
        .signal_fences = {{fence.get(), 1}},
    }));
    ASSERT_TRUE(fence->Wait(1));

    std::vector<uint8_t> readback(width * height * pixel_size, 0);
    ASSERT_TRUE(texture->ReadData(readback.data(), readback.size()));
    for (size_t offset = 0; offset < readback.size(); offset += pixel_size) {
        EXPECT_EQ(readback[offset + 0], 0xff);
        EXPECT_EQ(readback[offset + 1], 0x00);
        EXPECT_EQ(readback[offset + 2], 0x00);
        EXPECT_EQ(readback[offset + 3], 0xff);
    }
}

INSTANTIATE_TEST_SUITE_P(
    CompiledBackends, RHITextureReadbackTest,
    ::testing::ValuesIn(GetSupportedRHIBackends()), BackendTestName);

}  // namespace
}  // namespace leisure
