#include <algorithm>
#include <utility>

#include "geometry.h"
#include "input_field.h"
#include "utf8.h"
#include "scroll_view.h"

namespace leisure {

using retained::ClampUtf8Boundary;
using retained::ClearInputComposition;
using retained::NearlyEqual;
using retained::SameVec2;
using retained::SanitizeListItemHeight;
using retained::SanitizeUtf8;

NodeId UiContext::Create(WidgetType type, std::string name) {
    NodeId id = tree_.CreateNode(type, std::move(name));
    tree_.MarkDirty(id, DirtyFlags::All);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
    return id;
}

NodeId UiContext::CreatePanel(std::string name) {
    return Create(WidgetType::Panel, std::move(name));
}

NodeId UiContext::CreateText(std::string name, std::string text) {
    NodeId id = Create(WidgetType::Text, std::move(name));
    SetText(id, text);
    return id;
}

NodeId UiContext::CreateImage(std::string name, TextureHandle texture) {
    NodeId id = Create(WidgetType::Image, std::move(name));
    SetTexture(id, texture);
    return id;
}

NodeId UiContext::CreateButton(std::string name, std::string label) {
    NodeId id = Create(WidgetType::Button, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
    }
    if (!label.empty()) {
        NodeId text = CreateText("Label", std::move(label));
        if (UiNode* text_node = tree_.Get(text)) {
            text_node->style.pointer_events = UiPointerEvents::None;
        }
        tree_.AddChild(id, text);
    }
    return id;
}

NodeId UiContext::CreateToggle(std::string name, bool checked) {
    NodeId id = Create(WidgetType::Toggle, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
        if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            toggle->checked = checked;
        }
        tree_.SetState(id, UiStateFlags::Checked, checked);
    }
    return id;
}

NodeId UiContext::CreateSlider(
    std::string name, float value, float min, float max) {
    NodeId id = Create(WidgetType::Slider, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
        if (auto* slider = std::get_if<SliderData>(&node->data)) {
            slider->min = std::min(min, max);
            slider->max = std::max(min, max);
            slider->value =
                std::clamp(value, slider->min, slider->max);
        }
    }
    return id;
}

NodeId UiContext::CreateProgressBar(
    std::string name, float value, float min, float max) {
    NodeId id = Create(WidgetType::ProgressBar, std::move(name));
    if (auto* node = tree_.Get(id)) {
        if (auto* progress = std::get_if<ProgressBarData>(&node->data)) {
            progress->min = std::min(min, max);
            progress->max = std::max(min, max);
            progress->value =
                std::clamp(value, progress->min, progress->max);
        }
    }
    return id;
}

NodeId UiContext::CreateInputField(std::string name, std::string text) {
    NodeId id = Create(WidgetType::InputField, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
        if (auto* input = std::get_if<InputFieldData>(&node->data)) {
            input->text = SanitizeUtf8(text);
            input->caret_byte_index = input->text.size();
            input->selection_anchor_byte_index = input->caret_byte_index;
            input->has_selection = false;
        }
    }
    return id;
}

NodeId UiContext::CreateScrollView(std::string name) {
    NodeId id = Create(WidgetType::ScrollView, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->clipping = true;
    }
    return id;
}

NodeId UiContext::CreateListView(
    std::string name, uint32_t item_count, float item_height) {
    NodeId id = Create(WidgetType::ListView, std::move(name));
    if (auto* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            list->item_count = item_count;
            list->item_height = std::max(1.0f, item_height);
        }
    }
    return id;
}

void UiContext::SetText(NodeId id, std::string_view text) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    const std::string sanitized = SanitizeUtf8(text);
    if (auto* data = std::get_if<TextData>(&node->data)) {
        if (data->text == sanitized) {
            return;
        }
        data->text = sanitized;
    } else if (auto* input = std::get_if<InputFieldData>(&node->data)) {
        if (input->text == sanitized) {
            if (input->composing || !input->composition_text.empty()) {
                ClearInputComposition(*input);
                tree_.MarkDirty(
                    id, DirtyFlags::Text | DirtyFlags::Layout |
                            DirtyFlags::Paint);
                layout_dirty_ = true;
                paint_dirty_ = true;
            }
            return;
        }
        input->text = sanitized;
        input->caret_byte_index =
            ClampUtf8Boundary(input->text, input->caret_byte_index);
        input->selection_anchor_byte_index = input->caret_byte_index;
        input->has_selection = false;
        ClearInputComposition(*input);
    } else {
        node->data = TextData{sanitized};
        node->type = WidgetType::Text;
    }
    tree_.MarkDirty(id, DirtyFlags::Text | DirtyFlags::Layout |
                            DirtyFlags::Paint);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

std::string UiContext::GetText(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return {};
    }
    if (const auto* data = std::get_if<TextData>(&node->data)) {
        return data->text;
    }
    if (const auto* input = std::get_if<InputFieldData>(&node->data)) {
        return input->text;
    }
    return {};
}

void UiContext::SetTexture(NodeId id, TextureHandle texture) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    if (auto* data = std::get_if<ImageData>(&node->data)) {
        if (data->texture == texture) {
            return;
        }
        data->texture = texture;
    } else {
        node->data = ImageData{.texture = texture};
        node->type = WidgetType::Image;
    }
    tree_.MarkDirty(id, DirtyFlags::Paint);
    paint_dirty_ = true;
}

void UiContext::SetImageScaleMode(NodeId id, ImageScaleMode scale_mode) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* data = std::get_if<ImageData>(&node->data)) {
            if (data->scale_mode == scale_mode) {
                return;
            }
            data->scale_mode = scale_mode;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetImageSourceSize(NodeId id, Vec2 source_size) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* data = std::get_if<ImageData>(&node->data)) {
            source_size = Max(source_size, Vec2(0.0f));
            if (SameVec2(data->source_size, source_size)) {
                return;
            }
            data->source_size = source_size;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetLayout(NodeId id, const LayoutStyle& layout) {
    if (UiNode* node = tree_.Get(id)) {
        node->style.layout = layout;
        tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                DirtyFlags::HitTest);
        style_dirty_ = true;
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetStyle(NodeId id, const UiStyle& style) {
    if (UiNode* node = tree_.Get(id)) {
        node->style = style;
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Layout |
                                DirtyFlags::Paint | DirtyFlags::Text |
                                DirtyFlags::HitTest);
        style_dirty_ = true;
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetBackgroundColor(NodeId id, const UIColor& color) {
    if (UiNode* node = tree_.Get(id)) {
        node->style.background_color = color;
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetTextColor(NodeId id, const UIColor& color) {
    if (UiNode* node = tree_.Get(id)) {
        node->style.text_color = color;
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetCommand(NodeId id, std::string command) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* button = std::get_if<ButtonData>(&node->data)) {
            button->command = std::move(command);
        } else if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            toggle->command = std::move(command);
        }
    }
}

void UiContext::SetToggleChecked(NodeId id, bool checked) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            if (toggle->checked == checked) {
                return;
            }
            toggle->checked = checked;
            tree_.SetState(id, UiStateFlags::Checked, checked);
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

bool UiContext::GetToggleChecked(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    if (const auto* toggle = std::get_if<ToggleData>(&node->data)) {
        return toggle->checked;
    }
    return false;
}

void UiContext::SetSliderValue(NodeId id, float value) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* slider = std::get_if<SliderData>(&node->data)) {
            value = std::clamp(value, slider->min, slider->max);
            if (NearlyEqual(slider->value, value)) {
                return;
            }
            slider->value = value;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

float UiContext::GetSliderValue(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return 0.0f;
    }
    if (const auto* slider = std::get_if<SliderData>(&node->data)) {
        return slider->value;
    }
    return 0.0f;
}

void UiContext::SetProgressBarValue(NodeId id, float value) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* progress = std::get_if<ProgressBarData>(&node->data)) {
            value = std::clamp(value, progress->min, progress->max);
            if (NearlyEqual(progress->value, value)) {
                return;
            }
            progress->value = value;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

float UiContext::GetProgressBarValue(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return 0.0f;
    }
    if (const auto* progress = std::get_if<ProgressBarData>(&node->data)) {
        return progress->value;
    }
    return 0.0f;
}

void UiContext::SetScrollOffset(NodeId id, Vec2 offset) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    if (auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        const Vec2 clamped = ClampScrollOffset(*node, offset);
        if (SameVec2(scroll->scroll_offset, clamped)) {
            return;
        }
        scroll->scroll_offset = clamped;
        tree_.MarkDirty(id, DirtyFlags::Transform | DirtyFlags::Paint |
                                DirtyFlags::HitTest);
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

Vec2 UiContext::GetScrollOffset(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return Vec2(0.0f);
    }
    if (const auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        return scroll->scroll_offset;
    }
    return Vec2(0.0f);
}

Vec2 UiContext::GetScrollContentSize(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return Vec2(0.0f);
    }
    if (const auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        return scroll->content_size;
    }
    return Vec2(0.0f);
}

void UiContext::SetListViewItemCount(NodeId id, uint32_t item_count) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            if (list->item_count == item_count) {
                return;
            }
            list->item_count = item_count;
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetListViewItemHeight(NodeId id, float item_height) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            item_height = std::max(1.0f, item_height);
            if (NearlyEqual(list->item_height, item_height)) {
                return;
            }
            list->item_height = item_height;
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetListViewItemHeights(
    NodeId id, std::vector<float> item_heights) {
    for (float& height : item_heights) {
        height = SanitizeListItemHeight(height);
    }
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            if (list->item_heights == item_heights) {
                return;
            }
            list->item_heights = std::move(item_heights);
            std::fill(
                list->pooled_indices.begin(), list->pooled_indices.end(),
                UINT32_MAX);
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetListViewBindCallback(
    NodeId id, ListViewBindCallback callback) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            list->bind_item = std::move(callback);
            std::fill(
                list->pooled_indices.begin(), list->pooled_indices.end(),
                UINT32_MAX);
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

}  // namespace leisure
