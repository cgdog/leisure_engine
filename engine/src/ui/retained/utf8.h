#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

std::string SanitizeUtf8(std::string_view text, bool* repaired = nullptr);
size_t ClampUtf8Boundary(std::string_view text, size_t index);
size_t PreviousUtf8Boundary(std::string_view text, size_t index);
size_t NextUtf8Boundary(std::string_view text, size_t index);

}  // namespace leisure::retained
