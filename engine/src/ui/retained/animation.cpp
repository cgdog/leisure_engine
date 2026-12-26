#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "animation.h"
#include "binding.h"
#include "geometry.h"
#include "tree.h"

namespace leisure {

using retained::EaseValue;
using retained::InterpolateVariant;
using retained::IsDescendantOrSelf;
using retained::RectHeight;
using retained::RectWidth;
using retained::VariantToColor;
using retained::VariantToDouble;
using retained::VariantToVec2;

float retained::EaseValue(EaseType ease, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (ease) {
        case EaseType::OutQuad:
            return 1.0f - (1.0f - t) * (1.0f - t);
        case EaseType::OutCubic:
            return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
        case EaseType::Linear:
        default:
            return t;
    }
}

static UIColor LerpColor(const UIColor& from, const UIColor& to, float t) {
    return {
        from.r + (to.r - from.r) * t,
        from.g + (to.g - from.g) * t,
        from.b + (to.b - from.b) * t,
        from.a + (to.a - from.a) * t,
    };
}

VariantValue retained::InterpolateVariant(
    const VariantValue& from, const VariantValue& to, float t) {
    double from_number = 0.0;
    double to_number = 0.0;
    if (VariantToDouble(from, &from_number) && VariantToDouble(to, &to_number)) {
        return from_number + (to_number - from_number) * t;
    }
    Vec2 from_vec;
    Vec2 to_vec;
    if (VariantToVec2(from, &from_vec) && VariantToVec2(to, &to_vec)) {
        return from_vec + (to_vec - from_vec) * t;
    }
    UIColor from_color;
    UIColor to_color;
    if (VariantToColor(from, &from_color) && VariantToColor(to, &to_color)) {
        return LerpColor(from_color, to_color, t);
    }
    return t >= 1.0f ? to : from;
}

AnimationId UiContext::StartTween(const TweenDesc& desc) {
    if (!tree_.IsAlive(desc.node) || std::holds_alternative<std::monostate>(desc.to)) {
        return INVALID_ANIMATION;
    }
    AnimationId id = next_animation_id_++;
    if (id == INVALID_ANIMATION) {
        id = next_animation_id_++;
    }
    VariantValue from = desc.from;
    if (std::holds_alternative<std::monostate>(from)) {
        from = ReadAnimProperty(desc.node, desc.property);
    }
    tweens_.push_back(RuntimeTween{
        .id = id,
        .desc = desc,
        .from = std::move(from),
        .elapsed = 0.0f,
    });
    return id;
}

void UiContext::StopAnimation(AnimationId id) {
    if (id == INVALID_ANIMATION) {
        return;
    }
    std::erase_if(tweens_, [id](const RuntimeTween& tween) {
        return tween.id == id;
    });
}

void UiContext::StopAnimations(NodeId node) {
    if (!node.IsValid()) {
        return;
    }
    std::erase_if(tweens_, [this, node](const RuntimeTween& tween) {
        return IsDescendantOrSelf(tree_, tween.desc.node, node);
    });
}

bool UiContext::HasAnimation(AnimationId id) const {
    if (id == INVALID_ANIMATION) {
        return false;
    }
    return std::any_of(
        tweens_.begin(), tweens_.end(),
        [id](const RuntimeTween& tween) { return tween.id == id; });
}

VariantValue UiContext::ReadAnimProperty(
    NodeId id, AnimProperty property) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return {};
    }
    switch (property) {
        case AnimProperty::Opacity:
            return static_cast<double>(node->style.opacity);
        case AnimProperty::PositionX:
            return static_cast<double>(node->style.layout.absolute_position.x);
        case AnimProperty::PositionY:
            return static_cast<double>(node->style.layout.absolute_position.y);
        case AnimProperty::Width:
            if (node->style.layout.width.unit == LengthUnit::Px) {
                return static_cast<double>(node->style.layout.width.value);
            }
            return static_cast<double>(RectWidth(node->layout.border_box));
        case AnimProperty::Height:
            if (node->style.layout.height.unit == LengthUnit::Px) {
                return static_cast<double>(node->style.layout.height.value);
            }
            return static_cast<double>(RectHeight(node->layout.border_box));
        case AnimProperty::BackgroundColor:
            return node->style.background_color;
        case AnimProperty::TextColor:
            return node->style.text_color;
    }
    return {};
}

bool UiContext::ApplyAnimProperty(
    NodeId id, AnimProperty property, const VariantValue& value) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    switch (property) {
        case AnimProperty::Opacity: {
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
        case AnimProperty::PositionX:
        case AnimProperty::PositionY: {
            double position = 0.0;
            if (!VariantToDouble(value, &position)) {
                return false;
            }
            LayoutStyle layout = node->style.layout;
            if (property == AnimProperty::PositionX) {
                layout.absolute_position.x = static_cast<float>(position);
            } else {
                layout.absolute_position.y = static_cast<float>(position);
            }
            node->style.layout = layout;
            tree_.MarkDirty(id, DirtyFlags::Transform | DirtyFlags::Layout |
                                    DirtyFlags::Paint | DirtyFlags::HitTest);
            style_dirty_ = true;
            layout_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::Width:
        case AnimProperty::Height: {
            double size = 0.0;
            if (!VariantToDouble(value, &size)) {
                return false;
            }
            LayoutStyle layout = node->style.layout;
            if (property == AnimProperty::Width) {
                layout.width = UiLength::Px(static_cast<float>(size));
            } else {
                layout.height = UiLength::Px(static_cast<float>(size));
            }
            node->style.layout = layout;
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            style_dirty_ = true;
            layout_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::BackgroundColor: {
            UIColor color;
            if (!VariantToColor(value, &color)) {
                return false;
            }
            node->style.background_color = color;
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::TextColor: {
            UIColor color;
            if (!VariantToColor(value, &color)) {
                return false;
            }
            node->style.text_color = color;
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
    }
    return false;
}

void UiContext::UpdateAnimations(float dt) {
    if (tweens_.empty()) {
        return;
    }
    dt = std::max(0.0f, dt);
    for (RuntimeTween& tween : tweens_) {
        if (!tree_.IsAlive(tween.desc.node)) {
            tween.elapsed = std::numeric_limits<float>::infinity();
            continue;
        }
        tween.elapsed += dt;
        const float local_time = tween.elapsed - std::max(0.0f, tween.desc.delay);
        if (local_time < 0.0f) {
            continue;
        }
        const float duration = std::max(0.0f, tween.desc.duration);
        const float raw_t = duration <= 0.0f ? 1.0f : local_time / duration;
        const float t = EaseValue(tween.desc.ease, raw_t);
        const VariantValue value =
            InterpolateVariant(tween.from, tween.desc.to, t);
        ApplyAnimProperty(tween.desc.node, tween.desc.property, value);
    }
    std::erase_if(tweens_, [](const RuntimeTween& tween) {
        if (!std::isfinite(tween.elapsed)) {
            return true;
        }
        const float local_time = tween.elapsed - std::max(0.0f, tween.desc.delay);
        return local_time >= std::max(0.0f, tween.desc.duration);
    });
}

void UiContext::Update(float dt) {
    UpdateBindings();
    UpdateAnimations(dt);
    ResolveStylesIfNeeded();
    UpdateStyleTransitions(dt);
    LayoutIfNeeded();
}

}  // namespace leisure
