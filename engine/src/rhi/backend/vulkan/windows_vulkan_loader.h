#pragma once

#include <cstdint>

namespace leisure::detail {

// Returns a Win32 error code, or zero once the selected backend's imports
// are ready. A conformance test can supply an absent system module.
uint32_t PrepareWindowsVulkanLoader(const wchar_t* system_module = L"vulkan-1.dll");

}  // namespace leisure::detail
