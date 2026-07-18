#include "leisure/core/runtime_paths.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string_view>

namespace leisure {
namespace {

std::filesystem::path AbsoluteTestPath(std::string_view relative) {
    return std::filesystem::temp_directory_path() /
           std::filesystem::path(relative);
}

TEST(RuntimePathsTests, BuildsStandardLayoutFromExecutable) {
    const auto executable = AbsoluteTestPath("package/bin/game");
    const auto writable = AbsoluteTestPath("writable");
    RuntimePathOverrides overrides;
    overrides.user_data_root = writable / "user";
    overrides.cache_root = writable / "cache";
    overrides.log_root = writable / "logs";

    std::string error;
    const auto paths = RuntimePaths::FromExecutable(
        "PathTest", executable, overrides, &error);

    ASSERT_TRUE(paths.has_value()) << error;
    EXPECT_EQ(paths->ExecutableDirectory(), executable.parent_path());
    EXPECT_EQ(paths->RuntimeRoot(), executable.parent_path());
    EXPECT_EQ(paths->EngineResourceRoot(),
              executable.parent_path() / "resources/engine");
    EXPECT_EQ(paths->GameResourceRoot(),
              executable.parent_path() / "resources/game");
    EXPECT_EQ(paths->UserDataRoot(), writable / "user");
    EXPECT_EQ(paths->CacheRoot(), writable / "cache");
    EXPECT_EQ(paths->LogRoot(), writable / "logs");
}

TEST(RuntimePathsTests, AppliesIndependentResourceRootOverrides) {
    const auto test_root = AbsoluteTestPath("runtime_paths_overrides");
    RuntimePathOverrides overrides;
    overrides.runtime_root = test_root / "runtime";
    overrides.engine_resource_root = test_root / "source/engine-assets";
    overrides.game_resource_root = test_root / "project/assets";
    overrides.user_data_root = test_root / "writable/user";
    overrides.cache_root = test_root / "writable/cache";
    overrides.log_root = test_root / "writable/logs";

    const auto paths = RuntimePaths::FromExecutable(
        "PathTest", test_root / "package/game", overrides);

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths->RuntimeRoot(), test_root / "runtime");
    EXPECT_EQ(paths->EngineResourceRoot(), test_root / "source/engine-assets");
    EXPECT_EQ(paths->GameResourceRoot(), test_root / "project/assets");
}

TEST(RuntimePathsTests, RejectsInvalidConstructionInputs) {
    const auto executable = AbsoluteTestPath("package/game");
    RuntimePathOverrides overrides;
    std::string error;

    EXPECT_FALSE(RuntimePaths::FromExecutable(
        "", executable, overrides, &error));
    EXPECT_FALSE(error.empty());

    for (const char* invalid_name : {"../PathTest", "Path/Test", "/PathTest"}) {
        error.clear();
        EXPECT_FALSE(RuntimePaths::FromExecutable(
            invalid_name, executable, overrides, &error));
        EXPECT_FALSE(error.empty());
    }

    error.clear();
    EXPECT_FALSE(RuntimePaths::FromExecutable(
        "PathTest", "relative/game", overrides, &error));
    EXPECT_FALSE(error.empty());
}

TEST(RuntimePathsTests, DiscoversCurrentExecutableWithoutWorkingDirectory) {
    RuntimePathOverrides overrides;
    std::string error;
    const auto paths = RuntimePaths::Discover("PathTest", overrides, &error);

    ASSERT_TRUE(paths.has_value()) << error;
    EXPECT_TRUE(paths->ExecutablePath().is_absolute());
    EXPECT_FALSE(paths->ExecutableDirectory().empty());
}

}  // namespace
}  // namespace leisure
