#include <leisure/rhi/rhi_constants.h>
#include <leisure/rhi/rhi_pipeline.h>
#include <leisure/rhi/rhi_texture.h>

#ifdef LEISURE_RHI_FORMAT_TESTS_WITH_VULKAN
#include "rhi/backend/vulkan/vulkan_rhi_format.h"
#endif

#include <gtest/gtest.h>

#include <type_traits>

namespace leisure {
namespace {

static_assert(std::is_same_v<decltype(&RHIVertexAttribute::format),
                             RHIFormat RHIVertexAttribute::*>);
static_assert(std::is_same_v<
              decltype(&RHIPipelineDesc::color_attachment_format),
              RHIFormat RHIPipelineDesc::*>);
static_assert(std::is_same_v<
              decltype(&RHIPipelineDesc::depth_attachment_format),
              RHIFormat RHIPipelineDesc::*>);

TEST(RHITextureFormatTest, ValuesAreEngineOwnedNotVulkanValues) {
    EXPECT_EQ(static_cast<uint32_t>(RHITextureFormat::R8G8B8A8_UNORM), 1u);
    EXPECT_EQ(static_cast<uint32_t>(RHITextureFormat::R8G8B8A8_SRGB), 2u);
    EXPECT_EQ(static_cast<uint32_t>(RHITextureFormat::B8G8R8A8_UNORM), 3u);
    EXPECT_EQ(static_cast<uint32_t>(RHITextureFormat::B8G8R8A8_SRGB), 4u);
    EXPECT_EQ(static_cast<uint32_t>(RHITextureFormat::D32_SFLOAT), 29u);

    EXPECT_NE(static_cast<uint32_t>(RHITextureFormat::R8G8B8A8_UNORM), 37u);
    EXPECT_NE(static_cast<uint32_t>(RHITextureFormat::R8G8B8A8_SRGB), 43u);
    EXPECT_NE(static_cast<uint32_t>(RHITextureFormat::B8G8R8A8_UNORM), 44u);
    EXPECT_NE(static_cast<uint32_t>(RHITextureFormat::B8G8R8A8_SRGB), 50u);
    EXPECT_NE(static_cast<uint32_t>(RHITextureFormat::D32_SFLOAT), 126u);
}

TEST(RHIFormatConstantsTest, ValuesAreEngineOwnedNotVulkanValues) {
    EXPECT_EQ(static_cast<uint32_t>(Format::R32G32B32A32_SFLOAT), 1u);
    EXPECT_EQ(static_cast<uint32_t>(Format::R32G32B32A32_UINT), 2u);
    EXPECT_EQ(static_cast<uint32_t>(Format::R32G32B32_SFLOAT), 3u);
    EXPECT_EQ(static_cast<uint32_t>(Format::R32G32_SFLOAT), 4u);
    EXPECT_EQ(static_cast<uint32_t>(Format::R32_SFLOAT), 5u);
    EXPECT_EQ(static_cast<uint32_t>(Format::R8G8B8A8_UNORM), 8u);
    EXPECT_EQ(static_cast<uint32_t>(Format::R16G16B16A16_SFLOAT), 10u);
    EXPECT_EQ(static_cast<uint32_t>(Format::D32_SFLOAT), 11u);

    EXPECT_NE(static_cast<uint32_t>(Format::R32G32B32A32_SFLOAT), 106u);
    EXPECT_NE(static_cast<uint32_t>(Format::R32G32B32A32_UINT), 107u);
    EXPECT_NE(static_cast<uint32_t>(Format::R32G32B32_SFLOAT), 100u);
    EXPECT_NE(static_cast<uint32_t>(Format::R32G32_SFLOAT), 97u);
    EXPECT_NE(static_cast<uint32_t>(Format::R32_SFLOAT), 96u);
    EXPECT_NE(static_cast<uint32_t>(Format::R8G8B8A8_UNORM), 37u);
    EXPECT_NE(static_cast<uint32_t>(Format::D32_SFLOAT), 126u);
}

#ifdef LEISURE_RHI_FORMAT_TESTS_WITH_VULKAN
TEST(RHITextureFormatTest, VulkanMappingIsExplicit) {
    EXPECT_EQ(ToVulkanFormat(RHITextureFormat::R8G8B8A8_UNORM),
              VK_FORMAT_R8G8B8A8_UNORM);
    EXPECT_EQ(ToVulkanFormat(RHITextureFormat::R8G8B8A8_SRGB),
              VK_FORMAT_R8G8B8A8_SRGB);
    EXPECT_EQ(ToVulkanFormat(RHITextureFormat::B8G8R8A8_UNORM),
              VK_FORMAT_B8G8R8A8_UNORM);
    EXPECT_EQ(ToVulkanFormat(RHITextureFormat::B8G8R8A8_SRGB),
              VK_FORMAT_B8G8R8A8_SRGB);
    EXPECT_EQ(ToVulkanFormat(RHITextureFormat::R16G16B16A16_SFLOAT),
              VK_FORMAT_R16G16B16A16_SFLOAT);
    EXPECT_EQ(ToVulkanFormat(RHITextureFormat::D32_SFLOAT),
              VK_FORMAT_D32_SFLOAT);

    RHITextureFormat format = RHITextureFormat::R8G8B8A8_UNORM;
    EXPECT_TRUE(FromVulkanFormat(VK_FORMAT_B8G8R8A8_SRGB, &format));
    EXPECT_EQ(format, RHITextureFormat::B8G8R8A8_SRGB);
    EXPECT_TRUE(FromVulkanFormat(VK_FORMAT_BC7_SRGB_BLOCK, &format));
    EXPECT_EQ(format, RHITextureFormat::BC7_SRGB_BLOCK);
    EXPECT_FALSE(FromVulkanFormat(VK_FORMAT_UNDEFINED, &format));
    EXPECT_FALSE(FromVulkanFormat(VK_FORMAT_R8G8B8_UNORM, nullptr));
}
#endif

}  // namespace
}  // namespace leisure
