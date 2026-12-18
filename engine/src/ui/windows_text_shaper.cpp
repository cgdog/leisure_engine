#include "ui/windows_text_shaper.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwrite.h>
#include <wrl.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace leisure::detail::windows_text {
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Microsoft::WRL::ClassicCom;
constexpr std::size_t kInteriorSurrogate = std::numeric_limits<std::size_t>::max();
constexpr std::size_t kMaxLineBytes = 8192;

struct TextIndex {
  std::wstring utf16;
  std::vector<std::size_t> utf8_at_utf16;
};

bool HasValidLineSize(std::string_view utf8) {
  return utf8.size() <= kMaxLineBytes && utf8.find_first_of(std::string_view("\0\r\n", 3)) == utf8.npos;
}

int Utf16Length(std::string_view utf8) {
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                             static_cast<int>(utf8.size()), nullptr, 0);
}

std::optional<TextIndex> IndexUtf8(std::string_view utf8) {
  if (!HasValidLineSize(utf8)) return std::nullopt;
  if (utf8.empty()) return TextIndex{{}, {0}};
  const int length = Utf16Length(utf8);
  if (!length) return std::nullopt;

  TextIndex index{std::wstring(length, 0), {}};
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()),
                           index.utf16.data(), length)) {
    return std::nullopt;
  }
  index.utf8_at_utf16.reserve(length + 1);
  for (std::size_t byte = 0; byte < utf8.size(); ++byte) {
    const auto lead = static_cast<unsigned char>(utf8[byte]);
    if ((lead & 0xc0) == 0x80) continue;
    index.utf8_at_utf16.push_back(byte);
    if (lead >= 0xf0) index.utf8_at_utf16.push_back(kInteriorSurrogate);
  }
  index.utf8_at_utf16.push_back(utf8.size());
  return index;
}

class Analysis final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDWriteTextAnalysisSource,
                                           IDWriteTextAnalysisSink> {
 public:
  Analysis(std::wstring_view source, std::wstring_view tag)
      : text(source), locale(tag), scripts(source.size()), breaks(source.size()), levels(source.size()) {}

  IFACEMETHODIMP GetTextAtPosition(UINT32 position, WCHAR const** data, UINT32* count) override {
    *count = position < text.size() ? static_cast<UINT32>(text.size()) - position : 0;
    *data = *count ? text.data() + position : nullptr;
    return S_OK;
  }

  IFACEMETHODIMP GetTextBeforePosition(UINT32 position, WCHAR const** data, UINT32* count) override {
    *count = position <= text.size() ? position : 0;
    *data = *count ? text.data() : nullptr;
    return S_OK;
  }

  DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
    return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
  }

  IFACEMETHODIMP GetLocaleName(UINT32 position, UINT32* count, WCHAR const** name) override {
    *count = position < text.size() ? static_cast<UINT32>(text.size()) - position : 0;
    *name = locale.c_str();
    return S_OK;
  }

  IFACEMETHODIMP GetNumberSubstitution(UINT32 position, UINT32* count,
                                       IDWriteNumberSubstitution** substitution) override {
    *count = position < text.size() ? static_cast<UINT32>(text.size()) - position : 0;
    *substitution = nullptr;
    return S_OK;
  }

  IFACEMETHODIMP SetScriptAnalysis(UINT32 position, UINT32 count,
                                   DWRITE_SCRIPT_ANALYSIS const* script) override {
    std::fill_n(scripts.begin() + position, count, *script);
    return S_OK;
  }

  IFACEMETHODIMP SetLineBreakpoints(UINT32 position, UINT32 count,
                                    DWRITE_LINE_BREAKPOINT const* points) override {
    std::copy_n(points, count, breaks.begin() + position);
    return S_OK;
  }

  IFACEMETHODIMP SetBidiLevel(UINT32 position, UINT32 count, UINT8, UINT8 resolved) override {
    std::fill_n(levels.begin() + position, count, resolved);
    return S_OK;
  }

  IFACEMETHODIMP SetNumberSubstitution(UINT32, UINT32, IDWriteNumberSubstitution*) override {
    return S_OK;
  }

  BreakAfter BreakAt(UINT32 end) const {
    if (end == text.size()) return BreakAfter::required;
    const auto after = breaks[end - 1].breakConditionAfter;
    const auto before = breaks[end].breakConditionBefore;
    if (after == DWRITE_BREAK_CONDITION_MUST_BREAK || before == DWRITE_BREAK_CONDITION_MUST_BREAK) {
      return BreakAfter::required;
    }
    if (after == DWRITE_BREAK_CONDITION_MAY_NOT_BREAK || before == DWRITE_BREAK_CONDITION_MAY_NOT_BREAK) {
      return BreakAfter::prohibited;
    }
    return after == DWRITE_BREAK_CONDITION_CAN_BREAK || before == DWRITE_BREAK_CONDITION_CAN_BREAK
               ? BreakAfter::allowed : BreakAfter::prohibited;
  }

  std::wstring_view text;
  std::wstring locale;
  std::vector<DWRITE_SCRIPT_ANALYSIS> scripts;
  std::vector<DWRITE_LINE_BREAKPOINT> breaks;
  std::vector<UINT8> levels;
};

} // namespace

bool IsValidLine(std::string_view utf8) {
  return HasValidLineSize(utf8) && (utf8.empty() || Utf16Length(utf8) > 0);
}

struct DirectWriteFace::Impl {
  ComPtr<IDWriteFontFace> face;
  ComPtr<IDWriteTextAnalyzer> analyzer;
  DWRITE_FONT_METRICS metrics{};
};

std::unique_ptr<DirectWriteFace> DirectWriteFace::Open(const std::filesystem::path& font_path,
                                                       std::uint32_t face_index) {
  if (font_path.empty()) return nullptr;
  ComPtr<IDWriteFactory> factory;
  if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(factory.GetAddressOf())))) return nullptr;
  ComPtr<IDWriteFontFile> file;
  if (FAILED(factory->CreateFontFileReference(font_path.c_str(), nullptr, &file))) return nullptr;
  BOOL supported = FALSE;
  DWRITE_FONT_FILE_TYPE file_type{};
  DWRITE_FONT_FACE_TYPE face_type{};
  UINT32 count = 0;
  if (FAILED(file->Analyze(&supported, &file_type, &face_type, &count)) || !supported || face_index >= count) {
    return nullptr;
  }
  IDWriteFontFile* files[]{file.Get()};
  auto impl = std::make_unique<Impl>();
  if (FAILED(factory->CreateFontFace(face_type, 1, files, face_index, DWRITE_FONT_SIMULATIONS_NONE, &impl->face)) ||
      FAILED(factory->CreateTextAnalyzer(&impl->analyzer))) return nullptr;
  impl->face->GetMetrics(&impl->metrics);
  if (impl->metrics.designUnitsPerEm == 0) return nullptr;
  return std::unique_ptr<DirectWriteFace>(new DirectWriteFace(std::move(impl)));
}

DirectWriteFace::DirectWriteFace(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
DirectWriteFace::~DirectWriteFace() = default;

std::uint16_t DirectWriteFace::UnitsPerEm() const { return impl_->metrics.designUnitsPerEm; }
std::uint16_t DirectWriteFace::GlyphCount() const { return impl_->face->GetGlyphCount(); }

std::vector<std::uint16_t> DirectWriteFace::NominalGlyphs(std::span<const std::uint32_t> codepoints) const {
  if (codepoints.size() > std::numeric_limits<UINT32>::max()) return {};
  std::vector<std::uint16_t> result(codepoints.size());
  if (!codepoints.empty() && FAILED(impl_->face->GetGlyphIndices(
          codepoints.data(), static_cast<UINT32>(codepoints.size()), result.data()))) return {};
  return result;
}

std::optional<ShapedText> DirectWriteFace::Shape(std::string_view utf8, float em_size,
                                                std::wstring_view locale) const {
  if (!std::isfinite(em_size) || em_size <= 0 || locale.empty()) {
    return std::nullopt;
  }
  const auto index = IndexUtf8(utf8);
  if (!index) return std::nullopt;
  ShapedText shaped;
  if (index->utf16.empty()) return shaped;
  const auto analysis = Make<Analysis>(index->utf16, locale);
  if (!analysis) return std::nullopt;
  const auto length = static_cast<UINT32>(index->utf16.size());
  const auto& analyzer = impl_->analyzer;
  if (FAILED(analyzer->AnalyzeScript(analysis.Get(), 0, length, analysis.Get())) ||
      FAILED(analyzer->AnalyzeBidi(analysis.Get(), 0, length, analysis.Get())) ||
      FAILED(analyzer->AnalyzeLineBreakpoints(analysis.Get(), 0, length, analysis.Get())) ||
      std::ranges::any_of(analysis->levels, [](UINT8 level) { return level != 0; })) {
    return std::nullopt;
  }

  for (UINT32 start = 0; start < length;) {
    const auto script = analysis->scripts[start];
    UINT32 end = start + 1;
    while (end < length && analysis->scripts[end].script == script.script &&
           analysis->scripts[end].shapes == script.shapes) ++end;
    const UINT32 count = end - start;
    const UINT32 capacity = 3 * count + 16;
    const wchar_t* text = index->utf16.data() + start;
    const wchar_t* tag = analysis->locale.c_str();
    std::vector<UINT16> map(count), ids(capacity);
    std::vector<DWRITE_SHAPING_TEXT_PROPERTIES> text_props(count);
    std::vector<DWRITE_SHAPING_GLYPH_PROPERTIES> glyph_props(capacity);
    UINT32 glyph_count = 0;
    if (FAILED(analyzer->GetGlyphs(text, count, impl_->face.Get(), FALSE, FALSE, &script, tag, nullptr,
                                   nullptr, nullptr, 0, capacity, map.data(), text_props.data(),
                                   ids.data(), glyph_props.data(), &glyph_count)) ||
        glyph_count == 0 || glyph_count > capacity) return std::nullopt;
    if (std::ranges::find(ids.begin(), ids.begin() + glyph_count, 0) != ids.begin() + glyph_count) {
      return std::nullopt;
    }
    std::vector<float> advances(glyph_count);
    std::vector<DWRITE_GLYPH_OFFSET> offsets(glyph_count);
    if (FAILED(analyzer->GetGlyphPlacements(text, map.data(), text_props.data(), count, ids.data(),
                                            glyph_props.data(), glyph_count, impl_->face.Get(), em_size,
                                            FALSE, FALSE, &script, tag, nullptr, nullptr, 0,
                                            advances.data(), offsets.data()))) return std::nullopt;

    const std::size_t first_glyph = shaped.glyphs.size();
    for (UINT32 g = 0; g < glyph_count; ++g) {
      if (!std::isfinite(advances[g]) || advances[g] < 0 || !std::isfinite(offsets[g].advanceOffset) ||
          !std::isfinite(offsets[g].ascenderOffset)) return std::nullopt;
      shaped.glyphs.push_back({ids[g], advances[g], offsets[g].advanceOffset, -offsets[g].ascenderOffset});
    }
    if (map.front() != 0) return std::nullopt;
    for (UINT32 cp = 0; cp < count;) {
      UINT32 next = cp + 1;
      while (next < count && map[next] == map[cp]) ++next;
      const UINT32 g_end = next < count ? map[next] : glyph_count;
      const auto lo = index->utf8_at_utf16[start + cp], hi = index->utf8_at_utf16[start + next];
      if (g_end <= map[cp] || g_end > glyph_count || lo == kInteriorSurrogate || hi == kInteriorSurrogate) {
        return std::nullopt;
      }
      const float begin_pen = shaped.advance;
      for (UINT32 g = map[cp]; g < g_end; ++g) shaped.advance += advances[g];
      shaped.clusters.push_back({lo, hi, first_glyph + map[cp], first_glyph + g_end,
                                 begin_pen, shaped.advance, analysis->BreakAt(start + next)});
      cp = next;
    }
    start = end;
  }
  return shaped;
}

} // namespace leisure::detail::windows_text
