#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace leisure::detail::windows_text {

enum class BreakAfter { prohibited, allowed, required };

// Shaping accepts a bounded, well-formed line without embedded line terminators.
bool IsValidLine(std::string_view utf8);

struct Glyph {
  std::uint16_t id;
  float advance;
  float offset_x;
  float offset_y; // Screen coordinates: positive points down.
};

struct Cluster {
  std::size_t utf8_begin;
  std::size_t utf8_end;
  std::size_t glyph_begin;
  std::size_t glyph_end;
  float pen_begin;
  float pen_end;
  BreakAfter break_after;
};

struct ShapedText {
  float advance = 0;
  std::vector<Glyph> glyphs;
  std::vector<Cluster> clusters;
};

// A single font face loaded from the same indexed file used by the atlas.
// Shape accepts one horizontal LTR line (Thai, Latin, or mixed), up to 8192 UTF-8
// bytes. Rejects malformed UTF-8, missing glyphs, and RTL instead of changing the
// selected font or emitting a partial result. Objects retain DirectWrite faces
// and analyzers across calls. Text in each cluster is a half-open UTF-8 range.
class DirectWriteFace {
 public:
  static std::unique_ptr<DirectWriteFace> Open(const std::filesystem::path& font_path,
                                               std::uint32_t face_index);
  ~DirectWriteFace();
  DirectWriteFace(const DirectWriteFace&) = delete;
  DirectWriteFace& operator=(const DirectWriteFace&) = delete;

  std::uint16_t UnitsPerEm() const;
  std::uint16_t GlyphCount() const;
  std::vector<std::uint16_t> NominalGlyphs(std::span<const std::uint32_t> codepoints) const;

  // Units match em_size; pass stbtt_ScaleForPixelHeight(...) * UnitsPerEm()
  // to align DirectWrite measurements with the existing atlas's scale.
  std::optional<ShapedText> Shape(std::string_view utf8, float em_size,
                                 std::wstring_view locale) const;

 private:
  struct Impl;
  explicit DirectWriteFace(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

} // namespace leisure::detail::windows_text
