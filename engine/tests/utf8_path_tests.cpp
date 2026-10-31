#include "core/utf8_path.h"
#include "leisure/core/runtime_paths.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace leisure {
namespace {

std::string Utf8Bytes(std::u8string_view text) {
    return std::string(text.begin(), text.end());
}

class Utf8PathTests : public testing::Test {
protected:
    void SetUp() override {
        temporary_parent_ = std::filesystem::temp_directory_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 128; ++attempt) {
            root_ = temporary_parent_ /
                    ("leisure_utf8_path_tests_" + std::to_string(stamp) + "_" +
                     std::to_string(attempt));
            std::error_code error;
            if (std::filesystem::create_directory(root_, error)) {
                created_ = true;
                return;
            }
            ASSERT_FALSE(error) << error.message();
        }
        FAIL() << "Could not create a unique test directory";
    }

    void TearDown() override {
        // Only remove the unique directory actually created by this fixture.
        if (created_ && root_.parent_path() == temporary_parent_ &&
            PathToUtf8(root_.filename()).starts_with("leisure_utf8_path_tests_")) {
            std::error_code error;
            std::filesystem::remove_all(root_, error);
            EXPECT_FALSE(error) << error.message();
        }
    }

    std::filesystem::path temporary_parent_;
    std::filesystem::path root_;
    bool created_ = false;
};

TEST(Utf8PathBoundaryTests, EmptyAndAsciiPathsPreserveTheirMeaning) {
    EXPECT_TRUE(PathFromUtf8({}).empty());
    EXPECT_TRUE(PathToUtf8({}).empty());
    EXPECT_TRUE(GenericPathToUtf8({}).empty());
    const auto relative = PathFromUtf8("resources/game/fonts/font name.otf");
    EXPECT_EQ(GenericPathToUtf8(relative), "resources/game/fonts/font name.otf");
    EXPECT_EQ(PathFromUtf8(PathToUtf8(relative)), relative);
}

TEST(Utf8PathBoundaryTests, ChineseAndSupplementaryUnicodeRoundTripWithoutLocale) {
    const auto relative_utf8 = Utf8Bytes(u8"\u4e2d\u6587\u5b89\u88c5 paths \U0001F30D/\u661f\u7947\u5b57\u4f53.otf");
    const auto native = PathFromUtf8(relative_utf8);
    EXPECT_EQ(GenericPathToUtf8(native), relative_utf8);
    EXPECT_EQ(PathFromUtf8(PathToUtf8(native)), native);
#if defined(_WIN32)
    EXPECT_EQ(native, std::filesystem::path(L"\u4e2d\u6587\u5b89\u88c5 paths \U0001F30D/\u661f\u7947\u5b57\u4f53.otf"));
#endif
    const std::string surrounded = "prefix" + relative_utf8 + "suffix";
    EXPECT_EQ(PathFromUtf8(std::string_view(surrounded).substr(6, relative_utf8.size())), native);
}

TEST_F(Utf8PathTests, BinaryStreamsUseNativeUnicodePaths) {
    const auto directory = root_ / PathFromUtf8(Utf8Bytes(u8"\u4e2d\u6587\u5b89\u88c5 paths \U0001F30D"));
    ASSERT_TRUE(std::filesystem::create_directory(directory));
    const auto file = directory / PathFromUtf8(Utf8Bytes(u8"\u661f\u7947\u5b57\u4f53.bin"));
    const std::string payload("font\0binary\xff\n", 13);
    {
        std::ofstream output(file, std::ios::binary);
        ASSERT_TRUE(output.is_open());
        output.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        ASSERT_TRUE(output.good());
    }
    const auto restored = PathFromUtf8(PathToUtf8(file));
    ASSERT_TRUE(std::filesystem::is_regular_file(restored));
    std::ifstream input(restored, std::ios::binary);
    ASSERT_TRUE(input.is_open());
    const std::string actual{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    EXPECT_EQ(actual, payload);
    EXPECT_EQ(PathFromUtf8(GenericPathToUtf8(file)), file);
}

TEST_F(Utf8PathTests, RuntimeLayoutKeepsUnicodePhysicalRoots) {
    const auto package = root_ / PathFromUtf8(Utf8Bytes(u8"\u4e2d\u6587\u5b89\u88c5 paths \U0001F30D"));
    RuntimePathOverrides overrides;
    overrides.user_data_root = root_ / PathFromUtf8(Utf8Bytes(u8"\u73a9\u5bb6\u8d44\u6599"));
    overrides.cache_root = root_ / PathFromUtf8(Utf8Bytes(u8"\u7f13\u5b58"));
    overrides.log_root = root_ / PathFromUtf8(Utf8Bytes(u8"\u65e5\u5fd7"));
    std::string error;
    const auto paths = RuntimePaths::FromExecutable("Utf8Test", package / "game.exe", overrides, &error);
    ASSERT_TRUE(paths) << error;
    EXPECT_EQ(paths->RuntimeRoot(), package);
    EXPECT_EQ(PathFromUtf8(PathToUtf8(paths->GameResourceRoot())), package / "resources/game");
    EXPECT_TRUE(paths->EnsureWritableDirectories(&error)) << error;
}

TEST_F(Utf8PathTests, FailedDirectoryCreationReportsTheUnicodePathWithoutThrowing) {
    const auto blocked = root_ / PathFromUtf8(Utf8Bytes(u8"\u4e0d\u53ef\u5efa\u76ee\u5f55 \U0001F30D"));
    {
        std::ofstream output(blocked, std::ios::binary);
        ASSERT_TRUE(output.is_open());
        output << "This is a file, so a child directory cannot be created.";
    }
    RuntimePathOverrides overrides;
    overrides.user_data_root = blocked / PathFromUtf8(Utf8Bytes(u8"\u73a9\u5bb6\u8d44\u6599"));
    overrides.cache_root = root_ / "cache";
    overrides.log_root = root_ / "logs";
    std::string error;
    const auto paths = RuntimePaths::FromExecutable("Utf8Test", root_ / "game.exe", overrides, &error);
    ASSERT_TRUE(paths) << error;
    bool success = true;
    EXPECT_NO_THROW(success = paths->EnsureWritableDirectories(&error));
    EXPECT_FALSE(success);
    EXPECT_NE(error.find(PathToUtf8(*overrides.user_data_root)), std::string::npos);
    EXPECT_TRUE(std::filesystem::is_regular_file(blocked));
}

}  // namespace
}  // namespace leisure
