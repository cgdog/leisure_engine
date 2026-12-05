#include "rhi/backend/vulkan/windows_vulkan_loader.h"

#include <leisure/rhi/rhi_factory.h>
#include <windows.h>

#include <cstdlib>
#include <iostream>

namespace leisure::detail {

// Supply only the platform dependency for this test executable. Both device
// implementations come from the production static engine.
uint32_t PrepareWindowsVulkanLoader(const wchar_t*) {
    return ERROR_MOD_NOT_FOUND;
}

}  // namespace leisure::detail

int main() {
    leisure::RHIDeviceConfig config;
    config.enable_debug_validation = false;
    config.enable_presentation = false;
    config.backend = leisure::RHIBackend::Vulkan;
    auto vulkan = leisure::CreateRHIDevice(config);
    if (!vulkan || vulkan->Initialize() || GetModuleHandleW(L"vulkan-1.dll")) {
        std::cerr << "Vulkan did not report an unavailable system loader\n";
        return EXIT_FAILURE;
    }
    vulkan.reset();
    config.backend = leisure::RHIBackend::D3D12;
    auto d3d12 = leisure::CreateRHIDevice(config);
    if (!d3d12 || !d3d12->Initialize() || GetModuleHandleW(L"vulkan-1.dll")) {
        std::cerr << "Vulkan initialization failure blocked D3D12\n";
        return EXIT_FAILURE;
    }
    std::cout << "Unavailable Vulkan returned false. D3D12 device: " << d3d12->GetDeviceName() << '\n';
    return EXIT_SUCCESS;
}
