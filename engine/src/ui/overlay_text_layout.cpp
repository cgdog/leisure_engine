#include "ui/overlay_renderer.h"
#include "ui/overlay_clip_geometry.h"

#include <algorithm>
#include <limits>

#ifdef _WIN32
#include <imstb_truetype.h>
#include <leisure/core/logger.h>
#endif

namespace leisure {
namespace {

uint32_t NextCodepoint(std::string_view text, size_t *index) {
  if (!index || *index >= text.size()) {
    return 0;
  }

  const unsigned char first = static_cast<unsigned char>(text[(*index)++]);
  if (first < 0x80) {
    return first;
  }

  uint32_t codepoint = 0;
  int continuation_count = 0;
  if ((first & 0xE0) == 0xC0) {
    codepoint = first & 0x1F;
    continuation_count = 1;
  } else if ((first & 0xF0) == 0xE0) {
    codepoint = first & 0x0F;
    continuation_count = 2;
  } else if ((first & 0xF8) == 0xF0) {
    codepoint = first & 0x07;
    continuation_count = 3;
  } else {
    return '?';
  }

  for (int i = 0; i < continuation_count; ++i) {
    if (*index >= text.size()) {
      return '?';
    }
    const unsigned char next = static_cast<unsigned char>(text[(*index)++]);
    if ((next & 0xC0) != 0x80) {
      return '?';
    }
    codepoint = (codepoint << 6) | (next & 0x3F);
  }
  return codepoint;
}

#ifdef _WIN32
bool IsThai(uint32_t codepoint) {
  return codepoint >= 0x0e00 && codepoint <= 0x0e7f;
}

bool ContainsThai(std::string_view text) {
  return text.find("\xe0\xb8") != text.npos || text.find("\xe0\xb9") != text.npos;
}
#endif

} // namespace

std::optional<OverlayShapedLine>
OverlayRenderer::MeasureShapedLine(std::string_view text,
                                   const OverlayTextStyle &style) const {
#ifdef _WIN32
  const ShapedOverlayLine *line = FindShapedLine(text);
  if (line) {
    const float scale = std::max(1.0f, style.size) / font_base_size_;
    OverlayShapedLine result;
    result.advance = line->advance * scale;
    result.clusters.reserve(line->clusters.size());
    for (const auto &cluster : line->clusters) {
      result.clusters.push_back({cluster.utf8_begin, cluster.utf8_end,
                                 cluster.pen_begin * scale, cluster.pen_end * scale,
                                 cluster.break_after == detail::windows_text::BreakAfter::allowed});
    }
    return result;
  }
#else
  (void)text;
  (void)style;
#endif
  return std::nullopt;
}

#ifdef _WIN32
const OverlayRenderer::ShapedOverlayLine *
OverlayRenderer::FindShapedLine(std::string_view line) const {
  if (font_faces_.empty() || !ContainsThai(line)) return nullptr;
  if (const auto cached = shaped_lines_.find(line); cached != shaped_lines_.end()) {
    return cached->second ? &*cached->second : nullptr;
  }
  if (!detail::windows_text::IsValidLine(line)) return nullptr;

  auto shaped = ShapeLine(line);
  size_t bytes = line.size();
  if (shaped) {
    bytes += shaped->glyphs.capacity() * sizeof(PositionedGlyph);
    bytes += shaped->clusters.capacity() * sizeof(detail::windows_text::Cluster);
  }
  constexpr size_t kMaxShapedLines = 256;
  constexpr size_t kMaxShapeStorage = 2 * 1024 * 1024;
  if (shaped_lines_.size() >= kMaxShapedLines ||
      shaped_line_cache_bytes_ + bytes > kMaxShapeStorage) {
    shaped_lines_.clear();
    shaped_line_cache_bytes_ = 0;
  }
  const auto inserted = shaped_lines_.emplace(std::string(line), std::move(shaped));
  shaped_line_cache_bytes_ += bytes;
  return inserted.first->second ? &*inserted.first->second : nullptr;
}

std::optional<OverlayRenderer::ShapedOverlayLine>
OverlayRenderer::ShapeLine(std::string_view line) const {
  using detail::windows_text::BreakAfter;
  ShapedOverlayLine layout;
  for (size_t index = 0; index < line.size();) {
    const size_t begin = index;
    const uint32_t codepoint = NextCodepoint(line, &index);
    if (IsThai(codepoint)) {
      size_t next = index;
      while (index < line.size() && IsThai(NextCodepoint(line, &next))) {
        index = next;
      }
      if (!AppendShapedThaiRun(line, begin, index, layout)) return std::nullopt;
      continue;
    }
    const float pen = layout.advance;
    const size_t first_glyph = layout.glyphs.size();
    if (codepoint != 0x200b) { // A zero-width space is a word boundary, never an atlas glyph.
      const Glyph &glyph = GetGlyph(codepoint);
      layout.glyphs.push_back({&glyph, Vec2(pen, 0.0f)});
      layout.advance += glyph.advance;
    }
    const auto break_after = codepoint == ' ' || codepoint == '\t' || codepoint == 0x200b
                                 ? BreakAfter::allowed : BreakAfter::prohibited;
    layout.clusters.push_back({begin, index, first_glyph, layout.glyphs.size(),
                               pen, layout.advance, break_after});
  }
  return layout;
}

bool OverlayRenderer::AppendShapedThaiRun(std::string_view line, size_t start,
                                          size_t end, ShapedOverlayLine &layout) const {
  using detail::windows_text::BreakAfter;
  using detail::windows_text::DirectWriteFace;
  const std::string_view run = line.substr(start, end - start);
  std::vector<uint32_t> codepoints;
  for (size_t index = 0; index < run.size();) {
    codepoints.push_back(NextCodepoint(run, &index));
  }
  for (size_t face_index = 0; face_index < font_faces_.size(); ++face_index) {
    const FontFace &face = font_faces_[face_index];
    if (!std::ranges::all_of(codepoints, [&](uint32_t cp) {
          return stbtt_FindGlyphIndex(face.info.get(), static_cast<int>(cp)) != 0;
        })) continue;
    if (!face.tried_shaper) {
      face.tried_shaper = true;
      face.shaper = DirectWriteFace::Open(face.path, kFontFileFaceIndex);
      if (!face.shaper || face.shaper->GlyphCount() != face.info->numGlyphs) {
        face.shaper.reset();
        const auto path = face.path.u8string();
        spdlog::warn("Runtime Overlay UI Thai shaping unavailable for {}", std::string(path.begin(), path.end()));
      } else {
        const auto path = face.path.u8string();
        spdlog::info("Runtime Overlay UI Thai shaper loaded: {}", std::string(path.begin(), path.end()));
      }
    }
    if (!face.shaper) continue;
    const auto nominal = face.shaper->NominalGlyphs(codepoints);
    if (!std::ranges::equal(nominal, codepoints, [&](uint16_t glyph_id, uint32_t cp) {
          return glyph_id == stbtt_FindGlyphIndex(face.info.get(), static_cast<int>(cp));
        })) continue;
    const auto shaped = face.shaper->Shape(run, face.scale * face.shaper->UnitsPerEm(), L"th-TH");
    if (!shaped) continue;

    const size_t first_glyph = layout.glyphs.size();
    float run_pen = 0.0f;
    for (const auto &glyph : shaped->glyphs) {
      const Glyph *atlas_glyph = EnsureAtlasGlyph(face_index, glyph.id);
      if (!atlas_glyph) {
        layout.glyphs.resize(first_glyph);
        return false;
      }
      layout.glyphs.push_back({atlas_glyph, Vec2(layout.advance + run_pen + glyph.offset_x, glyph.offset_y)});
      run_pen += glyph.advance;
    }
    for (auto cluster : shaped->clusters) {
      cluster.utf8_begin += start;
      cluster.utf8_end += start;
      cluster.glyph_begin += first_glyph;
      cluster.glyph_end += first_glyph;
      cluster.pen_begin += layout.advance;
      cluster.pen_end += layout.advance;
      // A font-run boundary alone is not a word break in the full line.
      if (cluster.break_after == BreakAfter::required) cluster.break_after = BreakAfter::prohibited;
      layout.clusters.push_back(cluster);
    }
    layout.advance += shaped->advance;
    return true;
  }
  return false;
}
#endif

template <typename VisitGlyph>
Vec2 OverlayRenderer::VisitTextGlyphs(Vec2 origin, std::string_view text,
                                      float scale, float line_height,
                                      VisitGlyph &&visit_glyph) const {
  Vec2 cursor = origin;
  float max_width = 0.0f;
  float total_height = line_height;
  size_t index = 0;
#ifdef _WIN32
  const bool can_shape = ContainsThai(text);
  size_t line_start = 0;
#endif
  while (index < text.size()) {
#ifdef _WIN32
    if (can_shape && index == line_start) {
      const size_t end = std::min(text.find('\n', index), text.size());
      if (const ShapedOverlayLine *line = FindShapedLine(text.substr(index, end - index))) {
        for (const auto &positioned : line->glyphs) {
          if (positioned.glyph->visible) {
            const Vec2 position = cursor + (positioned.position + positioned.glyph->offset) * scale;
            visit_glyph(*positioned.glyph, position);
          }
        }
        cursor.x += line->advance * scale;
        index = end;
        if (index == text.size()) break;
      }
    }
#endif
    const uint32_t codepoint = NextCodepoint(text, &index);
    if (codepoint == '\n') {
      max_width = std::max(max_width, cursor.x - origin.x);
      cursor.x = origin.x;
      cursor.y += line_height;
      total_height += line_height;
#ifdef _WIN32
      line_start = index;
#endif
      continue;
    }
    const Glyph &glyph = GetGlyph(codepoint);
    if (glyph.visible) visit_glyph(glyph, cursor + glyph.offset * scale);
    cursor.x += glyph.advance * scale;
  }
  return Vec2(std::max(max_width, cursor.x - origin.x), total_height);
}

OverlayRenderer::TextMetrics
OverlayRenderer::MeasureTextMetrics(std::string_view text,
                                    const OverlayTextStyle &style) const {
  const float size = std::max(1.0f, style.size);
  const float scale = size / FontBaseHeight();
  const float line_height = ComputeLineHeight(style);
  TextMetrics metrics;
  metrics.visible_min = Vec2(std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::max());
  metrics.visible_max = Vec2(std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest());

  metrics.layout_size = VisitTextGlyphs(Vec2(0.0f), text, scale, line_height,
      [&](const Glyph &glyph, Vec2 glyph_min) {
        metrics.visible_min = Min(metrics.visible_min, glyph_min);
        metrics.visible_max = Max(metrics.visible_max, glyph_min + glyph.size * scale);
        metrics.has_visible = true;
      });
  if (!metrics.has_visible) {
    metrics.visible_min = Vec2(0.0f);
    metrics.visible_max = metrics.layout_size;
  }
  return metrics;
}

void OverlayRenderer::AddTextGeometry(Vec2 position, std::string_view text,
                                      const OverlayTextStyle &style,
                                       const UIColor &color,
                                       const UIRect *clip) {
  const float size = std::max(1.0f, style.size);
  const float scale = size / FontBaseHeight();
  VisitTextGlyphs(position, text, scale, ComputeLineHeight(style),
      [&](const Glyph &glyph, Vec2 glyph_min) {
        const UIRect glyph_rect = {glyph_min, glyph_min + glyph.size * scale};
        UIRect clipped_rect;
        UIRect clipped_uv;
        if (detail::ClipOverlayQuad(glyph_rect, {glyph.uv_min, glyph.uv_max},
                                    clip, &clipped_rect, &clipped_uv)) {
          AddQuad(font_texture_handle_, clipped_rect,
                  clipped_uv.min, clipped_uv.max, color);
        }
      });
}

} // namespace leisure
