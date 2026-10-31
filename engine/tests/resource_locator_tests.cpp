#include "leisure/core/resource_locator.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace leisure {
namespace {

class ResourceLocatorTests : public ::testing::Test {
protected:
    void SetUp() override {
        root_ = std::filesystem::temp_directory_path() /
                ("leisure_locator_" +
                 std::to_string(reinterpret_cast<uintptr_t>(this)));
        std::filesystem::create_directories(root_ / "textures");
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(root_, error);
    }

    ResourceLocator MakeLocator() const {
        ResourceLocator locator;
        EXPECT_TRUE(locator.Mount(
            {"game", root_, ResourceMountAccess::ReadOnly}));
        return locator;
    }

    std::filesystem::path root_;
};

TEST_F(ResourceLocatorTests, ResolvesExistingLogicalResource) {
    const auto texture = root_ / "textures" / "albedo.png";
    std::ofstream(texture).put('x');
    const ResourceLocator locator = MakeLocator();

    const ResourceLocation result =
        locator.Resolve("game://textures/albedo.png");

    EXPECT_TRUE(result.IsValid());
    EXPECT_TRUE(result.exists);
    EXPECT_EQ(result.scheme, "game");
    EXPECT_EQ(result.relative_path, "textures/albedo.png");
    EXPECT_EQ(result.physical_path,
              std::filesystem::weakly_canonical(texture));
}

TEST_F(ResourceLocatorTests, ResolvesMissingResourceToStableCandidate) {
    const ResourceLocator locator = MakeLocator();

    const ResourceLocation result =
        locator.Resolve("game://textures/missing.png");

    EXPECT_TRUE(result.IsValid());
    EXPECT_FALSE(result.exists);
    EXPECT_EQ(result.physical_path,
              std::filesystem::weakly_canonical(root_) /
                  "textures/missing.png");
}

TEST_F(ResourceLocatorTests, RejectsBareRelativeAndAbsolutePaths) {
    const ResourceLocator locator = MakeLocator();

    EXPECT_EQ(locator.Resolve("textures/albedo.png").error,
              ResourceLocationError::InvalidIdentifier);
    EXPECT_EQ(locator.Resolve((root_ / "asset.png").string()).error,
              ResourceLocationError::InvalidIdentifier);
}

TEST_F(ResourceLocatorTests, RejectsUnknownSchemesAndDuplicateMounts) {
    ResourceLocator locator = MakeLocator();
    std::string error;

    EXPECT_EQ(locator.Resolve("plugin://asset.bin").error,
              ResourceLocationError::UnknownScheme);
    EXPECT_FALSE(locator.Mount(
        {"game", root_ / "other", ResourceMountAccess::ReadOnly}, &error));
    EXPECT_FALSE(error.empty());
}

TEST_F(ResourceLocatorTests, AtomicallyReplacesNamedMount) {
    ResourceLocator locator = MakeLocator();
    const std::filesystem::path replacement = root_ / "replacement";
    std::filesystem::create_directories(replacement);

    ASSERT_TRUE(locator.SetMount(
        {"game", replacement, ResourceMountAccess::ReadWrite}));

    const ResourceMount* mount = locator.FindMount("game");
    ASSERT_NE(mount, nullptr);
    EXPECT_EQ(mount->root, std::filesystem::weakly_canonical(replacement));
    EXPECT_EQ(mount->access, ResourceMountAccess::ReadWrite);

    std::string error;
    EXPECT_FALSE(locator.SetMount(
        {"game", "relative", ResourceMountAccess::ReadOnly}, &error));
    EXPECT_EQ(locator.FindMount("game")->root,
              std::filesystem::weakly_canonical(replacement));
}

TEST_F(ResourceLocatorTests, RejectsLexicalMountEscape) {
    const ResourceLocator locator = MakeLocator();

    const ResourceLocation result = locator.Resolve("game://../outside.txt");

    EXPECT_EQ(result.error, ResourceLocationError::EscapesMount);
    EXPECT_FALSE(result.IsValid());
}

TEST_F(ResourceLocatorTests, RejectsSymlinkMountEscape) {
    const auto outside = root_.parent_path() / (root_.filename().string() + "_outside");
    std::filesystem::create_directories(outside);
    std::error_code error;
    std::filesystem::create_directory_symlink(outside, root_ / "linked", error);
    if (error) {
        GTEST_SKIP() << "symlink creation unavailable: " << error.message();
    }
    const ResourceLocator locator = MakeLocator();

    const ResourceLocation result = locator.Resolve("game://linked/file.txt");

    EXPECT_EQ(result.error, ResourceLocationError::EscapesMount);
    std::filesystem::remove_all(outside, error);
}

TEST_F(ResourceLocatorTests, DescribesUnicodeMountedPathsWithoutAnsiConversion) {
    const auto unicode_root = root_ / std::filesystem::path(u8"用户 数据🌸");
    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount({"user", unicode_root, ResourceMountAccess::ReadWrite}));
    const auto location = locator.Resolve("user://audio/missing.wav");
    std::string description;
    ASSERT_NO_THROW(description = ResourceLocator::Describe(location));
    const auto expected_u8 = unicode_root.u8string();
    const std::string expected(reinterpret_cast<const char*>(expected_u8.data()),
                               expected_u8.size());
    EXPECT_NE(description.find(expected), std::string::npos);
    EXPECT_NE(description.find("missing.wav"), std::string::npos);
}

TEST_F(ResourceLocatorTests, ProvidesDeterministicMountDiagnostics) {
    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount(
        {"user", root_ / "user", ResourceMountAccess::ReadWrite}));
    ASSERT_TRUE(locator.Mount(
        {"engine", root_ / "engine", ResourceMountAccess::ReadOnly}));

    const auto mounts = locator.GetMounts();

    ASSERT_EQ(mounts.size(), 2u);
    EXPECT_EQ(mounts[0].scheme, "engine");
    EXPECT_EQ(mounts[1].scheme, "user");
    EXPECT_NE(ResourceLocator::Describe(
                  locator.Resolve("engine://shaders/missing.slang"))
                  .find("missing"),
              std::string::npos);
}

}  // namespace
}  // namespace leisure
