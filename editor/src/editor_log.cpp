#include <leisure/editor/editor_log.h>

#include <algorithm>
#include <utility>

namespace leisure::editor {
namespace {

std::string ToLowerASCII(std::string_view text) {
    std::string lowered;
    lowered.reserve(text.size());
    for (const char c : text) {
        if (c >= 'A' && c <= 'Z') {
            lowered.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            lowered.push_back(c);
        }
    }
    return lowered;
}

bool ContainsCaseInsensitive(std::string_view haystack,
                             std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    const std::string lowered_haystack = ToLowerASCII(haystack);
    const std::string lowered_needle = ToLowerASCII(needle);
    return lowered_haystack.find(lowered_needle) != std::string::npos;
}

}  // namespace

EditorLogBuffer::EditorLogBuffer(size_t max_entries)
    : max_entries_(std::max<size_t>(1, max_entries)) {}

void EditorLogBuffer::Add(std::string level, std::string message) {
    entries_.push_back(EditorLogEntry{
        .level = std::move(level),
        .message = std::move(message),
    });
    while (entries_.size() > max_entries_) {
        entries_.erase(entries_.begin());
    }
}

void EditorLogBuffer::Clear() {
    entries_.clear();
}

bool EditorLogLevelEnabled(std::string_view level,
                           const EditorLogFilter& filter) {
    const std::string lowered_level = ToLowerASCII(level);
    if (lowered_level == "info") {
        return filter.show_info;
    }
    if (lowered_level == "warn" || lowered_level == "warning") {
        return filter.show_warn;
    }
    if (lowered_level == "error") {
        return filter.show_error;
    }
    return filter.show_info || filter.show_warn || filter.show_error;
}

bool EditorLogEntryMatchesFilter(const EditorLogEntry& entry,
                                 const EditorLogFilter& filter) {
    if (!EditorLogLevelEnabled(entry.level, filter)) {
        return false;
    }
    if (filter.search_text.empty()) {
        return true;
    }
    return ContainsCaseInsensitive(entry.level, filter.search_text) ||
           ContainsCaseInsensitive(entry.message, filter.search_text);
}

std::vector<const EditorLogEntry*> FilterEditorLogEntries(
    const std::vector<EditorLogEntry>& entries,
    const EditorLogFilter& filter) {
    std::vector<const EditorLogEntry*> filtered_entries;
    filtered_entries.reserve(entries.size());
    for (const EditorLogEntry& entry : entries) {
        if (EditorLogEntryMatchesFilter(entry, filter)) {
            filtered_entries.push_back(&entry);
        }
    }
    return filtered_entries;
}

}  // namespace leisure::editor
