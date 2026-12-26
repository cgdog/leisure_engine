set(engine_name leisure_engine)
get_filename_component(
    LEISURE_ENGINE_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
include("${LEISURE_ENGINE_ROOT_DIR}/cmake/LeisureRHIBackends.cmake")

add_library(${engine_name} STATIC)
target_sources(${engine_name}
    PRIVATE
    src/core/engine.cpp
    src/core/world.cpp
    src/core/build_contract.cpp
    src/core/window_factory.cpp
    src/core/frame_scheduler.cpp
    src/core/runtime_paths.cpp
    src/core/resource_locator.cpp
    src/core/model_importer_registry.cpp
    src/core/render_asset_manager.cpp
    src/core/resource_manager.cpp
    src/core/gaussian_asset.cpp
    src/render/gaussian_splat_renderer.cpp
    src/core/texture_mip_chain.cpp
    src/core/camera.cpp
    src/core/transform.cpp
    src/core/memory.cpp
    src/core/performance_stats.cpp
    src/core/localization.cpp
    src/tooling/screenshot_writer.cpp
    src/audio/audio_system.cpp
    src/audio/backend/miniaudio/miniaudio_impl.cpp
    src/input/input_system.cpp
    src/animation/animation.cpp
    src/rhi/rhi_factory.cpp
    src/render/renderer_impl.h
    src/render/renderer_impl.cpp
    src/render/render_texture.cpp
    src/render/render_graph.cpp
    src/render/post_processing.cpp
    src/render/post_process_history.cpp
    src/render/post_process_asset.cpp
    src/render/deferred_rendering.cpp
    src/render/particle_system.cpp
    src/render/shader_asset.cpp
    src/render/cascaded_shadow_map.cpp
    src/render/local_shadow_map.cpp
    src/physics/physics_types.cpp
    src/physics/backend/jolt/jolt_physics_world.cpp
    src/scene/scene.cpp
    src/scene/node.cpp
    src/scene/mesh_renderer.cpp
    src/terrain/terrain.cpp
    src/ui/retained_overlay_ui.cpp
    src/ui/retained/animation.cpp
    src/ui/retained/binding.cpp
    src/ui/retained/context.cpp
    src/ui/retained/document.cpp
    src/ui/retained/document_json.cpp
    src/ui/retained/document_node.cpp
    src/ui/retained/document_style.cpp
    src/ui/retained/document_values.cpp
    src/ui/retained/events.cpp
    src/ui/retained/grid_layout.cpp
    src/ui/retained/input_field.cpp
    src/ui/retained/inspector.cpp
    src/ui/retained/layout.cpp
    src/ui/retained/navigation.cpp
    src/ui/retained/paint.cpp
    src/ui/retained/scroll_view.cpp
    src/ui/retained/scrollbar.cpp
    src/ui/retained/stack_layout.cpp
    src/ui/retained/style.cpp
    src/ui/retained/text_layout.cpp
    src/ui/retained/tree.cpp
    src/ui/retained/utf8.cpp
    src/ui/retained/widgets.cpp
    src/ui/overlay_ui.cpp
    src/ui/overlay_renderer.cpp
    src/ui/overlay_text_layout.cpp
    src/ui/imgui_layer.cpp
    src/ui/audio_debug_ui.cpp
    src/ui/performance_stats_ui.cpp
    src/ui/null_tool_ui_backend.cpp
    src/serialization/serialization_value.cpp
    src/serialization/save_system.cpp
)
if(MSVC)
    # The backend-neutral renderer intentionally compiles all shader/material,
    # RenderGraph, and threaded-recording paths into one implementation unit.
    # Combined-backend Debug builds exceed COFF's default section limit.
    set_source_files_properties(src/render/renderer_impl.cpp
        PROPERTIES COMPILE_OPTIONS "/bigobj")
endif()
set_source_files_properties(
    src/audio/backend/miniaudio/miniaudio_impl.cpp
    PROPERTIES
        COMPILE_OPTIONS
        "$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>")

# Platform detection and definitions
if(EMSCRIPTEN)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_WEB)
    target_sources(${engine_name} PRIVATE
        src/core/platform/web/web_window.cpp
        src/render/web_shader_artifact.cpp)
else()
    target_compile_definitions(${engine_name} PRIVATE LEISURE_PLATFORM_DESKTOP)
    target_sources(${engine_name} PRIVATE
        src/core/platform/desktop/glfw_window.cpp
        src/core/platform/desktop/framebuffer_transparency_transaction.h
        src/core/platform/desktop/startup_topmost_lease.h
        src/render/shader_compiler.cpp
        src/render/slang_shader_artifact.cpp)
    target_link_libraries(${engine_name} PRIVATE slang::slang)
    find_package(Threads REQUIRED)
    target_link_libraries(${engine_name} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()
if(WIN32)
    target_sources(${engine_name} PRIVATE src/ui/windows_text_shaper.cpp)
    target_link_libraries(${engine_name} PUBLIC Shell32 Imm32 Dwmapi PRIVATE dwrite)
endif()

# Compile every backend supported by the target platform. Runtime selection is
# controlled exclusively by EngineConfig::graphics_backend.
if("WEBGPU" IN_LIST LEISURE_RHI_BACKENDS)
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_WEBGPU)
    target_sources(${engine_name} PRIVATE
        src/rhi/backend/webgpu/webgpu_device.cpp
        src/rhi/backend/webgpu/webgpu_resources.cpp
        src/rhi/backend/webgpu/webgpu_pipeline.cpp
        src/rhi/backend/webgpu/webgpu_commands.cpp
        src/rhi/backend/webgpu/webgpu_ibl.cpp
        src/ui/webgpu_imgui_layer.cpp)
    target_link_libraries(${engine_name} PRIVATE leisure_webgpu leisure_imgui)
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
        src/ui/vulkan_imgui_layer.cpp
    )
    if(WIN32)
        target_sources(${engine_name}
            PRIVATE
            src/rhi/backend/vulkan/windows_vulkan_alpha_compositor.cpp
        )
        target_link_libraries(${engine_name} PRIVATE d3d11 dcomp dxgi)
    endif()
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
        src/rhi/backend/metal/metal_rhi_utils.cpp
        src/rhi/backend/metal/metal_rhi_device.cpp
        src/rhi/backend/metal/metal_rhi_resources.cpp
        src/rhi/backend/metal/metal_rhi_pipeline.cpp
        src/rhi/backend/metal/metal_rhi_command_buffer.cpp
        src/rhi/backend/metal/metal_ibl_baker.cpp
        src/platform/macos/macos_glfw_metal_surface_bridge.mm
        src/ui/metal_imgui_layer.cpp
    )
endif()

if("D3D12" IN_LIST LEISURE_RHI_BACKENDS)
    if(NOT WIN32)
        message(FATAL_ERROR "D3D12 RHI backend is only available on Windows")
    endif()
    target_compile_definitions(${engine_name} PRIVATE LEISURE_RHI_D3D12)
    set(_leisure_d3d12_backend_sources
        src/rhi/backend/d3d12/d3d12_rhi_backend.cpp
        src/rhi/backend/d3d12/d3d12_rhi_device.cpp
        src/rhi/backend/d3d12/d3d12_rhi_sync.cpp
        src/rhi/backend/d3d12/d3d12_rhi_buffer.cpp
        src/rhi/backend/d3d12/d3d12_rhi_texture.cpp
        src/rhi/backend/d3d12/d3d12_rhi_command_buffer.cpp
        src/rhi/backend/d3d12/d3d12_rhi_pipeline.cpp
        src/rhi/backend/d3d12/d3d12_rhi_descriptor.cpp
        src/rhi/backend/d3d12/d3d12_ibl_baker.cpp
    )
    set(_leisure_d3d12ma_source
        ${LEISURE_ENGINE_ROOT_DIR}/third_party/D3D12MemoryAllocator-3.2.0/src/D3D12MemAlloc.cpp)
    target_sources(${engine_name}
        PRIVATE
        ${_leisure_d3d12_backend_sources}
        src/ui/d3d12_imgui_layer.cpp
        ${_leisure_d3d12ma_source}
    )
    if(MSVC)
        set_source_files_properties(${_leisure_d3d12ma_source}
            PROPERTIES COMPILE_OPTIONS
                "/wd4100;/wd4189;/wd4324;/wd4505;/wd4701")
    endif()
    target_include_directories(${engine_name} SYSTEM PRIVATE
        ${LEISURE_ENGINE_ROOT_DIR}/third_party/D3D12MemoryAllocator-3.2.0/include
    )
    target_link_libraries(${engine_name} PRIVATE
        d3d12 dcomp dxgi dxguid Psapi glfw leisure_imgui)
    if(LEISURE_ENABLE_D3D12_ADDRESS_SANITIZER)
        if(NOT MSVC)
            message(FATAL_ERROR
                "LEISURE_ENABLE_D3D12_ADDRESS_SANITIZER requires MSVC")
        endif()
        set_source_files_properties(
            ${_leisure_d3d12_backend_sources}
            PROPERTIES
                COMPILE_OPTIONS "/fsanitize=address"
                COMPILE_DEFINITIONS "_DISABLE_STL_ANNOTATION")
        target_link_options(${engine_name} INTERFACE /INCREMENTAL:NO)
    endif()
endif()

message(STATUS "Compiled RHI backends: ${LEISURE_RHI_BACKENDS}")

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
    if(WIN32 AND MSVC)
        target_sources(${engine_name} PRIVATE
            src/rhi/backend/vulkan/windows_vulkan_loader.cpp)
        target_link_libraries(${engine_name} PRIVATE delayimp)
        target_link_options(${engine_name} INTERFACE "/DELAYLOAD:vulkan-1.dll")
    endif()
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
target_link_libraries(${engine_name} PRIVATE Jolt)
target_link_libraries(${engine_name} PRIVATE leisure_tinyexr ktx_read leisure_ufbx)
if(WIN32)
    target_link_libraries(${engine_name} PRIVATE winmm)
endif()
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

# Keep diagnostics visible in the browser console for the optimized Web build.
target_link_libraries(${engine_name} PUBLIC spdlog::spdlog_header_only)
if(EMSCRIPTEN)
    set(leisure_release_log_level SPDLOG_LEVEL_INFO)
else()
    set(leisure_release_log_level SPDLOG_LEVEL_OFF)
endif()
target_compile_definitions(${engine_name}
    PRIVATE
    $<$<CONFIG:Release>:SPDLOG_ACTIVE_LEVEL=${leisure_release_log_level}>
    $<$<CONFIG:Debug>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG>
)

# Engine code uses explicit type tokens/backend identities and result objects.
# Keep these architectural constraints compiler-enforced so RTTI or exception
# control flow cannot silently return in a later change.
target_compile_definitions(${engine_name} PRIVATE
    JSON_NOEXCEPTION=1
)
target_compile_options(${engine_name} PRIVATE
    $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/GR- /EHs-c- /wd4530>
    $<$<COMPILE_LANG_AND_ID:CXX,AppleClang,Clang,GNU>:-fno-rtti -fno-exceptions>
)

# Compiler warning (Only affect leisure_engine)
target_compile_options(${engine_name} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
)

if(LEISURE_ENABLE_ADDRESS_SANITIZER)
    if(MSVC)
        target_compile_options(${engine_name} PRIVATE /fsanitize=address)
        # Keep MSVC STL ABI annotations consistent with uninstrumented fetched
        # libraries while still instrumenting all engine-owned memory accesses.
        target_compile_definitions(${engine_name} PRIVATE
            _DISABLE_STL_ANNOTATION)
        # Consumers of the static library perform the final link. Incremental
        # linking is incompatible with MSVC AddressSanitizer.
        target_link_options(${engine_name} INTERFACE /INCREMENTAL:NO)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${engine_name} PRIVATE
            -fsanitize=address -fno-omit-frame-pointer)
        target_link_options(${engine_name} INTERFACE -fsanitize=address)
    else()
        message(FATAL_ERROR
            "LEISURE_ENABLE_ADDRESS_SANITIZER is unsupported by ${CMAKE_CXX_COMPILER_ID}")
    endif()
endif()

if(LEISURE_BUILD_BENCHMARKS)
    add_executable(leisure_ownership_benchmarks)
    target_sources(leisure_ownership_benchmarks
        PRIVATE
            benchmarks/ownership_benchmarks.cpp
    )
    target_link_libraries(leisure_ownership_benchmarks
        PRIVATE
            leisure_engine
    )
endif()

if(LEISURE_BUILD_TESTS)
    add_executable(leisure_rhi_conformance_tests tests/rhi_conformance_tests.cpp)
    target_link_libraries(leisure_rhi_conformance_tests PRIVATE leisure_engine GTest::gtest)
endif()

if(LEISURE_BUILD_TESTS AND NOT EMSCRIPTEN)
    foreach(path_suite utf8_path shader_unicode_path)
        add_executable(leisure_${path_suite}_tests tests/${path_suite}_tests.cpp)
        target_link_libraries(leisure_${path_suite}_tests PRIVATE leisure_engine GTest::gtest_main)
        target_include_directories(leisure_${path_suite}_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_compile_options(leisure_${path_suite}_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
        add_test(NAME leisure_${path_suite}_tests COMMAND leisure_${path_suite}_tests)
        set_tests_properties(leisure_${path_suite}_tests PROPERTIES TIMEOUT 120)
    endforeach()
    add_executable(leisure_shader_asset_tests)
    target_sources(leisure_shader_asset_tests
        PRIVATE
            tests/shader_asset_tests.cpp
    )
    target_link_libraries(leisure_shader_asset_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    target_include_directories(leisure_shader_asset_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_definitions(leisure_shader_asset_tests
        PRIVATE
            LEISURE_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    add_test(
        NAME leisure_shader_asset_tests
        COMMAND leisure_shader_asset_tests
    )

    add_executable(leisure_audio_system_tests tests/audio_system_tests.cpp)
    target_link_libraries(leisure_audio_system_tests PRIVATE leisure_engine GTest::gtest_main)
    add_test(NAME leisure_audio_system_tests COMMAND leisure_audio_system_tests)

    add_executable(leisure_resource_locator_tests)
    add_executable(leisure_gaussian_tests tests/gaussian_asset_tests.cpp)
    target_link_libraries(leisure_gaussian_tests PRIVATE leisure_engine GTest::gtest_main)
    add_test(NAME leisure_gaussian_tests COMMAND leisure_gaussian_tests)
    add_executable(leisure_gaussian_gpu_tests tests/gaussian_gpu_tests.cpp)
    target_link_libraries(leisure_gaussian_gpu_tests PRIVATE leisure_engine GTest::gtest_main)
    target_include_directories(leisure_gaussian_gpu_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(leisure_gaussian_gpu_tests PRIVATE
        LEISURE_GAUSSIAN_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders/gaussian_splatting")
    add_test(NAME leisure_gaussian_gpu_tests COMMAND leisure_gaussian_gpu_tests)
    target_sources(leisure_resource_locator_tests
        PRIVATE
            tests/resource_locator_tests.cpp
    )
    target_link_libraries(leisure_resource_locator_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_resource_locator_tests
        COMMAND leisure_resource_locator_tests
    )

    add_executable(leisure_runtime_paths_tests)
    target_sources(leisure_runtime_paths_tests
        PRIVATE
            tests/runtime_paths_tests.cpp
    )
    target_link_libraries(leisure_runtime_paths_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_runtime_paths_tests
        COMMAND leisure_runtime_paths_tests
    )

    add_executable(leisure_scene_hierarchy_tests)
    target_sources(leisure_scene_hierarchy_tests
        PRIVATE
            tests/scene_hierarchy_tests.cpp
    )
    target_link_libraries(leisure_scene_hierarchy_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_scene_hierarchy_tests
        COMMAND leisure_scene_hierarchy_tests
    )

    add_executable(leisure_world_tests)
    target_sources(leisure_world_tests
        PRIVATE
            tests/world_tests.cpp
    )
    target_link_libraries(leisure_world_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_world_tests
        COMMAND leisure_world_tests
    )

    add_executable(leisure_render_graph_tests)
    target_sources(leisure_render_graph_tests
        PRIVATE
            tests/render_graph_tests.cpp
    )
    target_link_libraries(leisure_render_graph_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_render_graph_tests
        COMMAND leisure_render_graph_tests
    )

    add_executable(leisure_render_texture_tests)
    target_sources(leisure_render_texture_tests
        PRIVATE
            tests/render_texture_tests.cpp
    )
    target_link_libraries(leisure_render_texture_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_render_texture_tests
        COMMAND leisure_render_texture_tests
    )

    add_executable(leisure_renderer_transient_pool_tests)
    target_sources(leisure_renderer_transient_pool_tests
        PRIVATE
            tests/renderer_transient_pool_tests.cpp
    )
    target_link_libraries(leisure_renderer_transient_pool_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    target_include_directories(leisure_renderer_transient_pool_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    add_test(
        NAME leisure_renderer_transient_pool_tests
        COMMAND leisure_renderer_transient_pool_tests
    )

    add_executable(leisure_shader_reflection_tests)
    target_sources(leisure_shader_reflection_tests
        PRIVATE
            tests/shader_reflection_tests.cpp
    )
    target_compile_definitions(leisure_shader_reflection_tests
        PRIVATE
            LEISURE_ENGINE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_include_directories(leisure_shader_reflection_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(leisure_shader_reflection_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_shader_reflection_tests
        COMMAND leisure_shader_reflection_tests
    )

    add_executable(leisure_window_native_handle_tests)
    target_sources(leisure_window_native_handle_tests
        PRIVATE
            tests/window_native_handle_tests.cpp
    )
    target_link_libraries(leisure_window_native_handle_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_window_native_handle_tests
        COMMAND leisure_window_native_handle_tests
    )

    add_executable(leisure_transform_tests)
    target_sources(leisure_transform_tests
        PRIVATE
            tests/transform_tests.cpp
    )
    target_link_libraries(leisure_transform_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_transform_tests
        COMMAND leisure_transform_tests
    )

    add_executable(leisure_resource_manager_tests)
    target_sources(leisure_resource_manager_tests
        PRIVATE
            tests/resource_manager_tests.cpp
    )
    target_link_libraries(leisure_resource_manager_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_resource_manager_tests
        COMMAND leisure_resource_manager_tests
    )

    add_executable(leisure_serialization_tests)
    target_sources(leisure_serialization_tests
        PRIVATE
            tests/serialization_tests.cpp
    )
    target_link_libraries(leisure_serialization_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_serialization_tests
        COMMAND leisure_serialization_tests
    )

    add_executable(leisure_localization_tests)
    target_sources(leisure_localization_tests
        PRIVATE
            tests/localization_tests.cpp
    )
    target_link_libraries(leisure_localization_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_localization_tests
        COMMAND leisure_localization_tests
    )

    add_executable(leisure_input_event_tests)
    target_sources(leisure_input_event_tests
        PRIVATE
            tests/input_event_tests.cpp
    )
    target_link_libraries(leisure_input_event_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_input_event_tests
        COMMAND leisure_input_event_tests
    )

    add_executable(leisure_retained_overlay_ui_tests)
    target_sources(leisure_retained_overlay_ui_tests
        PRIVATE
            tests/retained_overlay_ui_tests.cpp
            tests/overlay_clip_geometry_tests.cpp
            tests/retained_text_wrap_tests.cpp
    )
    target_compile_options(leisure_retained_overlay_ui_tests PRIVATE
        $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/GR->
        $<$<COMPILE_LANG_AND_ID:CXX,AppleClang,Clang,GNU>:-fno-rtti>
    )
    if(WIN32)
        target_sources(leisure_retained_overlay_ui_tests PRIVATE tests/windows_text_shaper_tests.cpp)
    endif()
    target_include_directories(leisure_retained_overlay_ui_tests
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(leisure_retained_overlay_ui_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_retained_overlay_ui_tests
        COMMAND leisure_retained_overlay_ui_tests
    )

    add_executable(leisure_performance_stats_tests)
    target_sources(leisure_performance_stats_tests
        PRIVATE
            tests/performance_stats_tests.cpp
    )
    target_link_libraries(leisure_performance_stats_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_performance_stats_tests
        COMMAND leisure_performance_stats_tests
    )

    add_executable(leisure_memory_tests)
    target_sources(leisure_memory_tests
        PRIVATE
            tests/memory_tests.cpp
    )
    target_link_libraries(leisure_memory_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_memory_tests
        COMMAND leisure_memory_tests
    )

    add_executable(leisure_lock_free_queue_tests)
    target_sources(leisure_lock_free_queue_tests
        PRIVATE
            tests/lock_free_queue_tests.cpp
    )
    target_link_libraries(leisure_lock_free_queue_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_lock_free_queue_tests
        COMMAND leisure_lock_free_queue_tests
    )

    add_executable(leisure_rhi_capabilities_tests)
    target_sources(leisure_rhi_capabilities_tests
        PRIVATE
            tests/rhi_capabilities_tests.cpp
    )
    target_link_libraries(leisure_rhi_capabilities_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_rhi_capabilities_tests
        COMMAND leisure_rhi_capabilities_tests
    )

    add_executable(leisure_rhi_texture_format_tests)
    target_sources(leisure_rhi_texture_format_tests
        PRIVATE
            tests/rhi_texture_format_tests.cpp
    )
    target_link_libraries(leisure_rhi_texture_format_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
        target_compile_definitions(leisure_rhi_texture_format_tests
            PRIVATE LEISURE_RHI_FORMAT_TESTS_WITH_VULKAN)
        target_include_directories(leisure_rhi_texture_format_tests
            PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/src
        )
        target_link_libraries(leisure_rhi_texture_format_tests
            PRIVATE Vulkan::Vulkan)
    endif()
    add_test(
        NAME leisure_rhi_texture_format_tests
        COMMAND leisure_rhi_texture_format_tests
    )

    add_executable(leisure_rhi_buffer_readback_tests)
    target_sources(leisure_rhi_buffer_readback_tests
        PRIVATE
            tests/rhi_buffer_readback_tests.cpp
    )
    target_link_libraries(leisure_rhi_buffer_readback_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_rhi_buffer_readback_tests
        COMMAND leisure_rhi_buffer_readback_tests
    )

    add_executable(leisure_rhi_texture_readback_tests)
    target_sources(leisure_rhi_texture_readback_tests
        PRIVATE
            tests/rhi_texture_readback_tests.cpp
    )
    target_link_libraries(leisure_rhi_texture_readback_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_rhi_texture_readback_tests
        COMMAND leisure_rhi_texture_readback_tests
    )

    add_test(
        NAME leisure_rhi_conformance_tests
        COMMAND leisure_rhi_conformance_tests
            --artifact-dir
            ${CMAKE_BINARY_DIR}/test_artifacts/rhi_conformance
    )
    set_tests_properties(
        leisure_rhi_conformance_tests
        PROPERTIES
            LABELS "rhi_conformance_offscreen"
            FIXTURES_SETUP leisure_rhi_conformance_artifacts
    )
    add_test(
        NAME leisure_rhi_conformance_summary_check
        COMMAND
            ${Python3_EXECUTABLE}
            "${LEISURE_ENGINE_ROOT_DIR}/tools/rhi_conformance_summary_check.py"
            --summary
            ${CMAKE_BINARY_DIR}/test_artifacts/rhi_conformance/summary.json
    )
    set_tests_properties(
        leisure_rhi_conformance_summary_check
        PROPERTIES
            LABELS "rhi_conformance_offscreen;rhi_conformance_artifacts"
            FIXTURES_REQUIRED leisure_rhi_conformance_artifacts
    )
    if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
        add_test(
            NAME leisure_rhi_conformance_vulkan
            COMMAND leisure_rhi_conformance_tests
                --artifact-dir
                ${CMAKE_BINARY_DIR}/test_artifacts/rhi_conformance/vulkan
                --gtest_filter=CompiledBackends/RHIConformanceTest.*/*Vulkan
        )
        set_tests_properties(
            leisure_rhi_conformance_vulkan
            PROPERTIES
                LABELS
                    "rhi_conformance_offscreen;rhi_conformance_backend_vulkan"
        )
    endif()
    if("D3D12" IN_LIST LEISURE_RHI_BACKENDS)
        add_test(
            NAME leisure_rhi_conformance_d3d12
            COMMAND leisure_rhi_conformance_tests
                --artifact-dir
                ${CMAKE_BINARY_DIR}/test_artifacts/rhi_conformance/d3d12
                --gtest_filter=CompiledBackends/RHIConformanceTest.*/*D3D12
        )
        set_tests_properties(
            leisure_rhi_conformance_d3d12
            PROPERTIES
                LABELS
                    "rhi_conformance_offscreen;rhi_conformance_backend_d3d12"
        )
        add_test(
            NAME leisure_rhi_conformance_d3d12_warp
            COMMAND leisure_rhi_conformance_tests
                --artifact-dir
                ${CMAKE_BINARY_DIR}/test_artifacts/rhi_conformance/d3d12_warp
                --gtest_filter=CompiledBackends/RHIConformanceTest.*/*D3D12
        )
        set_tests_properties(
            leisure_rhi_conformance_d3d12_warp
            PROPERTIES
                ENVIRONMENT "LEISURE_D3D12_ADAPTER=warp"
                LABELS
                    "rhi_conformance_offscreen;rhi_conformance_backend_d3d12;rhi_conformance_adapter_warp"
        )
    endif()
    if("METAL" IN_LIST LEISURE_RHI_BACKENDS)
        add_test(
            NAME leisure_rhi_conformance_metal
            COMMAND leisure_rhi_conformance_tests
                --artifact-dir
                ${CMAKE_BINARY_DIR}/test_artifacts/rhi_conformance/metal
                --gtest_filter=CompiledBackends/RHIConformanceTest.*/*Metal
        )
        set_tests_properties(
            leisure_rhi_conformance_metal
            PROPERTIES
                LABELS
                    "rhi_conformance_offscreen;rhi_conformance_backend_metal"
        )
    endif()

    add_executable(leisure_rhi_window_conformance)
    target_sources(leisure_rhi_window_conformance
        PRIVATE
            tests/rhi_window_conformance.cpp
    )
    target_link_libraries(leisure_rhi_window_conformance
        PRIVATE
            leisure_engine
    )
    add_test(
        NAME leisure_rhi_window_conformance_self_test
        COMMAND leisure_rhi_window_conformance --self-test
    )
    set_tests_properties(
        leisure_rhi_window_conformance_self_test
        PROPERTIES
            LABELS "rhi_conformance_window_config"
    )
    add_test(
        NAME leisure_rhi_window_conformance_dry_run
        COMMAND leisure_rhi_window_conformance
            --dry-run
            --artifact-dir
            ${CMAKE_BINARY_DIR}/test_artifacts/rhi_window_conformance_dry_run
            --backend
            all
    )
    set_tests_properties(
        leisure_rhi_window_conformance_dry_run
        PROPERTIES
            LABELS "rhi_conformance_window_config"
            FIXTURES_SETUP leisure_rhi_window_conformance_dry_run_artifacts
    )
    add_test(
        NAME leisure_rhi_window_conformance_dry_run_summary_check
        COMMAND
            ${Python3_EXECUTABLE}
            "${LEISURE_ENGINE_ROOT_DIR}/tools/rhi_window_conformance_summary_check.py"
            --summary
            ${CMAKE_BINARY_DIR}/test_artifacts/rhi_window_conformance_dry_run/summary.json
            --expected-mode
            dry-run
    )
    set_tests_properties(
        leisure_rhi_window_conformance_dry_run_summary_check
        PROPERTIES
            LABELS "rhi_conformance_window_config"
            FIXTURES_REQUIRED
                leisure_rhi_window_conformance_dry_run_artifacts
    )
    if(LEISURE_ENABLE_RHI_WINDOW_CONFORMANCE)
        if(WIN32 AND MSVC AND "VULKAN" IN_LIST LEISURE_RHI_BACKENDS AND
                "D3D12" IN_LIST LEISURE_RHI_BACKENDS)
            add_executable(leisure_optional_vulkan_loader tests/optional_vulkan_loader.cpp)
            target_include_directories(leisure_optional_vulkan_loader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
            target_link_libraries(leisure_optional_vulkan_loader PRIVATE leisure_engine)
            add_test(NAME leisure_optional_vulkan_loader COMMAND leisure_optional_vulkan_loader)
            set_tests_properties(leisure_optional_vulkan_loader PROPERTIES LABELS "rhi;windows;conformance")
            add_executable(leisure_missing_vulkan_runtime tests/missing_vulkan_runtime.cpp)
            target_include_directories(leisure_missing_vulkan_runtime PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
            target_link_libraries(leisure_missing_vulkan_runtime PRIVATE leisure_engine)
            add_test(NAME leisure_missing_vulkan_runtime COMMAND leisure_missing_vulkan_runtime)
            set_tests_properties(leisure_missing_vulkan_runtime PROPERTIES LABELS "rhi;windows;conformance")
        endif()
        add_executable(leisure_shadow_receiver_conformance tests/shadow_receiver_conformance.cpp)
        target_link_libraries(leisure_shadow_receiver_conformance PRIVATE leisure_engine)
        leisure_copy_runtime_assets(leisure_shadow_receiver_conformance
            ASSET_ROOT "${LEISURE_ENGINE_ROOT_DIR}/examples/directional_shadow/assets"
            DESTINATION "$<TARGET_FILE_DIR:leisure_shadow_receiver_conformance>/shadow_fixture")
        foreach(backend IN LISTS LEISURE_RHI_BACKENDS)
            string(TOLOWER "${backend}" backend_name)
            add_test(NAME leisure_shadow_receiver_${backend_name}
                COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_shadow_receiver.py"
                    "$<TARGET_FILE:leisure_shadow_receiver_conformance>" "${backend_name}"
                    "${CMAKE_BINARY_DIR}/test_artifacts/receiver_${backend_name}")
            set_tests_properties(leisure_shadow_receiver_${backend_name} PROPERTIES
                LABELS "rhi_conformance_window" TIMEOUT 90)
        endforeach()
        add_executable(leisure_hidden_application_shutdown tests/hidden_application_shutdown.cpp)
        target_link_libraries(leisure_hidden_application_shutdown PRIVATE leisure_engine)
        add_test(NAME leisure_hidden_application_shutdown COMMAND leisure_hidden_application_shutdown)
        set_tests_properties(leisure_hidden_application_shutdown PROPERTIES
            LABELS "rhi_conformance_window" TIMEOUT 90)
        add_test(
            NAME leisure_rhi_window_conformance
            COMMAND leisure_rhi_window_conformance
                --artifact-dir
                ${CMAKE_BINARY_DIR}/test_artifacts/rhi_window_conformance
                --backend
                all
        )
        set_tests_properties(
            leisure_rhi_window_conformance
            PROPERTIES
                LABELS "rhi_conformance_window"
                FIXTURES_SETUP leisure_rhi_window_conformance_artifacts
        )
        add_test(
            NAME leisure_rhi_window_conformance_summary_check
            COMMAND
                ${Python3_EXECUTABLE}
                "${LEISURE_ENGINE_ROOT_DIR}/tools/rhi_window_conformance_summary_check.py"
                --summary
                ${CMAKE_BINARY_DIR}/test_artifacts/rhi_window_conformance/summary.json
                --expected-mode
                window
                --require-passed
        )
        set_tests_properties(
            leisure_rhi_window_conformance_summary_check
            PROPERTIES
                LABELS "rhi_conformance_window"
                FIXTURES_REQUIRED leisure_rhi_window_conformance_artifacts
        )
    endif()

    add_executable(leisure_platform_event_diagnostics_tests
        tests/platform_event_diagnostics_tests.cpp)
    target_include_directories(leisure_platform_event_diagnostics_tests
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(leisure_platform_event_diagnostics_tests
        PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_OFF)
    target_link_libraries(leisure_platform_event_diagnostics_tests
        PRIVATE leisure_engine)
    add_test(NAME leisure_platform_event_diagnostics_tests
        COMMAND leisure_platform_event_diagnostics_tests)

    add_executable(leisure_frame_scheduler_tests)
    target_sources(leisure_frame_scheduler_tests
        PRIVATE
            tests/frame_scheduler_tests.cpp
    )
    target_include_directories(leisure_frame_scheduler_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(leisure_frame_scheduler_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_frame_scheduler_tests
        COMMAND leisure_frame_scheduler_tests
    )

    add_executable(leisure_screenshot_writer_tests)
    target_sources(leisure_screenshot_writer_tests
        PRIVATE
            tests/screenshot_writer_tests.cpp
    )
    target_include_directories(leisure_screenshot_writer_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(leisure_screenshot_writer_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_screenshot_writer_tests
        COMMAND leisure_screenshot_writer_tests
    )

    if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
        add_executable(leisure_rhi_swapchain_policy_tests)
        target_sources(leisure_rhi_swapchain_policy_tests
            PRIVATE
                tests/rhi_swapchain_policy_tests.cpp
        )
        target_include_directories(leisure_rhi_swapchain_policy_tests
            PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src
        )
        target_link_libraries(leisure_rhi_swapchain_policy_tests
            PRIVATE
                Vulkan::Vulkan
                GTest::gtest_main
        )
        add_test(
            NAME leisure_rhi_swapchain_policy_tests
            COMMAND leisure_rhi_swapchain_policy_tests
        )
    endif()

    if("D3D12" IN_LIST LEISURE_RHI_BACKENDS)
        add_executable(leisure_rhi_d3d12_fence_policy_tests)
        target_sources(leisure_rhi_d3d12_fence_policy_tests
            PRIVATE
                tests/rhi_d3d12_fence_policy_tests.cpp
        )
        target_include_directories(leisure_rhi_d3d12_fence_policy_tests
            PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/src
        )
        target_link_libraries(leisure_rhi_d3d12_fence_policy_tests
            PRIVATE
                GTest::gtest_main
        )
        add_test(
            NAME leisure_rhi_d3d12_fence_policy_tests
            COMMAND leisure_rhi_d3d12_fence_policy_tests
        )
    endif()
endif()
