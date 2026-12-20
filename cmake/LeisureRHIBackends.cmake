include_guard(GLOBAL)

if(EMSCRIPTEN)
    set(LEISURE_RHI_BACKENDS WEBGPU)
elseif(WIN32)
    # A Windows executable can select D3D12 or Vulkan at startup through
    # EngineConfig::graphics_backend. Backend availability is a platform build
    # contract, not a per-configure runtime-default choice.
    set(LEISURE_RHI_BACKENDS D3D12 VULKAN)
elseif(APPLE)
    set(LEISURE_RHI_BACKENDS METAL VULKAN)
elseif(UNIX)
    set(LEISURE_RHI_BACKENDS VULKAN)
else()
    message(FATAL_ERROR "Leisure Engine has no RHI backends for this platform")
endif()

if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS AND NOT TARGET Vulkan::Vulkan)
    find_package(Vulkan REQUIRED)
endif()

message(STATUS "Platform RHI backends: ${LEISURE_RHI_BACKENDS}")
