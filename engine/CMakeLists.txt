set(engine_name leisure_engine)

add_library(${engine_name} STATIC)
target_sources(${engine_name}
    PRIVATE
    src/core/engine.cpp
    src/core/window_factory.cpp
    src/core/platform/desktop/glfw_window.cpp
    src/core/resource_manager.cpp
    src/core/camera.cpp
    src/core/transform.cpp
    src/rhi/rhi_factory.cpp
    src/rhi/backend/vulkan/vulkan_rhi_device.cpp
    src/rhi/backend/vulkan/vulkan_rhi_swapchain.cpp
    src/rhi/backend/vulkan/vulkan_rhi_command_buffer.cpp
    src/rhi/backend/vulkan/vulkan_rhi_sync.cpp
    src/rhi/backend/vulkan/vulkan_rhi_buffer.cpp
    src/rhi/backend/vulkan/vulkan_rhi_shader.cpp
    src/rhi/backend/vulkan/vulkan_rhi_pipeline.cpp
    src/rhi/backend/vulkan/vulkan_rhi_texture.cpp
    src/rhi/backend/vulkan/vulkan_rhi_descriptor.cpp
    src/rhi/backend/vulkan/vulkan_ibl_baker.cpp
    src/render/renderer_impl.cpp
    src/render/shader_compiler.cpp
    src/render/vulkan_shader_module.cpp
    src/scene/scene.cpp
    src/scene/node.cpp
)

# Platform detection and definitions
if(APPLE)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
elseif(WIN32)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
elseif(UNIX AND NOT APPLE)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
endif()

# RHI backend selection (default to Vulkan)
set(LEISURE_RHI_BACKEND "VULKAN" CACHE STRING "RHI backend to use (VULKAN/METAL/D3D12)")
if(${LEISURE_RHI_BACKEND} STREQUAL "VULKAN")
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_VULKAN)
    message(STATUS "RHI Backend: Vulkan")
elseif(${LEISURE_RHI_BACKEND} STREQUAL "METAL")
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_METAL)
    message(STATUS "RHI Backend: Metal")
elseif(${LEISURE_RHI_BACKEND} STREQUAL "D3D12")
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_D3D12)
    message(STATUS "RHI Backend: D3D12")
else()
    message(FATAL_ERROR "Unknown RHI backend: ${LEISURE_RHI_BACKEND}")
endif()

target_include_directories(${engine_name}
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Mark third-party includes as SYSTEM to suppress warnings
target_include_directories(${engine_name} SYSTEM PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/VulkanMemoryAllocator-3.3.0/include
    ${CMAKE_SOURCE_DIR}/third_party/tinygltf-release
)

find_package(Vulkan REQUIRED)
target_link_libraries(${engine_name} PRIVATE Vulkan::Vulkan glfw)
message(STATUS "Vulkan found: ${Vulkan_FOUND}")
message(STATUS "Vulkan version: ${Vulkan_VERSION}")
target_link_libraries(${engine_name} PUBLIC glm::glm)

# VMA configuration
target_compile_definitions(${engine_name} PRIVATE VMA_STATIC_VULKAN_FUNCTIONS=1)
target_compile_definitions(${engine_name} PRIVATE VMA_DYNAMIC_VULKAN_FUNCTIONS=1)

# Set log configs
target_link_libraries(${engine_name} PUBLIC spdlog::spdlog_header_only)
target_compile_definitions(${engine_name}
    PRIVATE
    $<$<CONFIG:Release>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_OFF>
)
target_compile_definitions(${engine_name}
    PRIVATE
    $<$<CONFIG:Debug>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG>
)

# Compiler warning (Only affect leisure_engine)
target_compile_options(${engine_name} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
)
