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
}

TEST(ExampleRuntimeOptionsTest, RejectsInvalidGraphicsBackend) {
    const ExampleRuntimeOptions options =
        Parse({"example", "--graphics-backend=opengl"});
    EXPECT_FALSE(options.valid);
    EXPECT_NE(options.error_message.find("expected vulkan, d3d12, or metal"),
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

}  // namespace
}  // namespace leisure::examples
