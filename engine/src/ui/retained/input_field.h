#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

void ClearInputComposition(InputFieldData& input);
void SetInputCaret(InputFieldData& input, size_t caret, bool extend_selection);
OverlayTextStyle TextStyleFromResolved(const ResolvedStyle& style);

struct InputSelectionRange {
    size_t start = 0;
    size_t end = 0;
    bool active = false;
};

InputSelectionRange GetInputSelection(const InputFieldData& input);
std::optional<OverlayShapedLine> MeasureInputLine(
    std::string_view text, const OverlayTextStyle& style,
    const OverlayShapedLineMeasure& measure);
const OverlayTextCluster* ClusterAt(
    const OverlayShapedLine& shaped, size_t byte_index);
size_t ClampInputBoundary(
    std::string_view text, size_t index,
    const std::optional<OverlayShapedLine>& shaped, bool trailing = false);
std::string BuildInputDisplayText(const InputFieldData& input, size_t anchor);

}  // namespace leisure::retained
