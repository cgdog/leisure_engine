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
              decltype(&RHIPipelineDesc::color_attachments),
              std::vector<RHIColorAttachmentDesc> RHIPipelineDesc::*>);
static_assert(std::is_same_v<
              decltype(&RHIPipelineDesc::depth_attachment_format),
              RHIFormat RHIPipelineDesc::*>);

TEST(RHIFormatTest, ValuesAreUniqueAndEngineOwned) {
    EXPECT_NE(RHIFormat::R8G8B8A8_UNORM, RHIFormat::R8G8B8A8_SRGB);
    EXPECT_NE(RHIFormat::R8G8B8A8_UNORM, RHIFormat::B8G8R8A8_UNORM);
    EXPECT_NE(RHIFormat::R32G32B32A32_SFLOAT,
              RHIFormat::R32G32B32A32_UINT);
    EXPECT_NE(RHIFormat::D32_SFLOAT, RHIFormat::R32_SFLOAT);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::R32G32B32A32_SFLOAT), 106u);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::R32G32B32A32_UINT), 107u);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::R32G32B32_SFLOAT), 100u);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::R32G32_SFLOAT), 97u);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::R32_SFLOAT), 96u);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::R8G8B8A8_UNORM), 37u);
    EXPECT_NE(static_cast<uint32_t>(RHIFormat::D32_SFLOAT), 126u);
}

#ifdef LEISURE_RHI_FORMAT_TESTS_WITH_VULKAN
TEST(RHITextureFormatTest, VulkanMappingIsExplicit) {
    EXPECT_EQ(ToVulkanFormat(RHIFormat::R8G8B8A8_UNORM),
              VK_FORMAT_R8G8B8A8_UNORM);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::R8G8B8A8_SRGB),
              VK_FORMAT_R8G8B8A8_SRGB);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::B8G8R8A8_UNORM),
              VK_FORMAT_B8G8R8A8_UNORM);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::B8G8R8A8_SRGB),
              VK_FORMAT_B8G8R8A8_SRGB);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::R16G16B16A16_SFLOAT),
              VK_FORMAT_R16G16B16A16_SFLOAT);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::R32_SFLOAT),
              VK_FORMAT_R32_SFLOAT);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::R32G32_SFLOAT),
              VK_FORMAT_R32G32_SFLOAT);
    EXPECT_EQ(ToVulkanFormat(RHIFormat::D32_SFLOAT),
              VK_FORMAT_D32_SFLOAT);

    RHIFormat format = RHIFormat::R8G8B8A8_UNORM;
    EXPECT_TRUE(FromVulkanFormat(VK_FORMAT_B8G8R8A8_SRGB, &format));
    EXPECT_EQ(format, RHIFormat::B8G8R8A8_SRGB);
    EXPECT_TRUE(FromVulkanFormat(VK_FORMAT_BC7_SRGB_BLOCK, &format));
    EXPECT_EQ(format, RHIFormat::BC7_SRGB_BLOCK);
    EXPECT_TRUE(FromVulkanFormat(VK_FORMAT_R32_SFLOAT, &format));
    EXPECT_EQ(format, RHIFormat::R32_SFLOAT);
    EXPECT_TRUE(FromVulkanFormat(VK_FORMAT_R32G32_SFLOAT, &format));
    EXPECT_EQ(format, RHIFormat::R32G32_SFLOAT);
    EXPECT_FALSE(FromVulkanFormat(VK_FORMAT_UNDEFINED, &format));
    EXPECT_FALSE(FromVulkanFormat(VK_FORMAT_R8G8B8_UNORM, nullptr));
}
#endif

}  // namespace
}  // namespace leisure
