#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

bool IsDescendantOrSelf(const UiTree& tree, NodeId node, NodeId ancestor);
bool IsEffectivelyVisibleAndEnabled(const UiTree& tree, NodeId node);
std::string_view WidgetTypeName(WidgetType type);

}  // namespace leisure::retained
