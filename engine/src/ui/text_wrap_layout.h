#pragma once

#include <algorithm>
#include <limits>
#include <string_view>
#include <vector>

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

}  // namespace leisure::detail
