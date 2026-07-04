#include <leisure/editor/editor_command.h>

#include <utility>

namespace leisure::editor {
namespace {

const std::string kEmptyCommandName;

void RestoreSnapshot(const EditorStateSnapshot& snapshot,
                     EditorDocument* document,
                     EditorEntityId* selected_entity_id) {
    if (document) {
        *document = snapshot.document;
    }
    if (selected_entity_id) {
        *selected_entity_id = snapshot.selected_entity_id;
    }
}

}  // namespace

void EditorCommandStack::Clear() {
    undo_stack_.clear();
    redo_stack_.clear();
}

void EditorCommandStack::Push(
    std::string name, EditorStateSnapshot before,
    EditorStateSnapshot after) {
    undo_stack_.push_back(Command{
        .name = std::move(name),
        .merge_key = {},
        .before = std::move(before),
        .after = std::move(after),
    });
    redo_stack_.clear();
}

void EditorCommandStack::PushOrMerge(
    std::string name, std::string merge_key,
    EditorStateSnapshot before, EditorStateSnapshot after) {
    if (merge_key.empty()) {
        Push(std::move(name), std::move(before), std::move(after));
        return;
    }

    if (!undo_stack_.empty() &&
        undo_stack_.back().merge_key == merge_key) {
        undo_stack_.back().name = std::move(name);
        undo_stack_.back().after = std::move(after);
        redo_stack_.clear();
        return;
    }

    undo_stack_.push_back(Command{
        .name = std::move(name),
        .merge_key = std::move(merge_key),
        .before = std::move(before),
        .after = std::move(after),
    });
    redo_stack_.clear();
}

bool EditorCommandStack::Undo(
    EditorDocument* document, EditorEntityId* selected_entity_id) {
    if (undo_stack_.empty()) {
        return false;
    }
    Command command = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    RestoreSnapshot(command.before, document, selected_entity_id);
    redo_stack_.push_back(std::move(command));
    return true;
}

bool EditorCommandStack::Redo(
    EditorDocument* document, EditorEntityId* selected_entity_id) {
    if (redo_stack_.empty()) {
        return false;
    }
    Command command = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    RestoreSnapshot(command.after, document, selected_entity_id);
    undo_stack_.push_back(std::move(command));
    return true;
}

const std::string& EditorCommandStack::GetUndoName() const {
    return undo_stack_.empty() ? kEmptyCommandName : undo_stack_.back().name;
}

const std::string& EditorCommandStack::GetRedoName() const {
    return redo_stack_.empty() ? kEmptyCommandName : redo_stack_.back().name;
}

}  // namespace leisure::editor
