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
    src/core/performance_stats.cpp
    src/audio/audio_system.cpp
    src/audio/backend/miniaudio/miniaudio_impl.cpp
    src/input/input_system.cpp
    src/animation/animation.cpp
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
    src/render/render_graph.cpp
    src/render/post_processing.cpp
    src/render/deferred_rendering.cpp
    src/render/shader_compiler.cpp
    src/render/vulkan_shader_module.cpp
    src/render/cascaded_shadow_map.cpp
    src/render/local_shadow_map.cpp
    src/physics/physics_types.cpp
    src/physics/backend/jolt/jolt_physics_world.cpp
    src/scene/scene.cpp
    src/scene/node.cpp
    src/terrain/terrain.cpp
    src/ui/imgui_layer.cpp
    src/ui/audio_debug_ui.cpp
    src/ui/performance_stats_ui.cpp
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
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# Mark third-party includes as SYSTEM to suppress warnings
target_include_directories(${engine_name} SYSTEM PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/VulkanMemoryAllocator-3.3.0/include
    ${CMAKE_SOURCE_DIR}/third_party/tinygltf-release
    ${CMAKE_SOURCE_DIR}/third_party/miniaudio
)

target_link_libraries(${engine_name} PRIVATE Vulkan::Vulkan glfw)
target_link_libraries(${engine_name} PRIVATE leisure_imgui)
target_link_libraries(${engine_name} PRIVATE Jolt)
target_link_libraries(${engine_name} PRIVATE slang::slang)
find_package(Threads REQUIRED)
target_link_libraries(${engine_name} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(${engine_name} PRIVATE m)
endif()

set(LEISURE_STB_VORBIS_SOURCE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/stb_vorbis.c")
if(NOT EXISTS "${LEISURE_STB_VORBIS_SOURCE}")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(DOWNLOAD
        "https://raw.githubusercontent.com/mackron/miniaudio/0.11.25/extras/stb_vorbis.c"
        "${LEISURE_STB_VORBIS_SOURCE}"
        EXPECTED_HASH
            "SHA256=4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636"
        STATUS LEISURE_STB_VORBIS_DOWNLOAD_STATUS
        TLS_VERIFY ON)
    list(GET LEISURE_STB_VORBIS_DOWNLOAD_STATUS 0
         LEISURE_STB_VORBIS_DOWNLOAD_CODE)
    if(NOT LEISURE_STB_VORBIS_DOWNLOAD_CODE EQUAL 0)
        list(GET LEISURE_STB_VORBIS_DOWNLOAD_STATUS 1
             LEISURE_STB_VORBIS_DOWNLOAD_MESSAGE)
        message(FATAL_ERROR
            "Failed to download pinned stb_vorbis decoder: "
            "${LEISURE_STB_VORBIS_DOWNLOAD_MESSAGE}")
    endif()
endif()
target_compile_definitions(${engine_name} PRIVATE
    LEISURE_STB_VORBIS_SOURCE="${LEISURE_STB_VORBIS_SOURCE}")
message(STATUS "Vulkan found: ${Vulkan_FOUND}")
message(STATUS "Vulkan version: ${Vulkan_VERSION}")
target_link_libraries(${engine_name} PUBLIC glm::glm)
target_compile_definitions(${engine_name} PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE=1)

get_filename_component(
    LEISURE_SLANGC_FILENAME "${LEISURE_SLANGC_EXECUTABLE}" NAME)
configure_file(
    src/render/shader_compiler_config.h.in
    generated/shader_compiler_config.h
    @ONLY)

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
