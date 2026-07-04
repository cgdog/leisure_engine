#include <leisure/core/resource_path_resolver.h>

#include <fstream>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

namespace leisure {
namespace {

std::filesystem::path MakeUniqueTempDir() {
    const std::filesystem::path base =
        std::filesystem::temp_directory_path() /
        std::filesystem::path("leisure_path_resolver_tests");
    std::filesystem::create_directories(base);
    for (int index = 0; index < 10000; ++index) {
        std::filesystem::path candidate =
            base / ("case_" + std::to_string(index));
        std::error_code error;
        if (std::filesystem::create_directory(candidate, error)) {
            return candidate;
        }
    }
    return base / "case_fallback";
}

class ResourcePathResolverTests : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = MakeUniqueTempDir();
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(temp_dir_, error);
    }

    std::filesystem::path temp_dir_;
};

TEST_F(ResourcePathResolverTests, NormalizesSearchPathsAndSkipsEmptyOnes) {
    ResourcePathResolver resolver;
    resolver.AddSearchPath("");
    resolver.AddSearchPath(temp_dir_.string());

    ASSERT_EQ(resolver.GetSearchPaths().size(), 1u);
    EXPECT_EQ(resolver.GetSearchPaths().front(),
              ResourcePathResolver::NormalizePathString(temp_dir_));
}

TEST_F(ResourcePathResolverTests, ResolvesExistingRelativeFileInSearchRoot) {
    const std::filesystem::path root_a = temp_dir_ / "a";
    const std::filesystem::path root_b = temp_dir_ / "b";
    std::filesystem::create_directories(root_a);
    std::filesystem::create_directories(root_b / "textures");

    const std::filesystem::path texture = root_b / "textures" / "albedo.png";
    std::ofstream(texture.string()).put('x');

    ResourcePathResolver resolver({root_a.string(), root_b.string()});

    EXPECT_EQ(resolver.ResolvePath("textures/albedo.png"),
              ResourcePathResolver::NormalizePathString(texture));
}

TEST_F(ResourcePathResolverTests,
       DiagnosesExistingRelativeFileInSearchRoot) {
    const std::filesystem::path root = temp_dir_ / "assets";
    std::filesystem::create_directories(root / "textures");

    const std::filesystem::path texture = root / "textures" / "albedo.png";
    std::ofstream(texture.string()).put('x');

    ResourcePathResolver resolver({root.string()});

    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics("textures/albedo.png");

    EXPECT_EQ(resolution.input_path, "textures/albedo.png");
    EXPECT_EQ(resolution.resolved_path,
              ResourcePathResolver::NormalizePathString(texture));
    EXPECT_EQ(resolution.matched_search_path,
              ResourcePathResolver::NormalizePathString(root));
    EXPECT_EQ(resolution.source, ResourcePathResolutionSource::SearchPath);
    EXPECT_TRUE(resolution.exists);
    EXPECT_TRUE(resolution.inside_search_path);
    EXPECT_FALSE(resolution.escaped_search_path);
    EXPECT_FALSE(resolution.input_absolute);
}

TEST_F(ResourcePathResolverTests,
       ResolvesMissingRelativeFileAgainstFirstSearchRoot) {
    const std::filesystem::path root = temp_dir_ / "assets";
    std::filesystem::create_directories(root);

    ResourcePathResolver resolver({root.string()});

    const std::filesystem::path expected =
        (ResourcePathResolver::NormalizePath(root) /
         "textures/missing.png").lexically_normal();
    EXPECT_EQ(resolver.ResolvePath("textures/../textures/missing.png"),
              expected.string());
}

TEST_F(ResourcePathResolverTests,
       DiagnosesMissingRelativeFileAgainstFirstSearchRoot) {
    const std::filesystem::path root = temp_dir_ / "assets";
    std::filesystem::create_directories(root);

    ResourcePathResolver resolver({root.string()});

    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics("textures/missing.png");

    const std::filesystem::path expected =
        (ResourcePathResolver::NormalizePath(root) /
         "textures/missing.png").lexically_normal();
    EXPECT_EQ(resolution.resolved_path, expected.string());
    EXPECT_EQ(resolution.matched_search_path,
              ResourcePathResolver::NormalizePathString(root));
    EXPECT_EQ(resolution.source,
              ResourcePathResolutionSource::MissingSearchPath);
    EXPECT_FALSE(resolution.exists);
    EXPECT_TRUE(resolution.inside_search_path);
    EXPECT_FALSE(resolution.escaped_search_path);
}

TEST_F(ResourcePathResolverTests,
       ResolvesMissingRelativeFileWithoutSearchRootLexically) {
    ResourcePathResolver resolver;

    EXPECT_EQ(resolver.ResolvePath("textures/../missing.png"),
              std::filesystem::path("missing.png").string());
}

TEST_F(ResourcePathResolverTests,
       DiagnosesMissingRelativeFileWithoutSearchRoot) {
    ResourcePathResolver resolver;

    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics("textures/../missing.png");

    EXPECT_EQ(resolution.resolved_path,
              std::filesystem::path("missing.png").string());
    EXPECT_EQ(resolution.source, ResourcePathResolutionSource::MissingRelative);
    EXPECT_TRUE(resolution.matched_search_path.empty());
    EXPECT_FALSE(resolution.exists);
    EXPECT_FALSE(resolution.inside_search_path);
    EXPECT_FALSE(resolution.escaped_search_path);
}

TEST_F(ResourcePathResolverTests, ResolvesAbsolutePathByNormalizingIt) {
    const std::filesystem::path file = temp_dir_ / "asset.txt";
    std::ofstream(file.string()).put('x');

    ResourcePathResolver resolver;

    EXPECT_EQ(resolver.ResolvePath(file.string()),
              ResourcePathResolver::NormalizePathString(file));
}

TEST_F(ResourcePathResolverTests, DiagnosesAbsolutePathInsideSearchRoot) {
    const std::filesystem::path root = temp_dir_ / "assets";
    std::filesystem::create_directories(root);
    const std::filesystem::path file = root / "asset.txt";
    std::ofstream(file.string()).put('x');

    ResourcePathResolver resolver({root.string()});

    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics(file.string());

    EXPECT_EQ(resolution.resolved_path,
              ResourcePathResolver::NormalizePathString(file));
    EXPECT_EQ(resolution.matched_search_path,
              ResourcePathResolver::NormalizePathString(root));
    EXPECT_EQ(resolution.source, ResourcePathResolutionSource::Absolute);
    EXPECT_TRUE(resolution.input_absolute);
    EXPECT_TRUE(resolution.exists);
    EXPECT_TRUE(resolution.inside_search_path);
    EXPECT_FALSE(resolution.escaped_search_path);
}

TEST_F(ResourcePathResolverTests,
       DiagnosesRelativePathThatEscapesSearchRoot) {
    const std::filesystem::path root = temp_dir_ / "assets";
    std::filesystem::create_directories(root);
    const std::filesystem::path outside = temp_dir_ / "outside.txt";
    std::ofstream(outside.string()).put('x');

    ResourcePathResolver resolver({root.string()});

    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics("../outside.txt");

    EXPECT_EQ(resolution.resolved_path,
              ResourcePathResolver::NormalizePathString(outside));
    EXPECT_EQ(resolution.matched_search_path,
              ResourcePathResolver::NormalizePathString(root));
    EXPECT_EQ(resolution.source, ResourcePathResolutionSource::SearchPath);
    EXPECT_TRUE(resolution.exists);
    EXPECT_FALSE(resolution.inside_search_path);
    EXPECT_TRUE(resolution.escaped_search_path);
}

TEST_F(ResourcePathResolverTests,
       DiagnosesMissingRelativePathThatEscapesSearchRoot) {
    const std::filesystem::path root = temp_dir_ / "assets";
    std::filesystem::create_directories(root);

    ResourcePathResolver resolver({root.string()});

    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics("../missing.txt");

    const std::filesystem::path expected =
        (ResourcePathResolver::NormalizePath(root) /
         "../missing.txt").lexically_normal();
    EXPECT_EQ(resolution.resolved_path, expected.string());
    EXPECT_EQ(resolution.source,
              ResourcePathResolutionSource::MissingSearchPath);
    EXPECT_FALSE(resolution.exists);
    EXPECT_FALSE(resolution.inside_search_path);
    EXPECT_TRUE(resolution.escaped_search_path);
}

TEST_F(ResourcePathResolverTests, ChecksPathInsideRootByPathBoundary) {
    const std::filesystem::path root = temp_dir_ / "assets";
    const std::filesystem::path sibling = temp_dir_ / "assets_backup";
    std::filesystem::create_directories(root / "textures");
    std::filesystem::create_directories(sibling);

    EXPECT_TRUE(ResourcePathResolver::IsPathInsideRoot(root, root));
    EXPECT_TRUE(ResourcePathResolver::IsPathInsideRoot(
        root / "textures" / "albedo.png", root));
    EXPECT_FALSE(ResourcePathResolver::IsPathInsideRoot(sibling, root));
    EXPECT_FALSE(ResourcePathResolver::IsPathInsideRoot(
        root / ".." / "outside.png", root));
}

TEST_F(ResourcePathResolverTests, ChecksPathInsideConfiguredSearchPaths) {
    const std::filesystem::path root = temp_dir_ / "assets";
    const std::filesystem::path other = temp_dir_ / "other";
    std::filesystem::create_directories(root);
    std::filesystem::create_directories(other);

    ResourcePathResolver resolver({root.string()});

    EXPECT_TRUE(resolver.IsPathInsideSearchPaths(
        (root / "asset.txt").string()));
    EXPECT_FALSE(resolver.IsPathInsideSearchPaths(
        (other / "asset.txt").string()));
}

}  // namespace
}  // namespace leisure
