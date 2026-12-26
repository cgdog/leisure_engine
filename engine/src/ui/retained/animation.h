#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

float EaseValue(EaseType ease, float t);
VariantValue InterpolateVariant(
    const VariantValue& from, const VariantValue& to, float t);

}  // namespace leisure::retained
