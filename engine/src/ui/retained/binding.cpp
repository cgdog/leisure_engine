#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>
#include <utility>

#include "binding.h"
#include "tree.h"

namespace leisure {

using retained::IsDescendantOrSelf;
using retained::VariantToColor;
using retained::VariantToDouble;
using retained::VariantToVec2;

static bool VariantToBool(const VariantValue& value, bool* out) {
    if (const auto* typed = std::get_if<bool>(&value)) {
        *out = *typed;
        return true;
    }
    if (const auto* typed = std::get_if<int64_t>(&value)) {
        *out = *typed != 0;
        return true;
    }
    if (const auto* typed = std::get_if<double>(&value)) {
        *out = std::abs(*typed) > 0.000001;
        return true;
    }
    if (const auto* typed = std::get_if<std::string>(&value)) {
        *out = *typed == "true" || *typed == "1" || *typed == "yes";
        return true;
    }
    return false;
}

bool retained::VariantToDouble(const VariantValue& value, double* out) {
    if (const auto* typed = std::get_if<double>(&value)) {
        *out = *typed;
        return true;
    }
    if (const auto* typed = std::get_if<int64_t>(&value)) {
        *out = static_cast<double>(*typed);
        return true;
    }
    if (const auto* typed = std::get_if<bool>(&value)) {
        *out = *typed ? 1.0 : 0.0;
        return true;
    }
    if (const auto* typed = std::get_if<std::string>(&value)) {
        double parsed = 0.0;
        const auto [ptr, ec] =
            std::from_chars(typed->data(), typed->data() + typed->size(), parsed);
        if (ec == std::errc{} && ptr == typed->data() + typed->size()) {
            *out = parsed;
            return true;
        }
    }
    return false;
}

bool retained::VariantToVec2(const VariantValue& value, Vec2* out) {
    if (const auto* typed = std::get_if<Vec2>(&value)) {
        *out = *typed;
        return true;
    }
    return false;
}

bool retained::VariantToColor(const VariantValue& value, UIColor* out) {
    if (const auto* typed = std::get_if<UIColor>(&value)) {
        *out = *typed;
        return true;
    }
    return false;
}

static std::string VariantToDisplayString(const VariantValue& value) {
    if (std::holds_alternative<std::monostate>(value)) {
        return {};
    }
    if (const auto* typed = std::get_if<bool>(&value)) {
        return *typed ? "true" : "false";
    }
    if (const auto* typed = std::get_if<int64_t>(&value)) {
        return std::to_string(*typed);
    }
    if (const auto* typed = std::get_if<double>(&value)) {
        std::ostringstream stream;
        stream << *typed;
        return stream.str();
    }
    if (const auto* typed = std::get_if<std::string>(&value)) {
        return *typed;
    }
    if (const auto* typed = std::get_if<Vec2>(&value)) {
        std::ostringstream stream;
        stream << typed->x << ", " << typed->y;
        return stream.str();
    }
    if (const auto* typed = std::get_if<UIColor>(&value)) {
        std::ostringstream stream;
        stream << typed->r << ", " << typed->g << ", " << typed->b << ", " <<
            typed->a;
        return stream.str();
    }
    return {};
}

static std::string FormatBindingValue(
    std::string_view format, const VariantValue& value) {
    const std::string display = VariantToDisplayString(value);
    if (format.empty()) {
        return display;
    }
    std::string result(format);
    const size_t placeholder = result.find("{}");
    if (placeholder != std::string::npos) {
        result.replace(placeholder, 2, display);
        return result;
    }
    result += display;
    return result;
}

void UiContext::SetViewModel(IViewModel* view_model) {
    if (view_model_ == view_model) {
        return;
    }
    view_model_ = view_model;
    for (RuntimeBinding& binding : bindings_) {
        binding.last_version = UINT64_MAX;
    }
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Binding |
                               DirtyFlags::Layout | DirtyFlags::Paint);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

BindingId UiContext::AddBinding(const BindingDesc& desc) {
    if (!tree_.IsAlive(desc.node) || desc.path.empty()) {
        return INVALID_BINDING;
    }
    BindingDesc stored = desc;
    BindingId id = next_binding_id_++;
    if (id == INVALID_BINDING) {
        id = next_binding_id_++;
    }
    bindings_.push_back(RuntimeBinding{
        .id = id,
        .desc = std::move(stored),
        .last_version = UINT64_MAX,
    });
    tree_.MarkDirty(desc.node, DirtyFlags::Binding | DirtyFlags::Paint);
    paint_dirty_ = true;
    return id;
}

void UiContext::RemoveBinding(BindingId id) {
    if (id == INVALID_BINDING) {
        return;
    }
    std::erase_if(bindings_, [id](const RuntimeBinding& binding) {
        return binding.id == id;
    });
}

void UiContext::RemoveBindings(NodeId node) {
    if (!node.IsValid()) {
        return;
    }
    std::erase_if(bindings_, [this, node](const RuntimeBinding& binding) {
        return IsDescendantOrSelf(tree_, binding.desc.node, node);
    });
}

void UiContext::CommitTwoWayBinding(
    NodeId id, UiProperty property, const VariantValue& value,
    BindingUpdateSourceTrigger trigger) {
    if (!view_model_) {
        return;
    }
    for (RuntimeBinding& binding : bindings_) {
        if (binding.desc.node != id ||
            binding.desc.property != property ||
            binding.desc.mode != BindingMode::TwoWay ||
            binding.desc.update_source_trigger != trigger) {
            continue;
        }
        if (view_model_->SetValue(binding.desc.path, value)) {
            binding.last_version = view_model_->GetVersion(binding.desc.path);
        }
    }
}

bool UiContext::ApplyActivationProperty(
    NodeId id, UiProperty property, const VariantValue& value) {
    bool enabled = false;
    if (!VariantToBool(value, &enabled)) {
        return false;
    }
    if (property == UiProperty::Visible) {
        SetVisible(id, enabled);
        return true;
    }
    if (property == UiProperty::Enabled) {
        SetEnabled(id, enabled);
        return true;
    }
    return false;
}

bool UiContext::ApplyTextProperty(
    NodeId id, UiNode* node, const VariantValue& value,
    std::string_view format) {
    const std::string text = FormatBindingValue(format, value);
    if (node->type == WidgetType::Button) {
        for (NodeId child : node->children) {
            const UiNode* child_node = tree_.Get(child);
            if (child_node && child_node->type == WidgetType::Text) {
                SetText(child, text);
                return true;
            }
        }
    }
    SetText(id, text);
    return true;
}

bool UiContext::ApplyTextureProperty(
    NodeId id, const VariantValue& value) {
    if (const auto* path = std::get_if<std::string>(&value)) {
        const TextureHandle texture = LoadTexture(*path);
        if (texture == INVALID_TEXTURE) {
            return false;
        }
        SetTexture(id, texture);
        return true;
    }
    double numeric = 0.0;
    if (!VariantToDouble(value, &numeric) || !std::isfinite(numeric) ||
        numeric < 0.0 || numeric >= 18446744073709551616.0 ||
        std::floor(numeric) != numeric) {
        return false;
    }
    SetTexture(
        id, TextureHandle::FromPacked(static_cast<uint64_t>(numeric)));
    return true;
}

bool UiContext::ApplyStyleProperty(
    NodeId id, UiNode* node, UiProperty property,
    const VariantValue& value) {
    if (property == UiProperty::Opacity) {
        double opacity = 0.0;
        if (!VariantToDouble(value, &opacity)) {
            return false;
        }
        node->style.opacity = std::clamp(
            static_cast<float>(opacity), 0.0f, 1.0f);
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
        style_dirty_ = true;
        paint_dirty_ = true;
        return true;
    }
    if (property == UiProperty::BackgroundColor ||
        property == UiProperty::TextColor) {
        UIColor color;
        if (!VariantToColor(value, &color)) {
            return false;
        }
        if (property == UiProperty::BackgroundColor) {
            SetBackgroundColor(id, color);
        } else {
            SetTextColor(id, color);
        }
        return true;
    }
    if (property == UiProperty::Width || property == UiProperty::Height) {
        double number = 0.0;
        if (!VariantToDouble(value, &number)) {
            return false;
        }
        LayoutStyle layout = node->style.layout;
        if (property == UiProperty::Width) {
            layout.width = UiLength::Px(static_cast<float>(number));
        } else {
            layout.height = UiLength::Px(static_cast<float>(number));
        }
        SetLayout(id, layout);
        return true;
    }
    if (property == UiProperty::Position) {
        Vec2 position;
        if (!VariantToVec2(value, &position)) {
            return false;
        }
        LayoutStyle layout = node->style.layout;
        layout.absolute_position = position;
        SetLayout(id, layout);
        return true;
    }
    return false;
}

bool UiContext::ApplyValueProperty(
    NodeId id, UiNode* node, UiProperty property,
    const VariantValue& value) {
    if (property == UiProperty::Value) {
        double numeric = 0.0;
        if (!VariantToDouble(value, &numeric)) {
            return false;
        }
        if (auto* slider = std::get_if<SliderData>(&node->data)) {
            slider->value = std::clamp(
                static_cast<float>(numeric), slider->min, slider->max);
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
            return true;
        }
        if (auto* progress =
                std::get_if<ProgressBarData>(&node->data)) {
            progress->value = std::clamp(
                static_cast<float>(numeric), progress->min,
                progress->max);
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
            return true;
        }
        return false;
    }
    if (property == UiProperty::Checked) {
        bool checked = false;
        if (!VariantToBool(value, &checked)) {
            return false;
        }
        if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            toggle->checked = checked;
            tree_.SetState(id, UiStateFlags::Checked, checked);
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
    }
    return false;
}

bool UiContext::ApplyPropertyValue(
    NodeId id, UiProperty property, const VariantValue& value,
    std::string_view format) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    switch (property) {
        case UiProperty::Visible:
        case UiProperty::Enabled:
            return ApplyActivationProperty(id, property, value);
        case UiProperty::Text:
            return ApplyTextProperty(id, node, value, format);
        case UiProperty::Texture:
            return ApplyTextureProperty(id, value);
        case UiProperty::Opacity:
        case UiProperty::BackgroundColor:
        case UiProperty::TextColor:
        case UiProperty::Width:
        case UiProperty::Height:
        case UiProperty::Position:
            return ApplyStyleProperty(id, node, property, value);
        case UiProperty::Value:
        case UiProperty::Checked:
            return ApplyValueProperty(id, node, property, value);
    }
    return false;
}

void UiContext::UpdateBindings() {
    if (bindings_.empty()) {
        return;
    }
    if (!view_model_) {
        for (RuntimeBinding& binding : bindings_) {
            binding.last_version = UINT64_MAX;
        }
        return;
    }
    std::erase_if(bindings_, [this](const RuntimeBinding& binding) {
        return !tree_.IsAlive(binding.desc.node);
    });
    for (RuntimeBinding& binding : bindings_) {
        const uint64_t version = view_model_->GetVersion(binding.desc.path);
        if (version == binding.last_version) {
            continue;
        }
        VariantValue value;
        if (view_model_->GetValue(binding.desc.path, value)) {
            ApplyPropertyValue(
                binding.desc.node, binding.desc.property, value,
                binding.desc.format);
            binding.last_version = version;
        }
    }
}

}  // namespace leisure
