set(engine_name leisure_engine)
get_filename_component(
    LEISURE_ENGINE_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
include("${LEISURE_ENGINE_ROOT_DIR}/cmake/LeisureRHIBackends.cmake")

add_library(${engine_name} STATIC)
target_sources(${engine_name}
    PRIVATE
    src/core/engine.cpp
    src/core/window_factory.cpp
    src/core/platform/desktop/glfw_window.cpp
    src/core/render_asset_manager.cpp
    src/core/resource_manager.cpp
    src/core/camera.cpp
    src/core/transform.cpp
    src/core/performance_stats.cpp
    src/core/localization.cpp
    src/audio/audio_system.cpp
    src/audio/backend/miniaudio/miniaudio_impl.cpp
    src/input/input_system.cpp
    src/animation/animation.cpp
    src/rhi/rhi_factory.cpp
    src/render/renderer_impl.cpp
    src/render/render_graph.cpp
    src/render/post_processing.cpp
    src/render/deferred_rendering.cpp
    src/render/shader_compiler.cpp
    src/render/cascaded_shadow_map.cpp
    src/render/local_shadow_map.cpp
    src/physics/physics_types.cpp
    src/physics/backend/jolt/jolt_physics_world.cpp
    src/scene/scene.cpp
    src/scene/node.cpp
    src/scene/mesh_renderer.cpp
    src/terrain/terrain.cpp
    src/ui/overlay_ui.cpp
    src/ui/overlay_renderer.cpp
    src/ui/audio_debug_ui.cpp
    src/ui/performance_stats_ui.cpp
    src/ui/null_tool_ui_backend.cpp
    src/serialization/serialization_value.cpp
    src/serialization/save_system.cpp
)
set_source_files_properties(
    src/audio/backend/miniaudio/miniaudio_impl.cpp
    PROPERTIES
    COMPILE_OPTIONS
        "$<$<CXX_COMPILER_ID:MSVC>:/W0>;$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>")

# Platform detection and definitions
if(APPLE)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
elseif(WIN32)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
elseif(UNIX AND NOT APPLE)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
endif()

# RHI backend compilation. Runtime selection is controlled by EngineConfig.
if(LEISURE_RHI_BACKEND STREQUAL "METAL")
    target_compile_definitions(${engine_name}
        PUBLIC LEISURE_DEFAULT_RHI_BACKEND_METAL)
elseif(LEISURE_RHI_BACKEND STREQUAL "D3D12")
    target_compile_definitions(${engine_name}
        PUBLIC LEISURE_DEFAULT_RHI_BACKEND_D3D12)
endif()

if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_VULKAN)
    target_sources(${engine_name}
        PRIVATE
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
        src/render/vulkan_shader_module.cpp
        src/ui/imgui_layer.cpp
    )
endif()

if("METAL" IN_LIST LEISURE_RHI_BACKENDS)
    if(NOT APPLE)
        message(FATAL_ERROR "Metal RHI backend is only available on Apple platforms")
    endif()
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_METAL)
    set_source_files_properties(
        src/platform/macos/macos_glfw_metal_surface_bridge.mm
        PROPERTIES
            LANGUAGE CXX
            COMPILE_OPTIONS "-x;objective-c++")
    target_sources(${engine_name}
        PRIVATE
        src/rhi/backend/metal/metal_cpp_impl.cpp
        src/rhi/backend/metal/metal_rhi_backend.cpp
        src/rhi/backend/metal/metal_ibl_baker.cpp
        src/platform/macos/macos_glfw_metal_surface_bridge.mm
        src/ui/metal_imgui_layer.cpp
    )
endif()

if("D3D12" IN_LIST LEISURE_RHI_BACKENDS)
    if(APPLE)
        message(FATAL_ERROR "D3D12 RHI backend is not supported on macOS")
    endif()
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_D3D12)
endif()

message(STATUS "Compiled RHI backends: ${LEISURE_RHI_BACKENDS}")
message(STATUS "Default RHI backend: ${LEISURE_RHI_BACKEND}")

target_include_directories(${engine_name}
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# Mark third-party includes as SYSTEM to suppress warnings
target_include_directories(${engine_name} SYSTEM PRIVATE
    ${LEISURE_ENGINE_ROOT_DIR}/third_party/tinygltf-release
    ${LEISURE_ENGINE_ROOT_DIR}/third_party/imgui-1.92.6
    ${LEISURE_ENGINE_ROOT_DIR}/third_party/miniaudio
)

if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
    target_include_directories(${engine_name} SYSTEM PRIVATE
        ${LEISURE_ENGINE_ROOT_DIR}/third_party/VulkanMemoryAllocator-3.3.0/include
    )
    target_link_libraries(${engine_name} PRIVATE Vulkan::Vulkan glfw)
    target_link_libraries(${engine_name} PRIVATE leisure_imgui)
    target_compile_definitions(${engine_name} PRIVATE
        VMA_STATIC_VULKAN_FUNCTIONS=1
        VMA_DYNAMIC_VULKAN_FUNCTIONS=1)
endif()
if("METAL" IN_LIST LEISURE_RHI_BACKENDS)
    target_include_directories(${engine_name} SYSTEM PRIVATE
        ${LEISURE_ENGINE_ROOT_DIR}/third_party/metal-cpp
    )
    target_link_libraries(${engine_name} PRIVATE leisure_imgui)
    target_link_libraries(${engine_name} PRIVATE
        glfw
        "-framework Foundation"
        "-framework QuartzCore"
        "-framework Metal"
        "-framework AppKit")
    target_compile_options(${engine_name} PRIVATE
        "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
endif()
set(_leisure_has_window_rhi_backend FALSE)
if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS OR
   "METAL" IN_LIST LEISURE_RHI_BACKENDS)
    set(_leisure_has_window_rhi_backend TRUE)
endif()
if(NOT _leisure_has_window_rhi_backend)
    target_link_libraries(${engine_name} PRIVATE glfw)
endif()
target_link_libraries(${engine_name} PRIVATE Jolt)
target_link_libraries(${engine_name} PRIVATE leisure_tinyexr ktx_read)
target_link_libraries(${engine_name} PRIVATE slang::slang)
find_package(Threads REQUIRED)
target_link_libraries(${engine_name} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(${engine_name} PRIVATE m)
endif()

set(LEISURE_STB_VORBIS_SOURCE
    "${LEISURE_ENGINE_ROOT_DIR}/third_party/stb_vorbis/stb_vorbis.c")
target_compile_definitions(${engine_name} PRIVATE
    LEISURE_STB_VORBIS_SOURCE="${LEISURE_STB_VORBIS_SOURCE}")
if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
    message(STATUS "Vulkan found: ${Vulkan_FOUND}")
    message(STATUS "Vulkan version: ${Vulkan_VERSION}")
endif()
target_link_libraries(${engine_name} PUBLIC glm::glm)
target_compile_definitions(${engine_name} PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE=1)

get_filename_component(
    LEISURE_SLANGC_FILENAME "${LEISURE_SLANGC_EXECUTABLE}" NAME)
configure_file(
    src/render/shader_compiler_config.h.in
    generated/shader_compiler_config.h
    @ONLY)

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
