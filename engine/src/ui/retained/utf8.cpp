#include <algorithm>

#include "utf8.h"

namespace leisure {

static bool IsUtf8ContinuationByte(char value) {
    return (static_cast<unsigned char>(value) & 0xC0u) == 0x80u;
}

static void AppendUtf8Replacement(std::string& out) {
    out.push_back(static_cast<char>(0xEFu));
    out.push_back(static_cast<char>(0xBFu));
    out.push_back(static_cast<char>(0xBDu));
}

static bool IsValidUtf8TailByte(std::string_view text, size_t index) {
    return index < text.size() && IsUtf8ContinuationByte(text[index]);
}

static bool DecodeValidUtf8Codepoint(std::string_view text, size_t index,
                              size_t* next_index) {
    if (index >= text.size()) {
        return false;
    }
    const auto byte0 = static_cast<unsigned char>(text[index]);
    if (byte0 <= 0x7Fu) {
        *next_index = index + 1;
        return true;
    }
    if (byte0 >= 0xC2u && byte0 <= 0xDFu) {
        if (!IsValidUtf8TailByte(text, index + 1)) {
            return false;
        }
        *next_index = index + 2;
        return true;
    }
    if (byte0 == 0xE0u) {
        if (index + 2 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0xA0u || byte1 > 0xBFu ||
            !IsUtf8ContinuationByte(text[index + 2])) {
            return false;
        }
        *next_index = index + 3;
        return true;
    }
    if ((byte0 >= 0xE1u && byte0 <= 0xECu) ||
        (byte0 >= 0xEEu && byte0 <= 0xEFu)) {
        if (!IsValidUtf8TailByte(text, index + 1) ||
            !IsValidUtf8TailByte(text, index + 2)) {
            return false;
        }
        *next_index = index + 3;
        return true;
    }
    if (byte0 == 0xEDu) {
        if (index + 2 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0x80u || byte1 > 0x9Fu ||
            !IsUtf8ContinuationByte(text[index + 2])) {
            return false;
        }
        *next_index = index + 3;
        return true;
    }
    if (byte0 == 0xF0u) {
        if (index + 3 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0x90u || byte1 > 0xBFu ||
            !IsUtf8ContinuationByte(text[index + 2]) ||
            !IsUtf8ContinuationByte(text[index + 3])) {
            return false;
        }
        *next_index = index + 4;
        return true;
    }
    if (byte0 >= 0xF1u && byte0 <= 0xF3u) {
        if (!IsValidUtf8TailByte(text, index + 1) ||
            !IsValidUtf8TailByte(text, index + 2) ||
            !IsValidUtf8TailByte(text, index + 3)) {
            return false;
        }
        *next_index = index + 4;
        return true;
    }
    if (byte0 == 0xF4u) {
        if (index + 3 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0x80u || byte1 > 0x8Fu ||
            !IsUtf8ContinuationByte(text[index + 2]) ||
            !IsUtf8ContinuationByte(text[index + 3])) {
            return false;
        }
        *next_index = index + 4;
        return true;
    }
    return false;
}

std::string retained::SanitizeUtf8(std::string_view text, bool* repaired) {
    std::string out;
    out.reserve(text.size());
    bool changed = false;
    size_t index = 0;
    while (index < text.size()) {
        size_t next = index;
        if (DecodeValidUtf8Codepoint(text, index, &next)) {
            out.append(text.substr(index, next - index));
            index = next;
            continue;
        }
        AppendUtf8Replacement(out);
        changed = true;
        ++index;
    }
    if (repaired) {
        *repaired = changed;
    }
    return changed ? out : std::string(text);
}

size_t retained::ClampUtf8Boundary(std::string_view text, size_t index) {
    index = std::min(index, text.size());
    while (index > 0 && index < text.size() &&
           IsUtf8ContinuationByte(text[index])) {
        --index;
    }
    return index;
}

size_t retained::PreviousUtf8Boundary(std::string_view text, size_t index) {
    index = ClampUtf8Boundary(text, index);
    if (index == 0) {
        return 0;
    }
    --index;
    while (index > 0 && IsUtf8ContinuationByte(text[index])) {
        --index;
    }
    return index;
}

size_t retained::NextUtf8Boundary(std::string_view text, size_t index) {
    index = ClampUtf8Boundary(text, index);
    if (index >= text.size()) {
        return text.size();
    }
    ++index;
    while (index < text.size() && IsUtf8ContinuationByte(text[index])) {
        ++index;
    }
    return index;
}

}  // namespace leisure
