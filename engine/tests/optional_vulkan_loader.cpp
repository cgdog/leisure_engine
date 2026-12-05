#include "rhi/backend/vulkan/windows_vulkan_loader.h"

#include <leisure/rhi/rhi_factory.h>
#include <windows.h>

#include <cstdlib>
#include <iostream>

int main() {
    if (GetModuleHandleW(L"vulkan-1.dll")) {
        std::cerr << "The process loaded the optional Vulkan runtime before main\n";
        return EXIT_FAILURE;
    }
    const auto missing = leisure::detail::PrepareWindowsVulkanLoader(
        L"leisure-absent-vulkan-conformance.dll");
    if (missing != ERROR_MOD_NOT_FOUND || GetModuleHandleW(L"vulkan-1.dll")) {
        std::cerr << "An unavailable system loader did not return error 126\n";
        return EXIT_FAILURE;
    }
    leisure::RHIDeviceConfig config;
    config.backend = leisure::RHIBackend::D3D12;
    config.enable_debug_validation = false;
    config.enable_presentation = false;
    auto device = leisure::CreateRHIDevice(config);
    if (!device || !device->Initialize() || GetModuleHandleW(L"vulkan-1.dll")) {
        std::cerr << "D3D12 did not initialize independently of the Vulkan loader\n";
        return EXIT_FAILURE;
    }
    std::cout << "D3D12 device: " << device->GetDeviceName()
              << "; no Vulkan loader at entry or after device creation\n";
    const auto result = leisure::detail::PrepareWindowsVulkanLoader();
    if (result == ERROR_MOD_NOT_FOUND && !GetModuleHandleW(L"vulkan-1.dll")) {
        std::cout << "The system has no Vulkan loader; missing-runtime path passed\n";
        return EXIT_SUCCESS;
    }
    if (result || !GetModuleHandleW(L"vulkan-1.dll")) {
        std::cerr << "Could not resolve the installed Vulkan loader: " << result << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "Vulkan runtime became resident only after explicit selection\n";
    return EXIT_SUCCESS;
}
