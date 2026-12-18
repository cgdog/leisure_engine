#include "ui/windows_text_shaper.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>

namespace leisure::detail::windows_text {
namespace {

std::filesystem::path FontPath(std::wstring_view filename) {
    wchar_t windows_directory[MAX_PATH];
    const auto size = GetWindowsDirectoryW(windows_directory, MAX_PATH);
    if (!size || size >= MAX_PATH) return {};
    return std::filesystem::path(windows_directory) / L"Fonts" / filename;
}

std::string_view Utf8(std::u8string_view text) {
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

TEST(WindowsTextShaper, ShapesStackedThaiMarksAndSaraAmUsingIndexedFace) {
    const auto face = DirectWriteFace::Open(FontPath(L"tahoma.ttf"), 0);
    if (!face) GTEST_SKIP() << "Windows Tahoma font unavailable";
    const auto nominal = face->NominalGlyphs(std::array<uint32_t, 3>{0x0e01, 0x0e34, 0x0e48});
    ASSERT_EQ(nominal.size(), 3u);
    const auto stacked = face->Shape(Utf8(u8"กิ่งไม้"), 28.0f, L"th-TH");
    ASSERT_TRUE(stacked);
    ASSERT_FALSE(stacked->clusters.empty());
    ASSERT_EQ(stacked->glyphs.size(), 7u);
    EXPECT_EQ(stacked->clusters.front().utf8_begin, 0u);
    EXPECT_EQ(stacked->clusters.front().utf8_end, 9u);
    EXPECT_EQ(stacked->clusters.front().glyph_end, 3u);
    EXPECT_EQ(stacked->glyphs.front().id, nominal.front());
    EXPECT_NE(stacked->glyphs[2].id, nominal[2]);
    EXPECT_FLOAT_EQ(stacked->glyphs[2].advance, 0.0f);
    EXPECT_TRUE(stacked->glyphs[2].offset_x != 0.0f || stacked->glyphs[2].offset_y != 0.0f);

    const auto water = face->Shape(Utf8(u8"น้ำในตู้ปลา"), 28.0f, L"th-TH");
    ASSERT_TRUE(water);
    ASSERT_EQ(water->glyphs.size(), 12u);
    ASSERT_FALSE(water->clusters.empty());
    EXPECT_EQ(water->clusters.front().utf8_end, 9u);
    EXPECT_EQ(water->clusters.front().glyph_end, 4u);
    EXPECT_FLOAT_EQ(water->clusters.back().pen_end, water->advance);
    EXPECT_EQ(water->clusters.back().utf8_end, Utf8(u8"น้ำในตู้ปลา").size());
}

TEST(WindowsTextShaper, PreservesThaiWordBoundariesAndRejectsInvalidUnicode) {
    const auto face = DirectWriteFace::Open(FontPath(L"tahoma.ttf"), 0);
    if (!face) GTEST_SKIP() << "Windows Tahoma font unavailable";
    const auto text = Utf8(u8"ปลาที่ชื่นชอบและบันทึกภาพ");
    const auto shaped = face->Shape(text, 24.0f, L"th-TH");
    ASSERT_TRUE(shaped);
    EXPECT_GE(std::ranges::count(shaped->clusters, BreakAfter::allowed, &Cluster::break_after), 2);
    ASSERT_FALSE(shaped->clusters.empty());
    EXPECT_EQ(shaped->clusters.back().break_after, BreakAfter::required);

    EXPECT_FALSE(IsValidLine("x\xc0\x80"));
    EXPECT_FALSE(face->Shape("x\xc0\x80", 24.0f, L"th-TH"));
    EXPECT_FALSE(face->Shape("x\ny", 24.0f, L"th-TH"));
    EXPECT_FALSE(face->Shape("\xd8\xa7", 24.0f, L"th-TH"));
    EXPECT_FALSE(face->Shape("\xf4\x8f\xbf\xbd", 24.0f, L"th-TH"));
    EXPECT_FALSE(DirectWriteFace::Open(FontPath(L"tahoma.ttf"), 1));
}

TEST(WindowsTextShaper, MapsSurrogatePairToOneUtf8Cluster) {
    const auto face = DirectWriteFace::Open(FontPath(L"seguisym.ttf"), 0);
    if (!face) GTEST_SKIP() << "Windows Segoe UI Symbol font unavailable";
    const auto shaped = face->Shape("A\xf0\x9d\x84\x9e" "B", 24.0f, L"th-TH");
    ASSERT_TRUE(shaped);
    ASSERT_EQ(shaped->clusters.size(), 3u);
    EXPECT_EQ(shaped->clusters[1].utf8_begin, 1u);
    EXPECT_EQ(shaped->clusters[1].utf8_end, 5u);
}

} // namespace
} // namespace leisure::detail::windows_text
