#include <leisure/rhi/rhi_factory.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

std::string BackendTestName(
    const ::testing::TestParamInfo<RHIBackend>& info) {
    return GetRHIBackendName(info.param);
}

class RHIBufferReadbackTest : public ::testing::TestWithParam<RHIBackend> {};

TEST_P(RHIBufferReadbackTest, UploadUpdateAndReadbackRoundTrip) {
    RHIDeviceConfig config{};
    config.backend = GetParam();
    config.application_name = "leisure_rhi_buffer_readback_tests";
    config.enable_debug_validation = false;
    config.enable_presentation = false;

    auto device = CreateRHIDevice(config);
    ASSERT_NE(device, nullptr);
    if (!device->Initialize()) {
        GTEST_SKIP() << "Could not initialize "
                     << GetRHIBackendName(config.backend) << " device";
    }

    const RHIBackendCapabilities capabilities = device->GetCapabilities();
    if (!capabilities.supports_buffer_readback) {
        GTEST_SKIP() << GetRHIBackendName(config.backend)
                     << " does not report buffer readback support";
    }

    constexpr std::array<uint8_t, 16> initial = {
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
        0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
    auto buffer = CreateRHIBuffer(device.get(), {
        .size = initial.size(),
        .usage = RHIBufferUsage::Storage,
        .structure_stride = sizeof(uint8_t),
        .memory_class = RHIMemoryClass::CpuToGpu,
        .initial_data = initial.data(),
        .debug_name = "Host-visible readback test buffer",
    });
    ASSERT_NE(buffer, nullptr);
    ASSERT_TRUE(buffer->IsValid());

    std::array<uint8_t, initial.size()> readback{};
    ASSERT_TRUE(buffer->ReadData(readback.data(), readback.size()));
    EXPECT_EQ(readback, initial);

    constexpr std::array<uint8_t, 4> patch = {0xa0, 0xa1, 0xa2, 0xa3};
    ASSERT_TRUE(buffer->UpdateData(patch.data(), patch.size(), 5));

    std::array<uint8_t, initial.size()> expected = initial;
    std::memcpy(expected.data() + 5, patch.data(), patch.size());
    readback.fill(0);
    ASSERT_TRUE(buffer->ReadData(readback.data(), readback.size()));
    EXPECT_EQ(readback, expected);

    std::array<uint8_t, patch.size()> partial{};
    ASSERT_TRUE(buffer->ReadData(partial.data(), partial.size(), 5));
    EXPECT_EQ(partial, patch);

    EXPECT_FALSE(buffer->ReadData(readback.data(), readback.size(), 1));
    EXPECT_FALSE(buffer->ReadData(nullptr, 1));
}

INSTANTIATE_TEST_SUITE_P(
    CompiledBackends, RHIBufferReadbackTest,
    ::testing::ValuesIn(GetSupportedRHIBackends()), BackendTestName);

}  // namespace
}  // namespace leisure
