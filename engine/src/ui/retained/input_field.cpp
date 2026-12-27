#include <algorithm>
#include <utility>

#include "../text_wrap_layout.h"
#include "input_field.h"
#include "utf8.h"

namespace leisure {

using retained::ClampInputBoundary;
using retained::ClampUtf8Boundary;
using retained::ClusterAt;
using retained::GetInputSelection;
using retained::InputSelectionRange;
using retained::MeasureInputLine;
using retained::NextUtf8Boundary;
using retained::PreviousUtf8Boundary;
using retained::ClearInputComposition;
using retained::SanitizeUtf8;
using retained::SetInputCaret;
using retained::TextStyleFromResolved;

std::optional<OverlayShapedLine> retained::MeasureInputLine(
    std::string_view text, const OverlayTextStyle& style,
    const OverlayShapedLineMeasure& measure) {
    if (!measure || text.empty() || text.find('\n') != text.npos) {
        return std::nullopt;
    }
    auto shaped = measure(text, style);
    if (shaped && !detail::IsUsableShapedLine(text, *shaped)) shaped.reset();
    return shaped;
}

const OverlayTextCluster* retained::ClusterAt(
    const OverlayShapedLine& shaped, size_t byte_index) {
    const auto cluster = std::ranges::upper_bound(
        shaped.clusters, byte_index, {}, &OverlayTextCluster::utf8_end);
    return cluster == shaped.clusters.end() ? nullptr : &*cluster;
}

size_t retained::ClampInputBoundary(
    std::string_view text, size_t index,
    const std::optional<OverlayShapedLine>& shaped, bool trailing) {
    if (shaped) {
        if (const auto* cluster = ClusterAt(*shaped, index)) {
            if (index != cluster->utf8_begin) {
                return trailing ? cluster->utf8_end : cluster->utf8_begin;
            }
        }
    }
    return ClampUtf8Boundary(text, index);
}

static size_t AdjacentInputBoundary(
    std::string_view text, size_t index,
    const std::optional<OverlayShapedLine>& shaped, bool forward) {
    if (!shaped) {
        return forward ? NextUtf8Boundary(text, index)
                       : PreviousUtf8Boundary(text, index);
    }
    if (!forward && index == 0) return 0;
    if (const auto* cluster = ClusterAt(*shaped, forward ? index : index - 1)) {
        return forward ? cluster->utf8_end : cluster->utf8_begin;
    }
    return text.size();
}

static void NormalizeInputBoundaries(
    InputFieldData& input, const std::optional<OverlayShapedLine>& shaped,
    bool after_edit = false) {
    const size_t caret = input.caret_byte_index;
    const size_t anchor = input.selection_anchor_byte_index;
    const bool selected = input.has_selection && caret != anchor;
    input.caret_byte_index = ClampInputBoundary(
        input.text, caret, shaped, selected ? caret > anchor : after_edit);
    input.selection_anchor_byte_index = ClampInputBoundary(
        input.text, anchor, shaped, selected ? anchor > caret : after_edit);
}

static bool DeleteAdjacentInputCluster(
    InputFieldData& input, const std::optional<OverlayShapedLine>& shaped,
    bool forward) {
    const size_t caret = input.caret_byte_index;
    const size_t adjacent = AdjacentInputBoundary(input.text, caret, shaped, forward);
    const size_t start = std::min(caret, adjacent);
    const size_t end = std::max(caret, adjacent);
    if (start == end) return false;
    input.text.erase(start, end - start);
    input.caret_byte_index = start;
    return true;
}

InputSelectionRange retained::GetInputSelection(const InputFieldData& input) {
    const size_t caret =
        ClampUtf8Boundary(input.text, input.caret_byte_index);
    const size_t anchor =
        ClampUtf8Boundary(input.text, input.selection_anchor_byte_index);
    InputSelectionRange range;
    range.start = std::min(caret, anchor);
    range.end = std::max(caret, anchor);
    range.active = input.has_selection && range.start < range.end;
    return range;
}

static void ClearInputSelection(InputFieldData& input) {
    input.has_selection = false;
    input.selection_anchor_byte_index = input.caret_byte_index;
}

void retained::ClearInputComposition(InputFieldData& input) {
    input.composing = false;
    input.composition_text.clear();
    input.composition_anchor_byte_index =
        ClampUtf8Boundary(input.text, input.caret_byte_index);
}

void retained::SetInputCaret(InputFieldData& input, size_t caret, bool extend_selection) {
    const size_t old_caret =
        ClampUtf8Boundary(input.text, input.caret_byte_index);
    caret = ClampUtf8Boundary(input.text, caret);
    if (extend_selection) {
        if (!input.has_selection) {
            input.selection_anchor_byte_index = old_caret;
        }
        input.has_selection = input.selection_anchor_byte_index != caret;
    } else {
        input.has_selection = false;
        input.selection_anchor_byte_index = caret;
    }
    input.caret_byte_index = caret;
}

static bool DeleteInputSelection(InputFieldData& input) {
    const InputSelectionRange range = GetInputSelection(input);
    if (!range.active) {
        return false;
    }
    input.text.erase(range.start, range.end - range.start);
    input.caret_byte_index = range.start;
    ClearInputSelection(input);
    return true;
}

static std::string GetInputSelectionText(const InputFieldData& input) {
    const InputSelectionRange range = GetInputSelection(input);
    if (!range.active) {
        return {};
    }
    return input.text.substr(range.start, range.end - range.start);
}

static void SelectAllInputText(InputFieldData& input) {
    input.caret_byte_index = input.text.size();
    input.selection_anchor_byte_index = 0;
    input.has_selection = !input.text.empty();
}

static bool InsertInputText(InputFieldData& input, std::string_view text) {
    const std::string sanitized = SanitizeUtf8(text);
    // Empty/unavailable clipboard contents do not replace a selection with
    // nothing. Keep both the text and selection ready for a later valid paste.
    if (sanitized.empty()) return false;
    DeleteInputSelection(input);
    input.text.insert(input.caret_byte_index, sanitized);
    input.caret_byte_index += sanitized.size();
    ClearInputSelection(input);
    return true;
}

std::string retained::BuildInputDisplayText(const InputFieldData& input, size_t anchor) {
    if (!input.composing || input.composition_text.empty()) {
        return input.text;
    }
    std::string display;
    display.reserve(input.text.size() + input.composition_text.size());
    display.append(input.text.data(), anchor);
    display.append(input.composition_text);
    display.append(input.text.data() + anchor, input.text.size() - anchor);
    return display;
}

static bool IsPrimaryShortcut(InputModifierMask modifiers) {
    return (modifiers & (ToMask(InputModifier::Control) |
                         ToMask(InputModifier::Super))) != 0;
}

void UiContext::SetClipboardCallbacks(
    std::function<std::string()> read,
    std::function<void(std::string_view)> write) {
    read_clipboard_ = std::move(read);
    write_clipboard_ = std::move(write);
}

std::string UiContext::ReadClipboardText() const {
    return read_clipboard_ ? read_clipboard_() : fallback_clipboard_;
}

void UiContext::WriteClipboardText(std::string_view text) {
    fallback_clipboard_ = std::string(text);
    if (write_clipboard_) {
        write_clipboard_(text);
    }
}

bool UiContext::ApplyInputFieldClipboardShortcut(KeyCode key,
                                                 InputFieldData* input,
                                                 bool primary_shortcut,
                                                 bool* text_changed) {
    bool shortcut_consumed = false;
    switch (key) {
        case KeyCode::A:
            if (primary_shortcut) {
                SelectAllInputText(*input);
                shortcut_consumed = true;
            }
            break;
        case KeyCode::C:
            if (primary_shortcut) {
                const std::string selected = GetInputSelectionText(*input);
                if (!selected.empty()) {
                    WriteClipboardText(selected);
                }
                shortcut_consumed = true;
            }
            break;
        case KeyCode::X:
            if (primary_shortcut) {
                const std::string selected = GetInputSelectionText(*input);
                if (!selected.empty()) {
                    WriteClipboardText(selected);
                }
                *text_changed = DeleteInputSelection(*input);
                    shortcut_consumed = true;
            }
            break;
        case KeyCode::V:
            if (primary_shortcut) {
                *text_changed = InsertInputText(*input, ReadClipboardText());
                    shortcut_consumed = true;
            }
            break;
        default:
            break;
    }
    return shortcut_consumed;
}

static bool ApplyInputFieldNavigationKey(
    KeyCode key, InputFieldData* input,
    const std::optional<OverlayShapedLine>& shaped, bool extend_selection,
    const InputSelectionRange& before_selection) {
    switch (key) {
        case KeyCode::Left: {
            const size_t next = before_selection.active && !extend_selection
                ? before_selection.start
                : AdjacentInputBoundary(input->text, input->caret_byte_index, shaped, false);
            SetInputCaret(*input, next, extend_selection);
            break;
        }
        case KeyCode::Right: {
            const size_t next = before_selection.active && !extend_selection
                ? before_selection.end
                : AdjacentInputBoundary(input->text, input->caret_byte_index, shaped, true);
            SetInputCaret(*input, next, extend_selection);
            break;
        }
        case KeyCode::Home:
            SetInputCaret(*input, 0, extend_selection);
            break;
        case KeyCode::End:
            SetInputCaret(*input, input->text.size(), extend_selection);
            break;
        default:
            return false;
    }
    return true;
}

static bool ApplyInputFieldEditKey(
    KeyCode key, InputFieldData* input,
    const std::optional<OverlayShapedLine>& shaped, bool* text_changed) {
    switch (key) {
        case KeyCode::Backspace:
            *text_changed = DeleteInputSelection(*input) ||
                           DeleteAdjacentInputCluster(*input, shaped, false);
            break;
        case KeyCode::Delete:
            *text_changed = DeleteInputSelection(*input) ||
                           DeleteAdjacentInputCluster(*input, shaped, true);
            break;
        default:
            return false;
    }
    return true;
}

bool UiContext::HandleFocusedInputFieldKey(const UiKeyEvent& key) {
    UiNode* node = tree_.Get(focused_);
    auto* input = node ? std::get_if<InputFieldData>(&node->data) : nullptr;
    if (!input) {
        return false;
    }

    bool text_changed = false;
    bool caret_changed = false;
    bool shortcut_consumed = false;
    const bool extend_selection =
        (key.modifiers & ToMask(InputModifier::Shift)) != 0;
    const auto style = TextStyleFromResolved(node->resolved_style);
    const auto shaped = MeasureInputLine(input->text, style, measure_shaped_line_);
    NormalizeInputBoundaries(*input, shaped);
    const size_t before_caret = input->caret_byte_index;
    const InputSelectionRange before_selection = GetInputSelection(*input);
    const bool primary_shortcut = IsPrimaryShortcut(key.modifiers);
    shortcut_consumed = ApplyInputFieldClipboardShortcut(
        key.key, input, primary_shortcut, &text_changed);
    caret_changed = text_changed;
    if (!shortcut_consumed) {
        if (ApplyInputFieldNavigationKey(key.key, input, shaped,
                                         extend_selection, before_selection)) {
        } else if (ApplyInputFieldEditKey(key.key, input, shaped,
                                          &text_changed)) {
            caret_changed = text_changed;
        } else if (key.key == KeyCode::Enter) {
            CommitTwoWayBinding(
                focused_, UiProperty::Text, std::string(input->text),
                BindingUpdateSourceTrigger::OnCommit);
        }
    }

    if (text_changed) {
        NormalizeInputBoundaries(
            *input, MeasureInputLine(input->text, style, measure_shaped_line_), true);
        ClearInputSelection(*input);
    }
    const InputSelectionRange after_selection = GetInputSelection(*input);
    caret_changed = caret_changed || before_caret != input->caret_byte_index ||
                    before_selection.active != after_selection.active ||
                    before_selection.start != after_selection.start ||
                    before_selection.end != after_selection.end;
    if (text_changed || caret_changed) {
        tree_.MarkDirty(
            focused_, DirtyFlags::Text | DirtyFlags::Layout |
                          DirtyFlags::Paint);
        layout_dirty_ = layout_dirty_ || text_changed;
        paint_dirty_ = true;
    }
    if (text_changed) {
        CommitTwoWayBinding(
            focused_, UiProperty::Text, std::string(input->text));
    }
    return text_changed || caret_changed || shortcut_consumed ||
           key.key == KeyCode::Enter;
}

void UiContext::ProcessTextEvents(
    std::span<const std::string> events, UiInputResult* output) {
    UiInputResult& result = *output;
    if (!events.empty() && tree_.IsAlive(focused_)) {
        if (UiNode* node = tree_.Get(focused_)) {
            if (auto* input_field =
                    std::get_if<InputFieldData>(&node->data)) {
                const auto style = TextStyleFromResolved(node->resolved_style);
                NormalizeInputBoundaries(*input_field,
                    MeasureInputLine(input_field->text, style, measure_shaped_line_));
                ClearInputComposition(*input_field);
                bool text_changed = DeleteInputSelection(*input_field);
                for (const std::string& text : events) {
                    const std::string sanitized = SanitizeUtf8(text);
                    if (sanitized.empty()) {
                        continue;
                    }
                    input_field->text.insert(
                        input_field->caret_byte_index, sanitized);
                    input_field->caret_byte_index += sanitized.size();
                    text_changed = true;
                }
                ClearInputSelection(*input_field);
                if (text_changed) {
                    NormalizeInputBoundaries(*input_field, MeasureInputLine(
                        input_field->text, style, measure_shaped_line_), true);
                    ClearInputSelection(*input_field);
                    tree_.MarkDirty(
                        focused_, DirtyFlags::Text | DirtyFlags::Layout |
                                      DirtyFlags::Paint);
                    layout_dirty_ = true;
                    paint_dirty_ = true;
                    result.keyboard_consumed = true;
                    CommitTwoWayBinding(
                        focused_, UiProperty::Text,
                        std::string(input_field->text));
                }
            }
        }
    }
}

bool UiContext::ApplyTextCompositionUpdate(
    InputFieldData* input_field, const UiTextCompositionEvent& composition) {
    bool composition_changed = false;
    const std::string sanitized =
        SanitizeUtf8(composition.utf8);
    if (sanitized.empty()) {
        if (input_field->composing ||
            !input_field->composition_text.empty()) {
            ClearInputComposition(*input_field);
            composition_changed = true;
        }
    } else {
        if (!input_field->composing) {
            input_field->composition_anchor_byte_index =
                input_field->caret_byte_index;
        }
        if (!input_field->composing ||
            input_field->composition_text !=
                sanitized) {
            input_field->composition_text = sanitized;
            input_field->composing = true;
            composition_changed = true;
        }
    }
    return composition_changed;
}

bool UiContext::ApplyTextCompositionCommit(
    InputFieldData* input_field, const UiTextCompositionEvent& composition,
    const UiNode& node, bool* text_changed) {
    bool composition_changed = false;
    const auto style = TextStyleFromResolved(node.resolved_style);
    std::string committed =
        SanitizeUtf8(composition.utf8);
    if (committed.empty() &&
        input_field->composing) {
        committed = input_field->composition_text;
    }
    if (input_field->composing &&
        !input_field->has_selection) {
        SetInputCaret(
            *input_field,
            input_field
                ->composition_anchor_byte_index,
            false);
    }
    if (InsertInputText(*input_field, committed)) {
        NormalizeInputBoundaries(*input_field, MeasureInputLine(
            input_field->text, style, measure_shaped_line_), true);
        ClearInputSelection(*input_field);
        *text_changed = true;
    }
    if (input_field->composing ||
        !input_field->composition_text.empty()) {
        composition_changed = true;
    }
    ClearInputComposition(*input_field);
    return composition_changed;
}

void UiContext::FinishTextComposition(InputFieldData* input_field,
                                      bool text_changed,
                                      bool composition_changed) {
    if (text_changed || composition_changed) {
        tree_.MarkDirty(
            focused_,
            DirtyFlags::Text | DirtyFlags::Layout |
                DirtyFlags::Paint);
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
    if (text_changed) {
        CommitTwoWayBinding(
            focused_, UiProperty::Text,
            std::string(input_field->text));
    }
}

void UiContext::ProcessTextCompositionEvents(
    std::span<const UiTextCompositionEvent> events,
    UiInputResult* output) {
    UiInputResult& result = *output;
    if (!events.empty() && tree_.IsAlive(focused_)) {
        if (UiNode* node = tree_.Get(focused_)) {
            if (auto* input_field =
                    std::get_if<InputFieldData>(&node->data)) {
                bool text_changed = false;
                bool composition_changed = false;
                const auto style = TextStyleFromResolved(node->resolved_style);
                const auto initial_shape =
                    MeasureInputLine(input_field->text, style, measure_shaped_line_);
                NormalizeInputBoundaries(*input_field, initial_shape);
                input_field->composition_anchor_byte_index =
                    ClampInputBoundary(
                        input_field->text,
                        input_field->composition_anchor_byte_index,
                        initial_shape);
                for (const UiTextCompositionEvent& composition : events) {
                    result.keyboard_consumed = true;
                    switch (composition.type) {
                        case UiTextCompositionEventType::Update:
                            if (ApplyTextCompositionUpdate(input_field,
                                                           composition)) {
                                composition_changed = true;
                            }
                            break;
                        case UiTextCompositionEventType::Commit:
                            if (ApplyTextCompositionCommit(
                                    input_field, composition, *node,
                                    &text_changed)) {
                                composition_changed = true;
                            }
                            break;
                        case UiTextCompositionEventType::Cancel:
                            if (input_field->composing ||
                                !input_field->composition_text.empty()) {
                                ClearInputComposition(*input_field);
                                composition_changed = true;
                            }
                            break;
                    }
                }
                FinishTextComposition(input_field, text_changed,
                                      composition_changed);
            }
        }
    }
}


}  // namespace leisure
