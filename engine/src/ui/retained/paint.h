#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

uint32_t CountVisibleNodes(const UiTree& tree, NodeId id);
UIAnchor TextAnchorFromAlign(TextAlign align);

}  // namespace leisure::retained
