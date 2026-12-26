#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

bool VariantToDouble(const VariantValue& value, double* out);
bool VariantToVec2(const VariantValue& value, Vec2* out);
bool VariantToColor(const VariantValue& value, UIColor* out);

}  // namespace leisure::retained
