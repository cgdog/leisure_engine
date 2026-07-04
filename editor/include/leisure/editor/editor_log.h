#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace leisure::editor {

struct EditorLogEntry {
    std::string level;
    std::string message;
};

struct EditorLogFilter {
    std::string search_text;
    bool show_info = true;
    bool show_warn = true;
    bool show_error = true;
};

class EditorLogBuffer {
public:
    explicit EditorLogBuffer(size_t max_entries = 256);

    void Add(std::string level, std::string message);
    void Clear();

    [[nodiscard]] const std::vector<EditorLogEntry>& Entries() const {
        return entries_;
    }

    [[nodiscard]] size_t MaxEntries() const {
        return max_entries_;
    }

private:
    size_t max_entries_ = 256;
    std::vector<EditorLogEntry> entries_;
};

[[nodiscard]] bool EditorLogLevelEnabled(std::string_view level,
                                         const EditorLogFilter& filter);

[[nodiscard]] bool EditorLogEntryMatchesFilter(
    const EditorLogEntry& entry,
    const EditorLogFilter& filter);

[[nodiscard]] std::vector<const EditorLogEntry*> FilterEditorLogEntries(
    const std::vector<EditorLogEntry>& entries,
    const EditorLogFilter& filter);

}  // namespace leisure::editor
