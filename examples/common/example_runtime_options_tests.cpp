#include "example_runtime_options.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace leisure::examples {
namespace {

ExampleRuntimeOptions Parse(std::vector<std::string> arguments) {
    std::vector<char*> argv;
    argv.reserve(arguments.size());
    for (std::string& argument : arguments) {
        argv.push_back(argument.data());
    }
    return ParseExampleRuntimeOptions(static_cast<int>(argv.size()),
                                      argv.data());
}

TEST(ExampleRuntimeOptionsTest, ExplicitReportOptsIntoPlatformDiagnostics) {
    EngineConfig config;
    EXPECT_DOUBLE_EQ(config.platform_event_diagnostic_threshold_ms, 0.0);
    ApplyExampleRuntimeOptions(Parse({"example"}), &config);
    EXPECT_DOUBLE_EQ(config.platform_event_diagnostic_threshold_ms, 0.0);
    config.platform_event_diagnostic_threshold_ms = 125.0;
    ApplyExampleRuntimeOptions(Parse({"example"}), &config);
    EXPECT_DOUBLE_EQ(config.platform_event_diagnostic_threshold_ms, 125.0);
    const auto options = Parse({"example", "--perf-report", "platform.json"});
    ASSERT_TRUE(options.valid) << options.error_message;
    ApplyExampleRuntimeOptions(options, &config);
    EXPECT_DOUBLE_EQ(config.platform_event_diagnostic_threshold_ms, 50.0);
    ApplyExampleRuntimeOptions(options, nullptr);
}

TEST(ExampleRuntimeOptionsTest, ParsesGraphicsBackendForms) {
    const ExampleRuntimeOptions d3d12 =
        Parse({"example", "--graphics-backend=d3d12"});
    ASSERT_TRUE(d3d12.valid) << d3d12.error_message;
    EXPECT_TRUE(d3d12.has_graphics_backend);
    EXPECT_EQ(d3d12.graphics_backend, RHIBackend::D3D12);

    const ExampleRuntimeOptions vulkan =
        Parse({"example", "--graphics-backend", "VULKAN"});
    ASSERT_TRUE(vulkan.valid) << vulkan.error_message;
    EXPECT_TRUE(vulkan.has_graphics_backend);
    EXPECT_EQ(vulkan.graphics_backend, RHIBackend::Vulkan);

    const ExampleRuntimeOptions webgpu =
        Parse({"example", "--graphics-backend=WebGPU"});
    ASSERT_TRUE(webgpu.valid) << webgpu.error_message;
    EXPECT_TRUE(webgpu.has_graphics_backend);
    EXPECT_EQ(webgpu.graphics_backend, RHIBackend::WebGPU);
}

TEST(ExampleRuntimeOptionsTest, RejectsInvalidGraphicsBackend) {
    const ExampleRuntimeOptions options =
        Parse({"example", "--graphics-backend=opengl"});
    EXPECT_FALSE(options.valid);
    EXPECT_NE(options.error_message.find("expected vulkan, d3d12, metal, or webgpu"),
              std::string::npos);
}

TEST(ExampleRuntimeOptionsTest, AppliesOnlyExplicitGraphicsBackend) {
    EngineConfig config;
    config.graphics_backend = RHIBackend::Metal;

    ApplyExampleRuntimeOptions(Parse({"example"}), &config);
    EXPECT_EQ(config.graphics_backend, RHIBackend::Metal);

    ApplyExampleRuntimeOptions(
        Parse({"example", "--graphics-backend=vulkan"}), &config);
    EXPECT_EQ(config.graphics_backend, RHIBackend::Vulkan);
}

TEST(ExampleRuntimeOptionsTest, ParsesAndAppliesGpuSelection) {
    const ExampleRuntimeOptions options = Parse(
        {"example", "--gpu-preference=minimum-power", "--gpu-index", "2"});
    ASSERT_TRUE(options.valid) << options.error_message;
    EXPECT_TRUE(options.has_gpu_preference);
    EXPECT_EQ(options.gpu_preference, RHIAdapterPreference::MinimumPower);
    EXPECT_TRUE(options.has_gpu_index);
    EXPECT_EQ(options.gpu_index, 2u);

    EngineConfig config;
    ApplyExampleRuntimeOptions(options, &config);
    EXPECT_EQ(config.graphics_adapter_preference,
              RHIAdapterPreference::MinimumPower);
    ASSERT_TRUE(config.graphics_adapter_index.has_value());
    EXPECT_EQ(*config.graphics_adapter_index, 2u);
}

TEST(ExampleRuntimeOptionsTest, MissingGpuOptionsPreserveApplicationPreference) {
    const auto options = Parse({"example"});
    ASSERT_TRUE(options.valid);
    EXPECT_FALSE(options.has_gpu_preference);
    EngineConfig config;
    ApplyExampleRuntimeOptions(options, &config);
    EXPECT_EQ(config.graphics_adapter_preference,
              RHIAdapterPreference::HighPerformance);
    EXPECT_FALSE(config.graphics_adapter_index.has_value());

    config.graphics_adapter_preference = RHIAdapterPreference::MinimumPower;
    ApplyExampleRuntimeOptions(options, &config);
    EXPECT_EQ(config.graphics_adapter_preference,
              RHIAdapterPreference::MinimumPower);
}

TEST(ExampleRuntimeOptionsTest, ParsesExplicitDefaultGpuPreference) {
    const ExampleRuntimeOptions options =
        Parse({"example", "--gpu-preference=default"});
    ASSERT_TRUE(options.valid) << options.error_message;
    EXPECT_TRUE(options.has_gpu_preference);
    EXPECT_EQ(options.gpu_preference, RHIAdapterPreference::Default);
    EngineConfig config;
    ApplyExampleRuntimeOptions(options, &config);
    EXPECT_EQ(config.graphics_adapter_preference,
              RHIAdapterPreference::Default);
}

TEST(ExampleRuntimeOptionsTest, RejectsInvalidGpuSelection) {
    EXPECT_FALSE(Parse({"example", "--gpu-preference=balanced"}).valid);
    EXPECT_FALSE(Parse({"example", "--gpu-index=-1"}).valid);
}

}  // namespace
}  // namespace leisure::examples
