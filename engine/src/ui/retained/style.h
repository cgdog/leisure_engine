#pragma once

#include <leisure/ui/overlay_ui.h>

namespace leisure::retained {

std::optional<UIColor> ParseColorString(std::string_view value);
bool IsThemeTokenString(std::string_view value);
std::string NormalizeThemeToken(std::string_view value);

}  // namespace leisure::retained
