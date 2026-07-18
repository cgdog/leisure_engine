include_guard(GLOBAL)

if(APPLE)
    set(_leisure_platform_default_rhi "METAL")
elseif(WIN32)
    set(_leisure_platform_default_rhi "VULKAN")
else()
    set(_leisure_platform_default_rhi "VULKAN")
endif()

set(LEISURE_RHI_BACKEND "${_leisure_platform_default_rhi}" CACHE STRING
    "Default RHI backend (VULKAN/METAL/D3D12)")
set_property(CACHE LEISURE_RHI_BACKEND PROPERTY STRINGS VULKAN METAL D3D12)

if(DEFINED LEISURE_RHI_BACKENDS)
    set(_leisure_raw_rhi_backends "${LEISURE_RHI_BACKENDS}")
elseif(APPLE)
    set(_leisure_raw_rhi_backends "VULKAN;METAL")
elseif(WIN32)
    set(_leisure_raw_rhi_backends "VULKAN")
else()
    set(_leisure_raw_rhi_backends "${LEISURE_RHI_BACKEND}")
endif()

string(REPLACE "," ";" _leisure_raw_rhi_backends
    "${_leisure_raw_rhi_backends}")
set(_leisure_normalized_rhi_backends)
foreach(_leisure_rhi_backend IN LISTS _leisure_raw_rhi_backends)
    string(STRIP "${_leisure_rhi_backend}" _leisure_rhi_backend)
    if(_leisure_rhi_backend STREQUAL "")
        continue()
    endif()
    string(TOUPPER "${_leisure_rhi_backend}" _leisure_rhi_backend_upper)
    if(NOT _leisure_rhi_backend_upper STREQUAL "VULKAN" AND
       NOT _leisure_rhi_backend_upper STREQUAL "METAL" AND
       NOT _leisure_rhi_backend_upper STREQUAL "D3D12")
        message(FATAL_ERROR "Unknown RHI backend: ${_leisure_rhi_backend}")
    endif()
    list(APPEND _leisure_normalized_rhi_backends
        "${_leisure_rhi_backend_upper}")
endforeach()

if(NOT _leisure_normalized_rhi_backends)
    message(FATAL_ERROR "LEISURE_RHI_BACKENDS must include at least one backend")
endif()

list(REMOVE_DUPLICATES _leisure_normalized_rhi_backends)
set(LEISURE_RHI_BACKENDS "${_leisure_normalized_rhi_backends}" CACHE STRING
    "RHI backends to compile into the engine (semicolon-separated: VULKAN;METAL;D3D12)"
    FORCE)

string(TOUPPER "${LEISURE_RHI_BACKEND}" _leisure_default_rhi_backend)
set(LEISURE_RHI_BACKEND "${_leisure_default_rhi_backend}" CACHE STRING
    "Default RHI backend (VULKAN/METAL/D3D12)"
    FORCE)
set_property(CACHE LEISURE_RHI_BACKEND PROPERTY STRINGS VULKAN METAL D3D12)

if(NOT LEISURE_RHI_BACKEND STREQUAL "VULKAN" AND
   NOT LEISURE_RHI_BACKEND STREQUAL "METAL" AND
   NOT LEISURE_RHI_BACKEND STREQUAL "D3D12")
    message(FATAL_ERROR "Unknown default RHI backend: ${LEISURE_RHI_BACKEND}")
endif()

if("D3D12" IN_LIST LEISURE_RHI_BACKENDS AND NOT WIN32)
    message(FATAL_ERROR "The D3D12 RHI backend is only available on Windows")
endif()

set(_leisure_default_rhi_backend_enabled FALSE)
if("${LEISURE_RHI_BACKEND}" IN_LIST LEISURE_RHI_BACKENDS)
    set(_leisure_default_rhi_backend_enabled TRUE)
endif()
if(NOT _leisure_default_rhi_backend_enabled)
    message(FATAL_ERROR
        "LEISURE_RHI_BACKEND (${LEISURE_RHI_BACKEND}) must be included in "
        "LEISURE_RHI_BACKENDS (${LEISURE_RHI_BACKENDS}).")
endif()

if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS AND NOT TARGET Vulkan::Vulkan)
    find_package(Vulkan REQUIRED)
endif()
