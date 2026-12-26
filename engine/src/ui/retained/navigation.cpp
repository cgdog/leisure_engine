#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

#include "input_field.h"
#include "tree.h"

namespace leisure {

using retained::ClearInputComposition;
using retained::IsDescendantOrSelf;
using retained::IsEffectivelyVisibleAndEnabled;

void UiContext::SetFocused(NodeId id) {
    if (!tree_.IsAlive(id) || focused_ == id || !IsAllowedByModal(id)) {
        return;
    }
    ClearFocus();
    focused_ = id;
    tree_.SetState(id, UiStateFlags::Focused, true);
    EnsureFocusedVisible(id);
    UiEvent event{.type = UiEventType::Focus, .target = id};
    DispatchEvent(event);
    style_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::ClearFocus() {
    if (!tree_.IsAlive(focused_)) {
        focused_ = {};
        return;
    }
    NodeId old = focused_;
    if (UiNode* node = tree_.Get(old)) {
        if (auto* input = std::get_if<InputFieldData>(&node->data)) {
            const bool had_composition =
                input->composing || !input->composition_text.empty();
            ClearInputComposition(*input);
            if (had_composition) {
                tree_.MarkDirty(old, DirtyFlags::Text | DirtyFlags::Paint);
            }
            CommitTwoWayBinding(
                old, UiProperty::Text, std::string(input->text),
                BindingUpdateSourceTrigger::OnCommit);
        }
    }
    focused_ = {};
    tree_.SetState(old, UiStateFlags::Focused, false);
    UiEvent event{.type = UiEventType::Blur, .target = old};
    DispatchEvent(event);
    style_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetNavigation(
    NodeId id, const NavigationConfig& navigation) {
    if (UiNode* node = tree_.Get(id)) {
        node->navigation = navigation;
    }
}

const NavigationConfig* UiContext::GetNavigation(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    return node ? &node->navigation : nullptr;
}

NodeId UiContext::GetTopModalRoot() const {
    for (auto it = modal_stack_.rbegin(); it != modal_stack_.rend(); ++it) {
        if (tree_.IsAlive(it->root)) {
            return it->root;
        }
    }
    return {};
}

NodeId UiContext::GetTopModal() const {
    return GetTopModalRoot();
}

bool UiContext::IsAllowedByModal(NodeId id) const {
    const NodeId modal = GetTopModalRoot();
    return !modal.IsValid() || IsDescendantOrSelf(tree_, id, modal);
}

void UiContext::PushModal(NodeId modal_root) {
    if (!tree_.IsAlive(modal_root)) {
        return;
    }
    std::erase_if(modal_stack_, [modal_root](const RuntimeModal& modal) {
        return modal.root == modal_root;
    });
    modal_stack_.push_back(RuntimeModal{
        .root = modal_root,
        .previous_focus = focused_,
    });
    if (tree_.IsAlive(focused_) && !IsAllowedByModal(focused_)) {
        ClearFocus();
    }
}

bool UiContext::PopModal(NodeId modal_root) {
    if (modal_stack_.empty()) {
        return false;
    }
    auto it = modal_stack_.end();
    if (modal_root.IsValid()) {
        it = std::find_if(
            modal_stack_.begin(), modal_stack_.end(),
            [modal_root](const RuntimeModal& modal) {
                return modal.root == modal_root;
            });
        if (it == modal_stack_.end()) {
            return false;
        }
    } else {
        it = modal_stack_.end() - 1;
        while (it != modal_stack_.begin() && !tree_.IsAlive(it->root)) {
            --it;
        }
        if (!tree_.IsAlive(it->root)) {
            modal_stack_.clear();
            return false;
        }
    }

    const RuntimeModal modal = *it;
    modal_stack_.erase(it);
    if (tree_.IsAlive(focused_) &&
        IsDescendantOrSelf(tree_, focused_, modal.root)) {
        ClearFocus();
    }
    if (tree_.IsAlive(modal.previous_focus) &&
        IsAllowedByModal(modal.previous_focus)) {
        SetFocused(modal.previous_focus);
    }
    return true;
}

void UiContext::CollectFocusable(
    NodeId id, std::vector<NodeId>& out) const {
    if (!tree_.IsAlive(id)) {
        return;
    }
    const UiNode& node = tree_.GetChecked(id);
    if (!node.visible || !node.enabled) {
        return;
    }
    if (node.focusable && node.navigation.mode != NavigationMode::None) {
        out.push_back(id);
    }
    for (NodeId child : node.children) {
        CollectFocusable(child, out);
    }
}

NodeId UiContext::ResolveExplicitNavigation(
    NodeId current, NavigationDirection direction) const {
    const UiNode* node = tree_.Get(current);
    if (!node) {
        return {};
    }
    NodeId target = {};
    switch (direction) {
        case NavigationDirection::Up:
            target = node->navigation.up;
            break;
        case NavigationDirection::Down:
            target = node->navigation.down;
            break;
        case NavigationDirection::Left:
            target = node->navigation.left;
            break;
        case NavigationDirection::Right:
            target = node->navigation.right;
            break;
        case NavigationDirection::Next:
            target = node->navigation.next;
            break;
        case NavigationDirection::Previous:
            target = node->navigation.previous;
            break;
        case NavigationDirection::Submit:
        case NavigationDirection::Cancel:
        default:
            return {};
    }
    const UiNode* target_node = tree_.Get(target);
    if (!target_node || !target_node->visible || !target_node->enabled ||
        !target_node->focusable || !IsAllowedByModal(target)) {
        return {};
    }
    return target;
}

NodeId UiContext::ResolveAutomaticNavigation(
    NodeId current, NavigationDirection direction,
    const std::vector<NodeId>& focusables) const {
    if (focusables.empty()) {
        return {};
    }
    if (!tree_.IsAlive(current)) {
        return focusables.front();
    }
    const auto current_it =
        std::find(focusables.begin(), focusables.end(), current);
    if (direction == NavigationDirection::Next ||
        direction == NavigationDirection::Previous) {
        if (current_it == focusables.end()) {
            return focusables.front();
        }
        const ptrdiff_t index =
            std::distance(focusables.begin(), current_it);
        const ptrdiff_t count = static_cast<ptrdiff_t>(focusables.size());
        const ptrdiff_t next = direction == NavigationDirection::Next ?
            (index + 1) % count : (index + count - 1) % count;
        return focusables[static_cast<size_t>(next)];
    }

    Vec2 axis(0.0f);
    switch (direction) {
        case NavigationDirection::Up:
            axis = Vec2(0.0f, -1.0f);
            break;
        case NavigationDirection::Down:
            axis = Vec2(0.0f, 1.0f);
            break;
        case NavigationDirection::Left:
            axis = Vec2(-1.0f, 0.0f);
            break;
        case NavigationDirection::Right:
            axis = Vec2(1.0f, 0.0f);
            break;
        default:
            return {};
    }

    const UIRect current_rect = tree_.GetChecked(current).layout.border_box;
    const Vec2 current_center =
        (current_rect.min + current_rect.max) * 0.5f;
    NodeId best = {};
    float best_score = std::numeric_limits<float>::max();
    for (NodeId candidate : focusables) {
        if (candidate == current) {
            continue;
        }
        const UIRect rect = tree_.GetChecked(candidate).layout.border_box;
        const Vec2 center = (rect.min + rect.max) * 0.5f;
        const Vec2 delta = center - current_center;
        const float along = Dot(delta, axis);
        if (along <= 0.0001f) {
            continue;
        }
        const float distance = std::max(0.0001f, Length(delta));
        const float cross = std::abs(axis.x * delta.y - axis.y * delta.x);
        const float angle_penalty = cross / distance;
        const float score = angle_penalty * 10000.0f + distance;
        if (score < best_score) {
            best_score = score;
            best = candidate;
        }
    }
    return best;
}

void UiContext::EnsureFocusedVisible(NodeId id) {
    if (!tree_.IsAlive(id)) {
        return;
    }
    NodeId scroll_id = tree_.GetChecked(id).parent;
    while (tree_.IsAlive(scroll_id)) {
        UiNode& scroll_node = tree_.GetChecked(scroll_id);
        auto* scroll = std::get_if<ScrollViewData>(&scroll_node.data);
        if (scroll) {
            const UIRect viewport = scroll_node.layout.content_box;
            const UIRect item = tree_.GetChecked(id).layout.border_box;
            Vec2 offset = scroll->scroll_offset;
            if (item.min.y < viewport.min.y) {
                offset.y -= viewport.min.y - item.min.y;
            } else if (item.max.y > viewport.max.y) {
                offset.y += item.max.y - viewport.max.y;
            }
            if (item.min.x < viewport.min.x) {
                offset.x -= viewport.min.x - item.min.x;
            } else if (item.max.x > viewport.max.x) {
                offset.x += item.max.x - viewport.max.x;
            }
            SetScrollOffset(scroll_id, offset);
        }
        scroll_id = scroll_node.parent;
    }
}

bool UiContext::MoveFocus(NavigationDirection direction) {
    LayoutIfNeeded();
    std::vector<NodeId> focusables;
    const NodeId modal = GetTopModalRoot();
    CollectFocusable(modal.IsValid() ? modal : tree_.GetRoot(), focusables);
    if (focusables.empty()) {
        return false;
    }
    if (!tree_.IsAlive(focused_) || !IsAllowedByModal(focused_)) {
        SetFocused(focusables.front());
        return true;
    }

    NodeId target = ResolveExplicitNavigation(focused_, direction);
    if (!target.IsValid()) {
        target = ResolveAutomaticNavigation(focused_, direction, focusables);
    }
    if (!tree_.IsAlive(target) || target == focused_) {
        return false;
    }
    SetFocused(target);
    return true;
}

bool UiContext::SubmitFocused(const UiNavigationEvent& navigation) {
    const NodeId target = focused_;
    if (!tree_.IsAlive(target) || !IsAllowedByModal(target) ||
        !IsEffectivelyVisibleAndEnabled(tree_, target)) {
        return false;
    }
    UiEvent submit{
        .type = UiEventType::NavigationSubmit,
        .target = target,
        .navigation = navigation,
    };
    DispatchEvent(submit);
    if (focused_ != target || !tree_.IsAlive(target) ||
        !IsAllowedByModal(target) ||
        !IsEffectivelyVisibleAndEnabled(tree_, target)) {
        return true;
    }

    UiNode& node = tree_.GetChecked(target);
    if (!node.enabled) {
        return true;
    }
    if (auto* button = std::get_if<ButtonData>(&node.data)) {
        UiEvent click{
            .type = UiEventType::Click,
            .target = target,
            .navigation = navigation,
        };
        DispatchEvent(click);
        commands_.Execute(button->command, this, target);
        return true;
    }
    if (auto* toggle = std::get_if<ToggleData>(&node.data)) {
        toggle->checked = !toggle->checked;
        tree_.SetState(target, UiStateFlags::Checked, toggle->checked);
        CommitTwoWayBinding(target, UiProperty::Checked, toggle->checked);
        CommitTwoWayBinding(
            target, UiProperty::Checked, toggle->checked,
            BindingUpdateSourceTrigger::OnCommit);
        UiEvent click{
            .type = UiEventType::Click,
            .target = target,
            .navigation = navigation,
        };
        DispatchEvent(click);
        commands_.Execute(toggle->command, this, target);
        style_dirty_ = true;
        paint_dirty_ = true;
        return true;
    }
    return submit.handled;
}

bool UiContext::CancelNavigation(const UiNavigationEvent& navigation) {
    if (tree_.IsAlive(focused_)) {
        UiEvent cancel{
            .type = UiEventType::NavigationCancel,
            .target = focused_,
            .navigation = navigation,
        };
        DispatchEvent(cancel);
        if (cancel.handled || cancel.stop_propagation ||
            !tree_.IsAlive(focused_)) {
            return true;
        }
    }
    if (IsModalActive() && PopModal()) {
        return true;
    }
    if (tree_.IsAlive(focused_)) {
        ClearFocus();
        return true;
    }
    return false;
}

bool UiContext::HandleNavigationEvent(const UiNavigationEvent& event) {
    switch (event.direction) {
        case NavigationDirection::Up:
        case NavigationDirection::Down:
        case NavigationDirection::Left:
        case NavigationDirection::Right:
        case NavigationDirection::Next:
        case NavigationDirection::Previous:
            return MoveFocus(event.direction);
        case NavigationDirection::Submit:
            return SubmitFocused(event);
        case NavigationDirection::Cancel:
            return CancelNavigation(event);
    }
    return false;
}

void UiContext::ProcessNavigationEvents(
    std::span<const UiNavigationEvent> events, UiInputResult* output) {
    UiInputResult& result = *output;
    for (const UiNavigationEvent& navigation : events) {
        if (HandleNavigationEvent(navigation)) {
            result.keyboard_consumed = true;
            result.navigation_consumed = true;
        }
    }
}

namespace {

bool IsInputEditNavigationKey(KeyCode key) {
  return key == KeyCode::Left || key == KeyCode::Right ||
         key == KeyCode::Home || key == KeyCode::End ||
         key == KeyCode::Backspace || key == KeyCode::Delete;
}

std::optional<NavigationDirection> ResolveNavigationForKey(
    const UiKeyEvent& key, bool focused_input_edit_key) {
  switch (key.key) {
    case KeyCode::Tab:
      return (key.modifiers & ToMask(InputModifier::Shift)) != 0
                 ? NavigationDirection::Previous
                 : NavigationDirection::Next;
    case KeyCode::Up:
      return NavigationDirection::Up;
    case KeyCode::Down:
      return NavigationDirection::Down;
    case KeyCode::Left:
      return focused_input_edit_key ? std::nullopt
                                    : std::optional<NavigationDirection>(
                                          NavigationDirection::Left);
    case KeyCode::Right:
      return focused_input_edit_key ? std::nullopt
                                    : std::optional<NavigationDirection>(
                                          NavigationDirection::Right);
    default:
      return std::nullopt;
  }
}

}  // namespace

void UiContext::ProcessKeyEvents(
    std::span<const UiKeyEvent> events, UiInputResult* output) {
    UiInputResult& result = *output;
    for (const UiKeyEvent& key : events) {
        if (key.type == UiKeyEventType::Down) {
            if (key.key == KeyCode::Escape && tree_.IsAlive(focused_)) {
                if (UiNode* node = tree_.Get(focused_)) {
                    if (auto* input_field =
                            std::get_if<InputFieldData>(&node->data);
                        input_field && input_field->composing) {
                        ClearInputComposition(*input_field);
                        tree_.MarkDirty(
                            focused_,
                            DirtyFlags::Text | DirtyFlags::Layout |
                                DirtyFlags::Paint);
                        layout_dirty_ = true;
                        paint_dirty_ = true;
                        result.keyboard_consumed = true;
                        continue;
                    }
                }
            }
            const bool focused_input_edit_key =
                tree_.IsAlive(focused_) &&
                std::holds_alternative<InputFieldData>(
                    tree_.GetChecked(focused_).data) &&
                IsInputEditNavigationKey(key.key);
            if (key.key == KeyCode::Escape) {
                if (IsModalActive() && PopModal()) {
                    result.keyboard_consumed = true;
                    result.navigation_consumed = true;
                } else if (tree_.IsAlive(focused_)) {
                    ClearFocus();
                    result.keyboard_consumed = true;
                    result.navigation_consumed = true;
                }
            }
            const std::optional<NavigationDirection> navigation =
                ResolveNavigationForKey(key, focused_input_edit_key);
            const bool can_enter_ui = !keyboard_arrows_require_focus_ ||
                key.key == KeyCode::Tab || tree_.IsAlive(focused_) || IsModalActive();
            if (navigation && can_enter_ui && MoveFocus(*navigation)) {
                result.keyboard_consumed = true;
                result.navigation_consumed = true;
                continue;
            }
        }
        const NodeId target = focused_;
        if (!tree_.IsAlive(target) || !IsAllowedByModal(target) ||
            !IsEffectivelyVisibleAndEnabled(tree_, target)) {
            continue;
        }
        result.keyboard_consumed = true;
        UiEvent event{
            .type = key.type == UiKeyEventType::Down ?
                UiEventType::KeyDown : UiEventType::KeyUp,
            .target = target,
            .key = key,
        };
        DispatchEvent(event);
        if (focused_ != target || !tree_.IsAlive(target) ||
            !IsAllowedByModal(target) ||
            !IsEffectivelyVisibleAndEnabled(tree_, target)) {
            continue;
        }
        if (key.type == UiKeyEventType::Down &&
            HandleFocusedInputFieldKey(key)) {
            continue;
        }
        if (key.type == UiKeyEventType::Down &&
            (key.key == KeyCode::Enter || key.key == KeyCode::Space)) {
            if (UiNode* node = tree_.Get(target)) {
                if (auto* button = std::get_if<ButtonData>(&node->data)) {
                    UiEvent click{
                        .type = UiEventType::Click,
                        .target = target,
                    };
                    DispatchEvent(click);
                    commands_.Execute(button->command, this, target);
                } else if (auto* toggle =
                               std::get_if<ToggleData>(&node->data)) {
                    toggle->checked = !toggle->checked;
                    tree_.SetState(
                        target, UiStateFlags::Checked,
                        toggle->checked);
                    CommitTwoWayBinding(
                        target, UiProperty::Checked, toggle->checked);
                    CommitTwoWayBinding(
                        target, UiProperty::Checked, toggle->checked,
                        BindingUpdateSourceTrigger::OnCommit);
                    UiEvent click{
                        .type = UiEventType::Click,
                        .target = target,
                    };
                    DispatchEvent(click);
                    commands_.Execute(toggle->command, this, target);
                    style_dirty_ = true;
                    paint_dirty_ = true;
                }
            }
        }
    }
}

}  // namespace leisure
