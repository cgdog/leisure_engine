#include <leisure/audio/audio_system.h>
#include <leisure/core/resource_locator.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace leisure {
namespace {

class AudioUnicodePathTest : public testing::Test {
protected:
    void SetUp() override {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        root_ = std::filesystem::temp_directory_path() /
            ("leisure_audio_unicode_" + std::to_string(unique)) /
            std::filesystem::path(u8"用户 数据🌸");
        std::filesystem::create_directories(root_);
    }
    void TearDown() override {
        // Only this fixture's newly created directory is removed.
        std::error_code error;
        std::filesystem::remove_all(root_.parent_path(), error);
    }
    bool WriteSilentWave(const std::filesystem::path& path) {
        constexpr uint32_t samples = 480;
        std::vector<uint8_t> bytes(44 + samples * 2, 0);
        const auto text = [&](size_t offset, const char* value) {
            for (size_t i = 0; i < 4; ++i) bytes[offset+i] = value[i];
        };
        const auto little = [&](size_t offset, uint32_t value, size_t width) {
            for (size_t i = 0; i < width; ++i)
                bytes[offset+i] = static_cast<uint8_t>(value >> (i * 8));
        };
        text(0, "RIFF"); little(4, static_cast<uint32_t>(bytes.size()-8), 4);
        text(8, "WAVE"); text(12, "fmt "); little(16, 16, 4);
        little(20, 1, 2); little(22, 1, 2); little(24, 24000, 4);
        little(28, 48000, 4); little(32, 2, 2); little(34, 16, 2);
        text(36, "data"); little(40, samples * 2, 4);
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return file.good();
    }
    std::filesystem::path root_;
};

TEST_F(AudioUnicodePathTest, LoadsDecodedAndStreamedWaveWithoutPlaying) {
    ASSERT_TRUE(WriteSilentWave(root_ / "air.wav"));
    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount({"user", root_, ResourceMountAccess::ReadWrite}));
    AudioSystem audio;
    if (!audio.Initialize({}, locator))
        GTEST_SKIP() << "No output device available; native audio load gate not run";
    audio.SetMasterVolume(0.0f);
    for (bool streaming : {false, true}) {
        AudioSourceDesc desc;
        desc.path = "user://air.wav";
        desc.streaming = streaming;
        desc.play_on_create = false;
        AudioSourceHandle handle;
        ASSERT_NO_THROW(handle = audio.CreateSource(desc));
        ASSERT_TRUE(handle.IsValid());
        const auto* source = audio.GetSource(handle);
        ASSERT_NE(source, nullptr);
        EXPECT_TRUE(source->IsValid());
        EXPECT_FALSE(source->IsPlaying());
        EXPECT_NEAR(source->GetLengthSeconds(), 0.02f, 0.001f);
        EXPECT_EQ(source->GetDebugName(), "air.wav");
        audio.DestroySource(handle);
    }
    // Failure diagnostics must retain the Unicode mounted root too, without
    // throwing an ANSI conversion exception while reporting a missing file.
    AudioSourceDesc missing;
    missing.path = "user://missing.wav";
    AudioSourceHandle handle;
    ASSERT_NO_THROW(handle = audio.CreateSource(missing));
    EXPECT_FALSE(handle.IsValid());
    audio.Shutdown();
}

} // namespace
} // namespace leisure
