#include <leisure/editor/editor_log.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace leisure::editor {
namespace {

std::vector<std::string> Messages(
    const std::vector<const EditorLogEntry*>& entries) {
    std::vector<std::string> messages;
    for (const EditorLogEntry* entry : entries) {
        if (entry) {
            messages.push_back(entry->message);
        }
    }
    return messages;
}

}  // namespace

TEST(EditorLogTest, KeepsMostRecentEntriesWithinCapacity) {
    EditorLogBuffer buffer(3);

    buffer.Add("Info", "one");
    buffer.Add("Warn", "two");
    buffer.Add("Error", "three");
    buffer.Add("Info", "four");

    ASSERT_EQ(buffer.Entries().size(), 3u);
    EXPECT_EQ(buffer.Entries()[0].message, "two");
    EXPECT_EQ(buffer.Entries()[1].message, "three");
    EXPECT_EQ(buffer.Entries()[2].message, "four");
    EXPECT_EQ(buffer.MaxEntries(), 3u);
}

TEST(EditorLogTest, MinimumCapacityIsOne) {
    EditorLogBuffer buffer(0);

    buffer.Add("Info", "one");
    buffer.Add("Info", "two");

    ASSERT_EQ(buffer.Entries().size(), 1u);
    EXPECT_EQ(buffer.Entries()[0].message, "two");
    EXPECT_EQ(buffer.MaxEntries(), 1u);
}

TEST(EditorLogTest, FiltersByLevelToggles) {
    EditorLogBuffer buffer;
    buffer.Add("Info", "loaded");
    buffer.Add("Warn", "missing texture");
    buffer.Add("Error", "failed save");

    EditorLogFilter filter;
    filter.show_info = false;
    filter.show_warn = true;
    filter.show_error = false;

    EXPECT_EQ(Messages(FilterEditorLogEntries(buffer.Entries(), filter)),
              std::vector<std::string>({"missing texture"}));
}

TEST(EditorLogTest, FiltersByCaseInsensitiveSearch) {
    EditorLogBuffer buffer;
    buffer.Add("Info", "Scanned Assets");
    buffer.Add("Warn", "Missing texture");
    buffer.Add("Error", "Failed Save");

    EditorLogFilter filter;
    filter.search_text = "asset";
    EXPECT_EQ(Messages(FilterEditorLogEntries(buffer.Entries(), filter)),
              std::vector<std::string>({"Scanned Assets"}));

    filter.search_text = "ERROR";
    EXPECT_EQ(Messages(FilterEditorLogEntries(buffer.Entries(), filter)),
              std::vector<std::string>({"Failed Save"}));
}

TEST(EditorLogTest, ClearRemovesEntries) {
    EditorLogBuffer buffer;
    buffer.Add("Info", "loaded");

    buffer.Clear();

    EXPECT_TRUE(buffer.Entries().empty());
}

}  // namespace leisure::editor
