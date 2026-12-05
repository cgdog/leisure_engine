#include "windows_vulkan_loader.h"

#include <windows.h>
#include <delayimp.h>

namespace leisure::detail {
namespace {

uint32_t ResolveImports() {
    // The MSVC delay helper raises these two specific SEH exceptions even
    // when called through its HRESULT entry point. Other faults propagate.
    __try {
        return HRESULT_CODE(__HrLoadAllImportsForDll("vulkan-1.dll"));
    } __except (GetExceptionCode() == VcppException(ERROR_SEVERITY_ERROR, ERROR_MOD_NOT_FOUND) ||
                GetExceptionCode() == VcppException(ERROR_SEVERITY_ERROR, ERROR_PROC_NOT_FOUND)
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return HRESULT_CODE(GetExceptionCode());
    }
}

}  // namespace

uint32_t PrepareWindowsVulkanLoader(const wchar_t* system_module) {
    // The driver supplies the system loader. Keep it resident while the delay
    // helper binds the imported functions and acquires its own reference.
    HMODULE module = LoadLibraryExW(system_module, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return GetLastError();
    const uint32_t error = ResolveImports();
    FreeLibrary(module);
    return error;
}

}  // namespace leisure::detail
