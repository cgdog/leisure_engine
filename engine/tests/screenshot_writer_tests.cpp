#include "tooling/screenshot_writer.h"
#include "leisure/render/still_photo.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace leisure::tooling {
namespace {

class ScreenshotWriterTest : public testing::Test {
protected:
  void SetUp() override {
    output_directory_ = std::filesystem::temp_directory_path() /
                        "leisure_screenshot_writer_tests" /
                        testing::UnitTest::GetInstance()
                            ->current_test_info()
                            ->name();
    std::error_code error;
    std::filesystem::remove_all(output_directory_, error);
  }

  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(output_directory_, error);
  }

  std::filesystem::path output_directory_;
};

std::vector<uint8_t> ReadBytes(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(input), {});
}

TEST_F(ScreenshotWriterTest, RejectsInvalidImageData) {
  const std::array<uint8_t, 3> invalid_pixels = {1, 2, 3};
  std::string error;
  EXPECT_FALSE(WriteScreenshot(output_directory_ / "invalid.png", 1, 1,
                               invalid_pixels, &error));
  EXPECT_NE(error.find("does not match"), std::string::npos);
}

TEST_F(ScreenshotWriterTest, RejectsUnsupportedExtension) {
  const std::array<uint8_t, 4> pixel = {1, 2, 3, 255};
  std::string error;
  EXPECT_FALSE(WriteScreenshot(output_directory_ / "invalid.tga", 1, 1,
                               pixel, &error));
  EXPECT_NE(error.find("Unsupported screenshot extension"),
            std::string::npos);
}

TEST_F(ScreenshotWriterTest, WritesPngAndCreatesParentDirectories) {
  const std::array<uint8_t, 4> pixel = {12, 34, 56, 255};
  const std::filesystem::path path = output_directory_ / "nested" / "test.PNG";
  std::string error;
  ASSERT_TRUE(WriteScreenshot(path, 1, 1, pixel, &error)) << error;
  const std::vector<uint8_t> bytes = ReadBytes(path);
  ASSERT_GE(bytes.size(), 8u);
  EXPECT_EQ(std::vector<uint8_t>(bytes.begin(), bytes.begin() + 8),
            (std::vector<uint8_t>{137, 80, 78, 71, 13, 10, 26, 10}));
}

TEST_F(ScreenshotWriterTest, WritesJpeg) {
  const std::array<uint8_t, 4> pixel = {12, 34, 56, 255};
  const std::filesystem::path path = output_directory_ / "test.jpeg";
  std::string error;
  ASSERT_TRUE(WriteScreenshot(path, 1, 1, pixel, &error)) << error;
  const std::vector<uint8_t> bytes = ReadBytes(path);
  ASSERT_GE(bytes.size(), 2u);
  EXPECT_EQ(bytes[0], 0xff);
  EXPECT_EQ(bytes[1], 0xd8);
}

TEST_F(ScreenshotWriterTest, AllFormatsPreserveUnicodeDirectoriesAndFilenames) {
  const std::array<uint8_t, 4> pixel = {12, 34, 56, 255};
  const auto directory = output_directory_ /
      std::filesystem::path(u8"\u4e2d\u6587 \u7a7a\u683c \U0001f338");
  for (const auto extension : {".png", ".jpeg", ".bmp"}) {
    auto path = directory / std::filesystem::path(u8"\u4e91\u6735\u7167\u7247");
    path += extension;
    std::string error;
    ASSERT_TRUE(WriteScreenshot(path, 1, 1, pixel, &error)) << error;
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_GT(ReadBytes(path).size(), 4u);
  }
}

TEST_F(ScreenshotWriterTest, WritesBottomUpBgraBmp) {
  // Top row is red, bottom row is blue. BMP stores the bottom row first.
  const std::array<uint8_t, 8> pixels = {
      255, 0, 0, 255,
      0, 0, 255, 255,
  };
  const std::filesystem::path path = output_directory_ / "test.bmp";
  std::string error;
  ASSERT_TRUE(WriteScreenshot(path, 1, 2, pixels, &error)) << error;
  const std::vector<uint8_t> bytes = ReadBytes(path);
  ASSERT_EQ(bytes.size(), 62u);
  EXPECT_EQ(bytes[0], 'B');
  EXPECT_EQ(bytes[1], 'M');
  EXPECT_EQ(std::vector<uint8_t>(bytes.begin() + 54, bytes.begin() + 58),
            (std::vector<uint8_t>{255, 0, 0, 255}));
  EXPECT_EQ(std::vector<uint8_t>(bytes.begin() + 58, bytes.begin() + 62),
            (std::vector<uint8_t>{0, 0, 255, 255}));
}

TEST(StillPhotoTest, AllPupilsConvergeOnFocalPlaneAndDisagreeAtOtherDepths) {
  const Vec2 extent(1600, 900);
  FrameParams original;
  original.view = LookAt(Vec3(0, 0, 3), Vec3(0), Vec3(0, 1, 0));
  original.projection = PerspectiveRH_ZO(.63f, extent.x / extent.y, .1f, 24.f);
  original.view_proj = original.projection * original.view;
  const auto screen = [&](const FrameParams &eye, float z) {
    const auto p = eye.view_proj * Vec4(.3f, -.2f, z, 1.f);
    return Vec2(p) * extent / (2.f * p.w);
  };
  for (uint32_t count : {3u, 5u}) {
    StillPhotoSettings settings{3.f, 12.f, count};
    ASSERT_TRUE(settings.IsValid());
    Vec2 mean(0);
    for (uint32_t i = 0; i < count; ++i) {
      const auto eye = StillPhotoView(original, extent, i, settings);
      EXPECT_LT(Length(screen(eye, 0.f) - screen(original, 0.f)), .001f);
      const auto delta = screen(eye, 1.f) - screen(original, 1.f);
      const auto far = screen(eye, -3.f) - screen(original, -3.f);
      if (count != 5 || i != 0)
        EXPECT_LT(Dot(delta, far), -1.f);
      mean += delta;
    }
    EXPECT_LT(Length(mean), .001f);
  }
  EXPECT_FALSE((StillPhotoSettings{0, 1, 5}).IsValid());
  EXPECT_FALSE((StillPhotoSettings{1, 1, 4}).IsValid());
}

TEST_F(ScreenshotWriterTest, OnlyCommitsCompletedExposureAndRemovesFailedStagingFile) {
  const std::array<uint8_t, 4> pixel = {8, 12, 35, 255};
  const auto output = output_directory_ / "fish.bmp";
  std::string reason;
  ASSERT_TRUE(WriteScreenshotAtomically(output, 1, 1, pixel, &reason)) << reason;
  EXPECT_EQ(ReadBytes(output).size(), 58u);
  EXPECT_FALSE(std::filesystem::exists(output_directory_ / "fish.partial.bmp"));
  const auto blocked = output_directory_ / "blocked.bmp";
  ASSERT_TRUE(std::filesystem::create_directory(blocked));
  EXPECT_FALSE(WriteScreenshotAtomically(blocked, 1, 1, pixel, &reason));
  EXPECT_TRUE(std::filesystem::is_directory(blocked));
  EXPECT_FALSE(std::filesystem::exists(output_directory_ / "blocked.partial.bmp"));
}

}  // namespace
}  // namespace leisure::tooling
