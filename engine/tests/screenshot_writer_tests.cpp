#include "tooling/screenshot_writer.h"
#include "tooling/frame_capture_queue.h"
#include "rhi/image_readback.h"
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

class StagedPixel : public IRHIImageReadback {
public:
  StagedPixel(int &calls, uint8_t red, bool valid = true)
      : calls_(calls), red_(red), valid_(valid) {}
  bool Read(RHISwapchainCapture &out) override {
    ++calls_;
    out = {1, 1, {red_, 20, 35, 255}};
    return valid_;
  }
private:
  int &calls_;
  uint8_t red_;
  bool valid_;
};

TEST_F(ScreenshotWriterTest, FrameTicketWaitsForItsOwnFenceThenPublishesOnce) {
  FrameCaptureQueue q;
  const auto path = output_directory_ / "probe.bmp";
  const auto id = q.Request(PathToUtf8(path), false);
  ASSERT_NE(id, 0u);
  EXPECT_EQ(q.Status(0), FrameCaptureStatus::Unknown);
  EXPECT_EQ(q.Status(id), FrameCaptureStatus::Pending);
  EXPECT_EQ(q.Request(PathToUtf8(path), false), 0u);
  int calls = 0;
  q.Record([&](bool optical) {
    EXPECT_FALSE(optical);
    return std::make_unique<StagedPixel>(calls, 82);
  });
  q.Poll(81);
  EXPECT_EQ(calls, 0);
  q.Submitted(82, [](bool, auto &) { ADD_FAILURE(); return false; });
  q.Poll(81);
  EXPECT_EQ(q.Status(id), FrameCaptureStatus::Pending);
  EXPECT_EQ(calls, 0);
  EXPECT_FALSE(std::filesystem::exists(path));
  q.Poll(82);
  q.AfterIdle(83, true);
  ASSERT_EQ(calls, 1);
  EXPECT_EQ(q.Status(id), FrameCaptureStatus::Saved);
  ASSERT_EQ(ReadBytes(path).size(), 58u);
  EXPECT_EQ(ReadBytes(path)[56], 82);
  EXPECT_TRUE(q.Empty());
}

TEST_F(ScreenshotWriterTest, OverlappingRequestsPreserveLensAndDisplayFrames) {
  FrameCaptureQueue q;
  int calls = 0;
  auto path = [&](const char *name) { return PathToUtf8(output_directory_ / name); };
  auto image = q.Request(path("display.bmp"), false);
  auto film = q.Request(path("film.bmp"), true);
  auto second = q.Request(path("fallback.bmp"), false);
  ASSERT_NE(image, 0u);
  ASSERT_NE(film, 0u);
  ASSERT_NE(second, 0u);
  EXPECT_EQ(q.Request(path("extra.bmp"), false), 0u);
  EXPECT_EQ(q.Request(path("extra.bmp"), true), 0u);
  EXPECT_FALSE(q.Record([&](bool optical) {
    return std::make_unique<StagedPixel>(calls, optical ? 77 : 11);
  }));
  q.Submitted(4, [](bool, auto &) { return false; });
  const auto later = q.Request(path("later.bmp"), true);
  EXPECT_NE(later, 0u);
  EXPECT_EQ(q.Request(path("overflow.bmp"), false), 0u);
  q.AfterIdle(4, false); // new timeline on resize
  EXPECT_EQ(q.Status(later), FrameCaptureStatus::Pending);
  EXPECT_EQ(calls, 3);
  q.Record([&](bool) { return std::make_unique<StagedPixel>(calls, 99); });
  q.Submitted(1, [](bool, auto &) { return false; });
  q.AfterIdle(1, true);
  EXPECT_EQ(calls, 4);
  for (auto id : {image, film, second, later})
    ASSERT_EQ(q.Status(id), FrameCaptureStatus::Saved);
  EXPECT_EQ(ReadBytes(path("display.bmp"))[56], 11);
  EXPECT_EQ(ReadBytes(path("film.bmp"))[56], 77);
  EXPECT_EQ(ReadBytes(path("later.bmp"))[56], 99);
}

TEST_F(ScreenshotWriterTest, DiscardedOrFailedCopiesNeverPublishSubstitutePixels) {
  for (int mode : {0, 1, 2, 3, 4}) {
    FrameCaptureQueue q;
    int calls = 0;
    const auto path = output_directory_ / "missing.bmp";
    const auto id = q.Request(PathToUtf8(path), true);
    if (mode != 0)
      q.Record([&](bool) { return std::make_unique<StagedPixel>(calls, 17, false); });
    if (mode > 1)
      q.Submitted(35, [](bool, auto &) { ADD_FAILURE(); return false; });
    q.AfterIdle(mode == 2 ? UINT64_MAX : (mode == 3 ? 34u : 35u), true);
    EXPECT_EQ(calls, mode == 4 ? 1 : 0);
    EXPECT_EQ(q.Status(id), FrameCaptureStatus::Failed);
    EXPECT_TRUE(q.Empty());
    EXPECT_FALSE(std::filesystem::exists(path));
  }
}

TEST_F(ScreenshotWriterTest, SynchronousReadStillUsesTicketAndAtomicPublication) {
  FrameCaptureQueue q;
  const auto path = output_directory_ / std::filesystem::path(u8"新相册/鱼.bmp");
  const auto id = q.Request(PathToUtf8(path), false);
  const auto bad = q.Request(PathToUtf8(output_directory_ / "unsupported.xyz"), true);
  EXPECT_TRUE(q.Record([](bool) { return std::unique_ptr<IRHIImageReadback>{}; }));
  int reads = 0;
  q.Submitted(12, [&](bool, RHISwapchainCapture &out) {
    ++reads;
    out = {1, 1, {25, 33, 41, 255}};
    return true;
  });
  EXPECT_EQ(reads, 2);
  q.AfterIdle(12, true);
  EXPECT_EQ(q.Status(id), FrameCaptureStatus::Saved);
  EXPECT_EQ(q.Status(bad), FrameCaptureStatus::Failed);
  ASSERT_EQ(ReadBytes(path).size(), 58u);
  EXPECT_EQ(ReadBytes(path)[56], 25);
  EXPECT_FALSE(std::filesystem::exists(output_directory_ / "unsupported.xyz"));
}

TEST_F(ScreenshotWriterTest, OverlappingFilenamesNeverShareStagingStorage) {
  const auto first = output_directory_ / "fish.bmp";
  const auto second = output_directory_ / "fish.partial.bmp";
  const std::array<uint8_t, 4> red = {255, 0, 0, 255};
  const std::array<uint8_t, 4> blue = {0, 0, 255, 255};
  ASSERT_TRUE(WriteScreenshotAtomically(second, 1, 1, red));
  const auto original = ReadBytes(second);
  ASSERT_TRUE(WriteScreenshotAtomically(first, 1, 1, blue));
  EXPECT_EQ(ReadBytes(second), original);
  EXPECT_NE(ReadBytes(first), original);
  for (const auto &entry : std::filesystem::directory_iterator(output_directory_))
    EXPECT_TRUE(entry.path() == first || entry.path() == second);
}

TEST_F(ScreenshotWriterTest, DestinationAliasesAreRejectedUntilCompletion) {
  FrameCaptureQueue q;
  const auto path = output_directory_ / "fish.bmp";
  const auto ticket = q.Request(PathToUtf8(path), false);
  ASSERT_NE(ticket, 0u);
  EXPECT_EQ(q.Request(PathToUtf8(output_directory_ / "." / "fish.bmp"), true), 0u);
  EXPECT_EQ(q.Request(PathToUtf8(output_directory_ / "dir" / ".." / "fish.bmp"), true), 0u);
#ifdef _WIN32
  EXPECT_EQ(q.Request(PathToUtf8(output_directory_ / "FISH.bmp"), true), 0u);
  EXPECT_EQ(q.Request(std::string("invalid\xff.bmp"), true), 0u);
#endif
  q.RejectRequests();
  EXPECT_NE(q.Request(PathToUtf8(path), false), 0u);
}

TEST(FrameCaptureTicket, CompletionHistoryIsBoundedAndRejectionDoesNotAlias) {
  FrameCaptureQueue q;
  EXPECT_EQ(q.Request("", false), 0u);
  EXPECT_EQ(q.Request(std::string("a\0b", 3), false), 0u);
  for (uint64_t i = 1; i <= 33; ++i) {
    const auto id = q.Request("never.bmp", false);
    EXPECT_EQ(id, i);
    q.RejectRequests();
    EXPECT_EQ(q.Status(id), FrameCaptureStatus::Failed);
  }
  EXPECT_EQ(q.Status(1), FrameCaptureStatus::Unknown);
  EXPECT_EQ(q.Status(2), FrameCaptureStatus::Failed);
}

TEST(FrameReadbackLayout, DiscardsPaddingAndPreservesRowOrderAndAlpha) {
  detail::ImageReadbackLayout frame;
  EXPECT_FALSE(frame.Set(0, 2, RHIFormat::R8G8B8A8_UNORM));
  EXPECT_FALSE(frame.Set(2, 2, RHIFormat::D32_SFLOAT));
  ASSERT_TRUE(frame.Set(1, 2, RHIFormat::B8G8R8A8_SRGB));
  const uint8_t bgra[]{7, 8, 9, 10, 255, 255, 255, 255, 1, 2, 3, 4};
  RHISwapchainCapture out;
  EXPECT_FALSE(frame.Copy(bgra, 11, 8, out));
  EXPECT_FALSE(frame.Copy(bgra, 12, 3, out));
  EXPECT_TRUE(frame.Copy(bgra, 12, 8, out));
  EXPECT_EQ(out.rgba8, (std::vector<uint8_t>{9, 8, 7, 10, 3, 2, 1, 4}));
  ASSERT_TRUE(frame.Set(1, 2, RHIFormat::R8G8B8A8_SRGB));
  EXPECT_TRUE(frame.Copy(bgra, 12, 8, out));
  EXPECT_EQ(out.rgba8, (std::vector<uint8_t>{7, 8, 9, 10, 1, 2, 3, 4}));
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
      const auto far_delta = screen(eye, -3.f) - screen(original, -3.f);
      if (count != 5 || i != 0)
        EXPECT_LT(Dot(delta, far_delta), -1.f);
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
