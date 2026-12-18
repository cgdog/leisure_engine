#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <vector>

#include <leisure/ui/overlay_ui.h>

namespace leisure::detail {

inline bool IsTextBreakSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

inline size_t NextTextUtf8Boundary(std::string_view text, size_t index) {
    if (index >= text.size()) return text.size();
    const auto first = static_cast<unsigned char>(text[index]);
    size_t length = 1;
    if ((first & 0xE0) == 0xC0) length = 2;
    else if ((first & 0xF0) == 0xE0) length = 3;
    else if ((first & 0xF8) == 0xF0) length = 4;
    return std::min(text.size(), index + length);
}

// Views refer to text. Explicit newlines (including empty lines) survive;
// soft breaks prefer ASCII whitespace, then whole UTF-8 codepoints. One glyph
// wider than the available width occupies its own line; it is never split.
template <class MeasureWidth>
std::vector<std::string_view> WrapTextLines(
    std::string_view text, float max_width, const MeasureWidth& measure_width) {
    std::vector<std::string_view> lines;
    if (text.empty()) return lines;
    // Preserve the existing immediate-mode unconstrained-width contract.
    if (max_width <= 0.0f) return {text};

    constexpr size_t kNoBreak = std::numeric_limits<size_t>::max();
    size_t line_start = 0, index = 0;
    size_t last_break = kNoBreak, last_break_next = kNoBreak;
    auto push_line = [&](size_t start, size_t end) {
        while (end > start && IsTextBreakSpace(text[end - 1])) --end;
        lines.push_back(text.substr(start, end - start));
    };
    auto reset_breaks = [&]() { last_break = last_break_next = kNoBreak; };
    while (index < text.size()) {
        if (text[index] == '\n') {
            push_line(line_start, index);
            line_start = ++index;
            reset_breaks();
            continue;
        }
        const size_t next = NextTextUtf8Boundary(text, index);
        if (IsTextBreakSpace(text[index])) {
            last_break = index;
            last_break_next = next;
        }
        if (measure_width(text.substr(line_start, next - line_start)) > max_width) {
            if (last_break != kNoBreak && last_break > line_start) {
                push_line(line_start, last_break);
                line_start = last_break_next;
                while (line_start < text.size() && IsTextBreakSpace(text[line_start])) ++line_start;
                index = line_start;
            } else if (index == line_start) {
                // Keep the oversized codepoint pending until the next break
                // or end. Emitting it now would add a spurious blank line if
                // the next byte is an explicit newline.
                index = next;
            } else {
                push_line(line_start, index);
                line_start = index;
            }
            reset_breaks();
            continue;
        }
        index = next;
    }
    if (line_start < text.size() || text.back() == '\n') push_line(line_start, text.size());
    return lines;
}

inline bool IsUsableShapedLine(
    std::string_view text, const OverlayShapedLine& line) {
    size_t offset = 0;
    float pen = 0.0f;
    for (const auto& cluster : line.clusters) {
        if (cluster.utf8_begin != offset || cluster.utf8_end <= offset ||
            cluster.utf8_end > text.size() ||
            (cluster.utf8_end < text.size() &&
                (static_cast<unsigned char>(text[cluster.utf8_end]) & 0xc0u) == 0x80u) ||
            !std::isfinite(cluster.x_begin) || !std::isfinite(cluster.x_end) ||
            cluster.x_begin < pen || cluster.x_end < cluster.x_begin) {
            return false;
        }
        offset = cluster.utf8_end;
        pen = cluster.x_end;
    }
    return offset == text.size() && std::isfinite(line.advance) &&
        line.advance >= pen;
}

inline void WrapShapedParagraph(
    std::string_view text, float max_width,
    const OverlayShapedLine& shape, std::vector<std::string_view>& lines) {
    const auto& clusters = shape.clusters;
    const auto is_space = [&](size_t index) {
        const auto& cluster = clusters[index];
        return std::ranges::all_of(text.substr(cluster.utf8_begin,
            cluster.utf8_end - cluster.utf8_begin), IsTextBreakSpace);
    };
    for (size_t start = 0; start < clusters.size();) {
        size_t end = start;
        size_t preferred = start;
        while (end < clusters.size()) {
            if (is_space(end) && end > start) preferred = end;
            const auto& cluster = clusters[end];
            if (cluster.x_end - clusters[start].x_begin > max_width) break;
            ++end;
            if (cluster.break_after) preferred = end;
        }
        if (end < clusters.size() && preferred > start) end = preferred;
        // Put an overwide cluster on its own line.
        end = std::max(end, start + 1);
        const size_t begin_byte = clusters[start].utf8_begin;
        size_t visible_end = end;
        while (visible_end > start && is_space(visible_end - 1)) --visible_end;
        const size_t end_byte = visible_end == start ? begin_byte :
            clusters[visible_end - 1].utf8_end;
        lines.push_back(text.substr(begin_byte, end_byte - begin_byte));
        start = end;
        while (start < clusters.size() && is_space(start)) ++start;
    }
}

// The optional provider operates on whole paragraphs, preserving the script's
// word breaks and cluster advances. An unsupported paragraph uses the codepoint
// wrapper above without changing its break rules.
template <class MeasureWidth, class MeasureShapedLine>
std::vector<std::string_view> WrapTextLines(
    std::string_view text, float max_width, const MeasureWidth& measure_width,
    const MeasureShapedLine& measure_shaped_line) {
    std::vector<std::string_view> lines;
    if (text.empty()) return lines;
    if (max_width <= 0.0f) return {text};

    for (;;) {
        const size_t newline = text.find('\n');
        const auto paragraph = text.substr(0, newline);
        if (paragraph.empty()) {
            lines.push_back(paragraph);
        } else if (const auto shape = measure_shaped_line(paragraph);
                   shape && IsUsableShapedLine(paragraph, *shape)) {
            WrapShapedParagraph(paragraph, max_width, *shape, lines);
        } else {
            const auto fallback = WrapTextLines(paragraph, max_width, measure_width);
            lines.insert(lines.end(), fallback.begin(), fallback.end());
        }
        if (newline == std::string_view::npos) return lines;
        text.remove_prefix(newline + 1);
    }
}

}  // namespace leisure::detail
