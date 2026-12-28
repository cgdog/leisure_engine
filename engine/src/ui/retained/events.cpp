#include <algorithm>
#include <utility>

#include "geometry.h"
#include "input_field.h"
#include "scrollbar.h"
#include "stats.h"
#include "tree.h"

namespace leisure {

using retained::IsDescendantOrSelf;
using retained::MakeScrollbarGeometry;
using retained::NearlyEqual;
using retained::RectContains;
using retained::RectWidth;
using retained::ScopedStatsTimer;
using retained::ScrollbarAxis;
using retained::ScrollbarGeometry;
using retained::SetInputCaret;

bool UiContext::SetSliderValueFromPointer(NodeId id, Vec2 position) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* slider = std::get_if<SliderData>(&node->data);
    if (!slider) {
        return false;
    }
    const UIRect rect = node->layout.content_box;
    const float width = std::max(1.0f, RectWidth(rect));
    const float t = std::clamp((position.x - rect.min.x) / width, 0.0f, 1.0f);
    const float old = slider->value;
    slider->value = slider->min + (slider->max - slider->min) * t;
    if (NearlyEqual(old, slider->value)) {
        return false;
    }
    tree_.MarkDirty(id, DirtyFlags::Paint);
    paint_dirty_ = true;
    CommitTwoWayBinding(id, UiProperty::Value, static_cast<double>(slider->value));
    return true;
}

void UiContext::AddEventHandler(
    NodeId id, UiEventType type, UiEventPhase phase,
    UiEventCallback callback) {
    if (!callback) {
        return;
    }
    if (UiNode* node = tree_.Get(id)) {
        node->handlers.push_back(UiEventHandler{
            .type = type,
            .phase = phase,
            .callback = std::move(callback),
        });
    }
}

bool UiContext::HitTestScrollbar(const UiNode& node,
                                 Vec2 position) const {
    const auto* scroll = std::get_if<ScrollViewData>(&node.data);
    if (!scroll) {
        return false;
    }
    const ScrollbarGeometry vertical =
        MakeScrollbarGeometry(node, *scroll, ScrollbarAxis::Vertical);
    if (vertical.visible && RectContains(vertical.track, position)) {
        return true;
    }
    const ScrollbarGeometry horizontal =
        MakeScrollbarGeometry(
            node, *scroll, ScrollbarAxis::Horizontal);
    return horizontal.visible &&
           RectContains(horizontal.track, position);
}

NodeId UiContext::HitTestChildren(const UiNode& node, Vec2 position) {
    std::vector<NodeId> children = node.children;
    std::stable_sort(
        children.begin(), children.end(),
        [this](NodeId lhs, NodeId rhs) {
            const UiNode& left = tree_.GetChecked(lhs);
            const UiNode& right = tree_.GetChecked(rhs);
            if (left.z_index == right.z_index) {
                return lhs.index < rhs.index;
            }
            return left.z_index < right.z_index;
        });
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if (NodeId hit = HitTestNode(*it, position); hit.IsValid()) {
            return hit;
        }
    }
    return {};
}

NodeId UiContext::HitTestNode(NodeId id, Vec2 position) {
    if (!tree_.IsAlive(id)) {
        return {};
    }
    ++stats_.hit_test_count;
    const UiNode& node = tree_.GetChecked(id);
    if (!node.visible || !node.enabled ||
        !RectContains(node.layout.border_box, position)) {
        return {};
    }

    const bool self_hit_testable =
        node.resolved_style.pointer_events != UiPointerEvents::None;

    if (self_hit_testable && HitTestScrollbar(node, position)) {
        return id;
    }
    if (const NodeId hit = HitTestChildren(node, position); hit.IsValid()) {
        return hit;
    }

    if (!self_hit_testable) {
        return {};
    }
    if (node.type == WidgetType::Text &&
        style_rules_.empty() &&
        node.resolved_style.background_color.a <= 0.0f) {
        return {};
    }
    return id;
}

NodeId UiContext::HitTest(Vec2 position) {
    LayoutIfNeeded();
    const NodeId modal = GetTopModalRoot();
    last_hit_test_ = HitTestNode(modal.IsValid() ? modal : tree_.GetRoot(), position);
    return last_hit_test_;
}

std::vector<NodeId> UiContext::BuildPath(NodeId target) const {
    std::vector<NodeId> path;
    NodeId current = target;
    while (tree_.IsAlive(current)) {
        path.push_back(current);
        current = tree_.GetChecked(current).parent;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

void UiContext::DispatchToPath(
    UiEvent& event, const std::vector<NodeId>& path,
    UiEventPhase phase) {
    if (path.empty()) {
        return;
    }
    if (phase == UiEventPhase::Capture) {
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            if (!tree_.IsAlive(path[i])) {
                continue;
            }
            event.current_target = path[i];
            event.phase = phase;
            const UiNode& node = tree_.GetChecked(path[i]);
            std::vector<UiEventHandler> handlers;
            for (const UiEventHandler& handler : node.handlers) {
                if (handler.type == event.type && handler.phase == phase) {
                    handlers.push_back(handler);
                }
            }
            for (const UiEventHandler& handler : handlers) {
                if (!tree_.IsAlive(path[i])) {
                    return;
                }
                if (handler.callback) {
                    handler.callback(event);
                    if (event.stop_propagation) {
                        return;
                    }
                }
            }
        }
        return;
    }
    if (phase == UiEventPhase::Target) {
        NodeId target = path.back();
        if (!tree_.IsAlive(target)) {
            return;
        }
        event.current_target = target;
        event.phase = phase;
        const UiNode& node = tree_.GetChecked(target);
        std::vector<UiEventHandler> handlers;
        for (const UiEventHandler& handler : node.handlers) {
            if (handler.type == event.type && handler.phase == phase) {
                handlers.push_back(handler);
            }
        }
        for (const UiEventHandler& handler : handlers) {
            if (!tree_.IsAlive(target)) {
                return;
            }
            if (handler.callback) {
                handler.callback(event);
                if (event.stop_propagation) {
                    return;
                }
            }
        }
        return;
    }
    for (auto it = path.rbegin() + 1; it != path.rend(); ++it) {
        if (!tree_.IsAlive(*it)) {
            continue;
        }
        event.current_target = *it;
        event.phase = phase;
        const UiNode& node = tree_.GetChecked(*it);
        std::vector<UiEventHandler> handlers;
        for (const UiEventHandler& handler : node.handlers) {
            if (handler.type == event.type && handler.phase == phase) {
                handlers.push_back(handler);
            }
        }
        for (const UiEventHandler& handler : handlers) {
            if (!tree_.IsAlive(*it)) {
                return;
            }
            if (handler.callback) {
                handler.callback(event);
                if (event.stop_propagation) {
                    return;
                }
            }
        }
    }
}

void UiContext::DispatchEvent(UiEvent& event) {
    BeginMutationDeferral();
    const std::vector<NodeId> path = BuildPath(event.target);
    DispatchToPath(event, path, UiEventPhase::Capture);
    if (!event.stop_propagation) {
        DispatchToPath(event, path, UiEventPhase::Target);
    }
    if (!event.stop_propagation) {
        DispatchToPath(event, path, UiEventPhase::Bubble);
    }
    EndMutationDeferral();
}

NodeId UiContext::GetPointerCapture(uint32_t pointer_id) const {
    const auto it = pointer_captures_.find(pointer_id);
    if (it == pointer_captures_.end() || !tree_.IsAlive(it->second)) {
        return {};
    }
    return it->second;
}

NodeId UiContext::GetPointerPressed(uint32_t pointer_id) const {
    const auto it = pointer_pressed_.find(pointer_id);
    if (it == pointer_pressed_.end() || !tree_.IsAlive(it->second)) {
        return {};
    }
    return it->second;
}

void UiContext::CapturePointer(uint32_t pointer_id, NodeId id) {
    if (!tree_.IsAlive(id)) {
        pointer_captures_.erase(pointer_id);
        RefreshPointerDebugState();
        return;
    }
    pointer_captures_[pointer_id] = id;
    captured_ = id;
}

void UiContext::ReleasePointerCapture(uint32_t pointer_id) {
    pointer_captures_.erase(pointer_id);
    RefreshPointerDebugState();
}

void UiContext::PressPointer(uint32_t pointer_id, NodeId id) {
    if (!tree_.IsAlive(id)) {
        pointer_pressed_.erase(pointer_id);
        RefreshPointerDebugState();
        return;
    }
    pointer_pressed_[pointer_id] = id;
    pressed_ = id;
    SetPressed(id, true);
}

NodeId UiContext::ReleasePointerPressed(uint32_t pointer_id) {
    const NodeId id = GetPointerPressed(pointer_id);
    pointer_pressed_.erase(pointer_id);
    if (tree_.IsAlive(id) && !HasPressedPointer(id)) {
        SetPressed(id, false);
    }
    RefreshPointerDebugState();
    return id;
}

bool UiContext::HasPressedPointer(NodeId id) const {
    if (!tree_.IsAlive(id)) {
        return false;
    }
    return std::any_of(
        pointer_pressed_.begin(), pointer_pressed_.end(),
        [this, id](const auto& entry) {
            return entry.second == id && tree_.IsAlive(entry.second);
        });
}

void UiContext::ClearPointerStateForNode(NodeId id) {
    if (!tree_.IsAlive(id)) {
        return;
    }
    std::vector<NodeId> released_pressed;
    std::erase_if(
        pointer_pressed_, [this, id, &released_pressed](const auto& entry) {
            if (!tree_.IsAlive(entry.second) ||
                IsDescendantOrSelf(tree_, entry.second, id)) {
                if (tree_.IsAlive(entry.second)) {
                    released_pressed.push_back(entry.second);
                }
                return true;
            }
            return false;
        });
    std::erase_if(
        pointer_captures_, [this, id](const auto& entry) {
            return !tree_.IsAlive(entry.second) ||
                IsDescendantOrSelf(tree_, entry.second, id);
        });
    for (NodeId pressed_node : released_pressed) {
        if (tree_.IsAlive(pressed_node) &&
            !HasPressedPointer(pressed_node)) {
            SetPressed(pressed_node, false);
        }
    }
    RefreshPointerDebugState();
}

void UiContext::RefreshPointerDebugState() {
    std::erase_if(pointer_pressed_, [this](const auto& entry) {
        return !tree_.IsAlive(entry.second);
    });
    std::erase_if(pointer_captures_, [this](const auto& entry) {
        return !tree_.IsAlive(entry.second);
    });

    if (!tree_.IsAlive(pressed_) ||
        std::none_of(
            pointer_pressed_.begin(), pointer_pressed_.end(),
            [this](const auto& entry) {
                return entry.second == pressed_ &&
                    tree_.IsAlive(entry.second);
            })) {
        pressed_ = pointer_pressed_.empty() ?
            NodeId{} : pointer_pressed_.begin()->second;
    }
    if (!tree_.IsAlive(captured_) ||
        std::none_of(
            pointer_captures_.begin(), pointer_captures_.end(),
            [this](const auto& entry) {
                return entry.second == captured_ &&
                    tree_.IsAlive(entry.second);
            })) {
        captured_ = pointer_captures_.empty() ?
            NodeId{} : pointer_captures_.begin()->second;
    }
}

void UiContext::SetHover(NodeId id, const UiPointerEvent& event) {
    if (id == hovered_) {
        return;
    }
    if (tree_.IsAlive(hovered_)) {
        tree_.SetState(hovered_, UiStateFlags::Hover, false);
        UiEvent leave{
            .type = UiEventType::PointerLeave,
            .target = hovered_,
            .pointer = event,
        };
        DispatchEvent(leave);
    }
    hovered_ = id;
    if (tree_.IsAlive(hovered_)) {
        tree_.SetState(hovered_, UiStateFlags::Hover, true);
        UiEvent enter{
            .type = UiEventType::PointerEnter,
            .target = hovered_,
            .pointer = event,
        };
        DispatchEvent(enter);
    }
    style_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetPressed(NodeId id, bool pressed) {
    if (tree_.IsAlive(id)) {
        tree_.SetState(id, UiStateFlags::Pressed, pressed);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

UiInputResult UiContext::ProcessInput(const UiInputFrame& input) {
    ScopedStatsTimer timer(stats_.event_ms);
    LayoutIfNeeded();

    // Event handlers may enqueue hierarchy mutations. Keep all event groups in
    // one deferral scope so a frame observes a stable tree from pointer input
    // through IME composition, then commits mutations in submission order.
    BeginMutationDeferral();
    UiInputResult result;
    ProcessPointerEvents(input.pointer_events, &result);
    ProcessNavigationEvents(input.navigation_events, &result);
    ProcessKeyEvents(input.key_events, &result);
    ProcessTextEvents(input.text_events, &result);
    ProcessTextCompositionEvents(input.text_composition_events, &result);
    EndMutationDeferral();
    last_input_result_ = result;
    return result;
}

void UiContext::ProcessPointerEvents(
    std::span<const UiPointerEvent> events, UiInputResult* output) {
    UiInputResult& result = *output;
    for (const UiPointerEvent& input_pointer : events) {
        UiPointerEvent pointer = input_pointer;
        const float inverse_dpi = 1.0f / std::max(0.01f, dpi_scale_);
        pointer.position *= inverse_dpi;
        if (pointer.type != UiPointerEventType::Wheel) {
            pointer.delta *= inverse_dpi;
        }
        const NodeId pointer_capture =
            GetPointerCapture(pointer.pointer_id);
        const NodeId hit = pointer_capture.IsValid() ?
            pointer_capture : HitTest(pointer.position);
        switch (pointer.type) {
            case UiPointerEventType::Move:
                HandlePointerMove(pointer, hit, pointer_capture, result);
                break;
            case UiPointerEventType::Down:
                HandlePointerDown(pointer, hit, result);
                break;
            case UiPointerEventType::Up:
                HandlePointerUp(pointer, hit, pointer_capture, result);
                break;
            case UiPointerEventType::Wheel:
                HandlePointerWheel(pointer, hit, result);
                break;
            case UiPointerEventType::Cancel:
                HandlePointerCancel(pointer);
                break;
        }
    }
}

void UiContext::HandlePointerMove(
    const UiPointerEvent& pointer, NodeId hit, NodeId pointer_capture,
    UiInputResult& result) {
    SetHover(hit, pointer);
    if (tree_.IsAlive(pointer_capture)) {
        if (UiNode* node = tree_.Get(pointer_capture)) {
            if (auto* slider =
                    std::get_if<SliderData>(&node->data);
                slider && slider->dragging) {
                SetSliderValueFromPointer(
                    pointer_capture, pointer.position);
            }
            if (auto* scroll =
                    std::get_if<ScrollViewData>(&node->data);
                scroll && scroll->dragging) {
                UpdateScrollbarDrag(
                    pointer_capture, pointer.position);
            }
        }
    }
    if (tree_.IsAlive(hit)) {
        UiEvent event{
            .type = UiEventType::PointerMove,
            .target = hit,
            .pointer = pointer,
        };
        DispatchEvent(event);
        result.pointer_consumed = true;
    }
}

void UiContext::HandlePointerDown(
    const UiPointerEvent& pointer, NodeId hit, UiInputResult& result) {
    const auto clear_focused_input = [this]() {
        const UiNode* focused_node = tree_.Get(focused_);
        if (focused_node &&
            std::holds_alternative<InputFieldData>(
                focused_node->data)) {
            ClearFocus();
        }
    };
    if (tree_.IsAlive(hit)) {
        result.pointer_consumed = true;
        CapturePointer(pointer.pointer_id, hit);
        PressPointer(pointer.pointer_id, hit);
        UiNode& node = tree_.GetChecked(hit);
        if (node.focusable) {
            SetFocused(hit);
        } else if (!IsDescendantOrSelf(tree_, hit, focused_)) {
            clear_focused_input();
        }
        if (auto* input_field =
                std::get_if<InputFieldData>(&node.data)) {
            SetInputCaret(
                *input_field,
                InputCaretFromPosition(
                    node, *input_field, pointer.position),
                false);
            tree_.MarkDirty(hit, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
        if (auto* button = std::get_if<ButtonData>(&node.data)) {
            button->pressed_inside = true;
        }
        if (auto* slider = std::get_if<SliderData>(&node.data)) {
            slider->dragging = true;
            SetSliderValueFromPointer(hit, pointer.position);
        }
        if (std::holds_alternative<ScrollViewData>(node.data)) {
            BeginScrollbarDrag(hit, pointer.position);
        }
        UiEvent event{
            .type = UiEventType::PointerDown,
            .target = hit,
            .pointer = pointer,
        };
        DispatchEvent(event);
    } else {
        clear_focused_input();
    }
}

void UiContext::HandlePointerUp(
    const UiPointerEvent& pointer, NodeId hit, NodeId pointer_capture,
    UiInputResult& result) {
    const NodeId release_target =
        tree_.IsAlive(pointer_capture) ? pointer_capture : hit;
    if (tree_.IsAlive(release_target)) {
        result.pointer_consumed = true;
        UiEvent event{
            .type = UiEventType::PointerUp,
            .target = release_target,
            .pointer = pointer,
        };
        DispatchEvent(event);
    }
    // Without capture, hit already came from this position. Avoid
    // walking the UI tree a second time on every pointer release.
    const NodeId clicked = pointer_capture.IsValid()
        ? HitTest(pointer.position)
        : hit;
    const NodeId pressed =
        ReleasePointerPressed(pointer.pointer_id);
    if (tree_.IsAlive(pressed)) {
        UiNode& pressed_node = tree_.GetChecked(pressed);
        bool pressed_inside = false;
        if (auto* button =
                std::get_if<ButtonData>(&pressed_node.data)) {
            pressed_inside = button->pressed_inside;
            button->pressed_inside = false;
        }
        if (auto* slider =
                std::get_if<SliderData>(&pressed_node.data)) {
            slider->dragging = false;
            CommitTwoWayBinding(
                pressed, UiProperty::Value,
                static_cast<double>(slider->value),
                BindingUpdateSourceTrigger::OnCommit);
        }
        if (std::holds_alternative<ScrollViewData>(
                pressed_node.data)) {
            EndScrollbarDrag(pressed);
        }
        if (pressed_inside &&
            IsDescendantOrSelf(tree_, clicked, pressed)) {
            UiEvent click{
                .type = UiEventType::Click,
                .target = pressed,
                .pointer = pointer,
            };
            DispatchEvent(click);
            if (auto* button =
                    std::get_if<ButtonData>(&pressed_node.data)) {
                commands_.Execute(
                    button->command, this, pressed);
            }
        }
        if (IsDescendantOrSelf(tree_, clicked, pressed)) {
            if (auto* toggle =
                    std::get_if<ToggleData>(&pressed_node.data)) {
                toggle->checked = !toggle->checked;
                tree_.SetState(
                    pressed, UiStateFlags::Checked,
                    toggle->checked);
                CommitTwoWayBinding(
                    pressed, UiProperty::Checked,
                    toggle->checked);
                CommitTwoWayBinding(
                    pressed, UiProperty::Checked,
                    toggle->checked,
                    BindingUpdateSourceTrigger::OnCommit);
                UiEvent click{
                    .type = UiEventType::Click,
                    .target = pressed,
                    .pointer = pointer,
                };
                DispatchEvent(click);
                commands_.Execute(
                    toggle->command, this, pressed);
                style_dirty_ = true;
                paint_dirty_ = true;
            }
        }
    }
    ReleasePointerCapture(pointer.pointer_id);
    SetHover(clicked, pointer);
}

void UiContext::HandlePointerWheel(
    const UiPointerEvent& pointer, NodeId hit, UiInputResult& result) {
    if (tree_.IsAlive(hit)) {
        NodeId scroll_target = FindScrollAncestor(hit);
        if (tree_.IsAlive(scroll_target)) {
            const Vec2 scroll_delta(
                -pointer.delta.x * 40.0f,
                -pointer.wheel_delta * 40.0f);
            ScrollNode(scroll_target, scroll_delta);
        }
        result.pointer_consumed = true;
        UiEvent event{
            .type = UiEventType::PointerMove,
            .target = hit,
            .pointer = pointer,
        };
        DispatchEvent(event);
    }
}

void UiContext::HandlePointerCancel(const UiPointerEvent& pointer) {
    if (const NodeId pressed =
            ReleasePointerPressed(pointer.pointer_id);
        tree_.IsAlive(pressed)) {
        if (UiNode* node = tree_.Get(pressed)) {
            if (auto* slider =
                    std::get_if<SliderData>(&node->data)) {
                slider->dragging = false;
            }
            if (std::holds_alternative<ScrollViewData>(
                    node->data)) {
                EndScrollbarDrag(pressed);
            }
        }
    }
    ReleasePointerCapture(pointer.pointer_id);
}

bool UiContext::WantsPointerCapture() const {
    const auto has_alive_node = [this](const auto& nodes) {
        return std::any_of(
            nodes.begin(), nodes.end(), [this](const auto& entry) {
                return tree_.IsAlive(entry.second);
            });
    };
    return last_input_result_.pointer_consumed ||
        tree_.IsAlive(hovered_) ||
        has_alive_node(pointer_captures_) ||
        has_alive_node(pointer_pressed_);
}

bool UiContext::WantsKeyboardCapture() const {
    return last_input_result_.keyboard_consumed || tree_.IsAlive(focused_);
}

}  // namespace leisure
