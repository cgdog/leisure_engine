#include "leisure/core/runtime_paths.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace leisure {
namespace {

TEST(RuntimePathsTests, BuildsStandardLayoutFromExecutable) {
    RuntimePathOverrides overrides;
    overrides.user_data_root = "/writable/user";
    overrides.cache_root = "/writable/cache";
    overrides.log_root = "/writable/logs";

    std::string error;
    const auto paths = RuntimePaths::FromExecutable(
        "PathTest", "/package/bin/game", overrides, &error);

    ASSERT_TRUE(paths.has_value()) << error;
    EXPECT_EQ(paths->ExecutableDirectory(),
              std::filesystem::path("/package/bin"));
    EXPECT_EQ(paths->RuntimeRoot(), std::filesystem::path("/package/bin"));
    EXPECT_EQ(paths->EngineResourceRoot(),
              std::filesystem::path("/package/bin/resources/engine"));
    EXPECT_EQ(paths->GameResourceRoot(),
              std::filesystem::path("/package/bin/resources/game"));
    EXPECT_EQ(paths->UserDataRoot(), std::filesystem::path("/writable/user"));
    EXPECT_EQ(paths->CacheRoot(), std::filesystem::path("/writable/cache"));
    EXPECT_EQ(paths->LogRoot(), std::filesystem::path("/writable/logs"));
}

TEST(RuntimePathsTests, AppliesIndependentResourceRootOverrides) {
    RuntimePathOverrides overrides;
    overrides.runtime_root = "/runtime";
    overrides.engine_resource_root = "/source/engine-assets";
    overrides.game_resource_root = "/project/assets";
    overrides.user_data_root = "/writable/user";
    overrides.cache_root = "/writable/cache";
    overrides.log_root = "/writable/logs";

    const auto paths = RuntimePaths::FromExecutable(
        "PathTest", "/package/game", overrides);

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths->RuntimeRoot(), std::filesystem::path("/runtime"));
    EXPECT_EQ(paths->EngineResourceRoot(),
              std::filesystem::path("/source/engine-assets"));
    EXPECT_EQ(paths->GameResourceRoot(),
              std::filesystem::path("/project/assets"));
}

TEST(RuntimePathsTests, RejectsInvalidConstructionInputs) {
    RuntimePathOverrides overrides;
    std::string error;

    EXPECT_FALSE(RuntimePaths::FromExecutable(
        "", "/package/game", overrides, &error));
    EXPECT_FALSE(error.empty());

    for (const char* invalid_name : {"../PathTest", "Path/Test", "/PathTest"}) {
        error.clear();
        EXPECT_FALSE(RuntimePaths::FromExecutable(
            invalid_name, "/package/game", overrides, &error));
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
