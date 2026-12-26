#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

enum class ScrollbarAxis : uint8_t {
    Horizontal,
    Vertical,
};

struct ScrollbarGeometry {
    bool visible = false;
    UIRect track = {};
    UIRect thumb = {};
    float max_offset = 0.0f;
    float movable_length = 0.0f;
};

ScrollbarGeometry MakeScrollbarGeometry(
    const UiNode& node, const ScrollViewData& scroll, ScrollbarAxis axis);

}  // namespace leisure::retained
