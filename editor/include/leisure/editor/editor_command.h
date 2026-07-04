#pragma once

#include <string>
#include <vector>

#include <leisure/editor/editor_document.h>

namespace leisure::editor {

struct EditorStateSnapshot {
    EditorDocument document;
    EditorEntityId selected_entity_id;
};

class EditorCommandStack {
public:
    void Clear();

    bool CanUndo() const { return !undo_stack_.empty(); }
    bool CanRedo() const { return !redo_stack_.empty(); }

    void Push(std::string name, EditorStateSnapshot before,
              EditorStateSnapshot after);
    void PushOrMerge(std::string name, std::string merge_key,
                     EditorStateSnapshot before,
                     EditorStateSnapshot after);
    bool Undo(EditorDocument* document, EditorEntityId* selected_entity_id);
    bool Redo(EditorDocument* document, EditorEntityId* selected_entity_id);

    const std::string& GetUndoName() const;
    const std::string& GetRedoName() const;

private:
    struct Command {
        std::string name;
        std::string merge_key;
        EditorStateSnapshot before;
        EditorStateSnapshot after;
    };

    std::vector<Command> undo_stack_;
    std::vector<Command> redo_stack_;
};

}  // namespace leisure::editor
