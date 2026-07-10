cmake_minimum_required(VERSION 3.26.0)
if(APPLE)
    project(leisure_engine VERSION 0.0.1 LANGUAGES C CXX OBJC OBJCXX)
else()
    project(leisure_engine VERSION 0.0.1 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

option(LEISURE_BUILD_EXAMPLES "Build Leisure Engine development examples" ON)
option(LEISURE_BUILD_EDITOR "Build Leisure Engine editor" OFF)
option(LEISURE_BUILD_TESTS "Build Leisure Engine tests" OFF)
option(LEISURE_BUILD_BENCHMARKS
    "Build Leisure Engine ownership and hot-path benchmarks" OFF)
option(LEISURE_ENABLE_DISPLAY_SMOKE_TESTS
    "Register display-enabled fixed-frame example smoke tests" OFF)
option(LEISURE_ENABLE_RHI_WINDOW_CONFORMANCE
    "Register display-enabled RHI window/swapchain conformance tests" OFF)
option(LEISURE_REQUIRE_DISPLAY_SMOKE_BASELINE
    "Require display smoke screenshot baselines when a baseline dir is set" OFF)
option(LEISURE_REQUIRE_DISPLAY_SMOKE_REVIEWED_BASELINE
    "Require display smoke baseline manifest entries to match screenshots" OFF)
option(LEISURE_REQUIRE_DISPLAY_SMOKE_SCREENSHOT_VARIATION
    "Require display smoke screenshots to contain RGB variation" OFF)
set(LEISURE_DISPLAY_SMOKE_EXAMPLES "primitives" CACHE STRING
    "Comma-separated examples for the display-enabled fixed-frame smoke CTest")
set(LEISURE_DISPLAY_SMOKE_BASELINE_DIR "" CACHE STRING
    "Optional baseline directory for display-enabled fixed-frame smoke tests")

if(LEISURE_BUILD_TESTS)
    include(CTest)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
endif()

include(cmake/LeisureRHIBackends.cmake)
include(cmake/LeisureRuntimeAssets.cmake)

set(LEISURE_SLANG_ROOT "" CACHE PATH
    "Slang SDK root. Defaults to SLANG_ROOT, VULKAN_SDK, or a discoverable Slang package.")

set(_leisure_slang_hints)
if(LEISURE_SLANG_ROOT)
    list(APPEND _leisure_slang_hints "${LEISURE_SLANG_ROOT}")
endif()
if(DEFINED ENV{SLANG_ROOT})
    list(APPEND _leisure_slang_hints "$ENV{SLANG_ROOT}")
endif()
if(DEFINED ENV{VULKAN_SDK})
    list(APPEND _leisure_slang_hints "$ENV{VULKAN_SDK}")
endif()
list(APPEND _leisure_slang_hints
    "${PROJECT_SOURCE_DIR}/third_party/slang"
    "${PROJECT_SOURCE_DIR}/third_party/Slang")

find_package(slang CONFIG QUIET
    HINTS ${_leisure_slang_hints}
    PATH_SUFFIXES lib/cmake/slang)

if(NOT slang_FOUND OR
   NOT TARGET slang::slang OR
   NOT TARGET slang::slangc OR
   NOT TARGET slang::slang-glslang OR
   NOT TARGET slang::slang-glsl-module)
    message(FATAL_ERROR
        "Slang SDK not found. Set LEISURE_SLANG_ROOT to a Slang installation "
        "that provides slangConfig.cmake, slang::slang, slang::slangc, "
        "slang::slang-glslang, and slang::slang-glsl-module. "
        "The Vulkan SDK can still be used by setting VULKAN_SDK.")
endif()

if(NOT SLANGC_EXECUTABLE)
    get_target_property(SLANGC_EXECUTABLE slang::slangc IMPORTED_LOCATION)
    if(NOT SLANGC_EXECUTABLE)
        get_target_property(
            _leisure_slangc_configurations
            slang::slangc IMPORTED_CONFIGURATIONS)
        foreach(_leisure_slangc_configuration
                IN LISTS _leisure_slangc_configurations)
            string(TOUPPER
                "${_leisure_slangc_configuration}"
                _leisure_slangc_configuration_upper)
            get_target_property(
                SLANGC_EXECUTABLE slang::slangc
                "IMPORTED_LOCATION_${_leisure_slangc_configuration_upper}")
            if(SLANGC_EXECUTABLE)
                break()
            endif()
        endforeach()
    endif()
endif()

set(LEISURE_SLANGC_EXECUTABLE "${SLANGC_EXECUTABLE}" CACHE FILEPATH
    "slangc executable used for runtime Slang shader compilation")
if(NOT EXISTS "${LEISURE_SLANGC_EXECUTABLE}")
    message(FATAL_ERROR
        "slangc was not found at '${LEISURE_SLANGC_EXECUTABLE}'. "
        "Set LEISURE_SLANGC_EXECUTABLE to a valid compiler executable.")
endif()

add_executable(leisure_slangc IMPORTED GLOBAL)
set_target_properties(leisure_slangc PROPERTIES
    IMPORTED_LOCATION "${LEISURE_SLANGC_EXECUTABLE}")

message(STATUS "Slang package: ${slang_DIR}")
message(STATUS "slangc: ${LEISURE_SLANGC_EXECUTABLE}")

# Embedded dependencies are runtime implementation details, not package payload.
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

add_subdirectory(third_party)
add_subdirectory(engine)
if(LEISURE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(LEISURE_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(LEISURE_BUILD_TESTS)
    add_test(
        NAME leisure_shared_ptr_allowlist_check
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/check_shared_ptr_allowlist.py"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_shared_ptr_allowlist_check
        PROPERTIES
            LABELS "ownership_static_analysis"
    )

    add_test(
        NAME leisure_screenshot_diff_self_test
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/screenshot_diff.py"
            --self-test
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_screenshot_diff_self_test
        PROPERTIES
            LABELS "example_smoke_no_window"
    )
    add_test(
        NAME leisure_example_smoke_runner_self_test
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/example_smoke_runner.py"
            --self-test
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_example_smoke_runner_self_test
        PROPERTIES
            LABELS "example_smoke_no_window"
    )
    add_test(
        NAME leisure_example_smoke_runner_dry_run
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/example_smoke_runner.py"
            --dry-run
            --artifact-dir
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_dry_run"
            --summary
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_dry_run/summary.json"
            --validate-command-contract
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_example_smoke_runner_dry_run
        PROPERTIES
            LABELS "example_smoke_no_window"
    )
    add_test(
        NAME leisure_example_smoke_runner_display_dry_run
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/example_smoke_runner.py"
            --dry-run
            --bin-dir
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --artifact-dir
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_display_dry_run"
            --summary
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_display_dry_run/summary.json"
            --examples
            "${LEISURE_DISPLAY_SMOKE_EXAMPLES}"
            --baseline-dir
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_display_baseline"
            --require-baseline
            --require-reviewed-baseline
            --require-screenshot-variation
            --validate-command-contract
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_example_smoke_runner_display_dry_run
        PROPERTIES
            LABELS "example_smoke_no_window;rhi_conformance_window_config"
    )
    add_test(
        NAME leisure_rhi_conformance_summary_check_self_test
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/rhi_conformance_summary_check.py"
            --self-test
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_rhi_conformance_summary_check_self_test
        PROPERTIES
            LABELS "rhi_conformance_artifacts"
    )
    add_test(
        NAME leisure_rhi_window_conformance_summary_check_self_test
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/rhi_window_conformance_summary_check.py"
            --self-test
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_rhi_window_conformance_summary_check_self_test
        PROPERTIES
            LABELS "rhi_conformance_window_config"
    )
    add_test(
        NAME leisure_shader_artifact_manifest_self_test
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/shader_artifact_manifest.py"
            --self-test
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_shader_artifact_manifest_self_test
        PROPERTIES
            LABELS "shader_artifacts"
    )
    add_test(
        NAME leisure_shader_artifact_manifest_check
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/shader_artifact_manifest.py"
            --shader-root
            "${PROJECT_SOURCE_DIR}/engine/shaders"
            --manifest
            "${PROJECT_SOURCE_DIR}/engine/shaders/shader_artifacts.json"
            --validate
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_shader_artifact_manifest_check
        PROPERTIES
            LABELS "shader_artifacts"
    )

    if(LEISURE_ENABLE_DISPLAY_SMOKE_TESTS)
        if(NOT LEISURE_BUILD_EXAMPLES)
            message(FATAL_ERROR
                "LEISURE_ENABLE_DISPLAY_SMOKE_TESTS requires "
                "LEISURE_BUILD_EXAMPLES=ON")
        endif()
        if(LEISURE_REQUIRE_DISPLAY_SMOKE_BASELINE AND
           NOT LEISURE_DISPLAY_SMOKE_BASELINE_DIR)
            message(FATAL_ERROR
                "LEISURE_REQUIRE_DISPLAY_SMOKE_BASELINE requires "
                "LEISURE_DISPLAY_SMOKE_BASELINE_DIR")
        endif()
        if(LEISURE_REQUIRE_DISPLAY_SMOKE_REVIEWED_BASELINE AND
           NOT LEISURE_DISPLAY_SMOKE_BASELINE_DIR)
            message(FATAL_ERROR
                "LEISURE_REQUIRE_DISPLAY_SMOKE_REVIEWED_BASELINE requires "
                "LEISURE_DISPLAY_SMOKE_BASELINE_DIR")
        endif()

        set(_leisure_display_smoke_args
            --bin-dir
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --artifact-dir
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_display"
            --summary
            "${CMAKE_BINARY_DIR}/test_artifacts/example_smoke_display/summary.json"
            --examples
            "${LEISURE_DISPLAY_SMOKE_EXAMPLES}"
        )
        if(LEISURE_DISPLAY_SMOKE_BASELINE_DIR)
            list(APPEND _leisure_display_smoke_args
                --baseline-dir
                "${LEISURE_DISPLAY_SMOKE_BASELINE_DIR}"
            )
            if(LEISURE_REQUIRE_DISPLAY_SMOKE_BASELINE)
                list(APPEND _leisure_display_smoke_args
                    --require-baseline)
            endif()
            if(LEISURE_REQUIRE_DISPLAY_SMOKE_REVIEWED_BASELINE)
                list(APPEND _leisure_display_smoke_args
                    --require-reviewed-baseline)
            endif()
        endif()
        if(LEISURE_REQUIRE_DISPLAY_SMOKE_SCREENSHOT_VARIATION)
            list(APPEND _leisure_display_smoke_args
                --require-screenshot-variation)
        endif()

        add_test(
            NAME leisure_example_smoke_runner_display
            COMMAND
                ${Python3_EXECUTABLE}
                "${PROJECT_SOURCE_DIR}/tools/example_smoke_runner.py"
                ${_leisure_display_smoke_args}
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        )
        set_tests_properties(
            leisure_example_smoke_runner_display
            PROPERTIES
                LABELS "example_smoke_display;rhi_conformance_window"
                TIMEOUT 180
        )
        unset(_leisure_display_smoke_args)
    endif()
endif()

add_custom_target(leisure_runtime_assets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/engine/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/engine/shaders"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/engine/shaders"
    COMMENT "Copying runtime shaders"
)

if(LEISURE_BUILD_EXAMPLES)
    add_custom_target(leisure_example_assets ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/DamagedHelmet.glb"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/DamagedHelmet.glb"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/quarry_01_1k.exr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/quarry_01_1k.exr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/ENVIRONMENT_ASSET_LICENSE.md"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/ENVIRONMENT_ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/compressed_textures"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${PROJECT_SOURCE_DIR}/examples/compressed_textures/assets"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/compressed_textures"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/compressed_textures/ASSET_LICENSE.md"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/compressed_textures/ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/primitives"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/primitives/checkerboard.png"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/primitives/checkerboard.png"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/animation_demo"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/animation_demo/Fox.glb"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/animation_demo/Fox.glb"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/animation_demo/ASSET_LICENSE.md"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/animation_demo/ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/physics"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/physics/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_refraction"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_refraction/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_scattering"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_scattering/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/bgm.ogg"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio/bgm.ogg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/sfx.wav"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio/sfx.wav"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/ui.mp3"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio/ui.mp3"
        COMMENT "Copying example assets"
    )
    add_dependencies(leisure_example_assets leisure_runtime_assets)

    foreach(leisure_example_target IN ITEMS
            primitives resource_test gltf_demo custom_shader directional_shadow
            compressed_texture_quad compressed_skybox animation_demo
            transparency split_screen events input_system
            physics_falling physics_character instancing particles render_texture
            post_processing runtime_overlay frustum_culling forward_plus_lights
            deferred_rendering terrain pbr_refraction pbr_scattering
            audio_demo serialization_demo)
        if(TARGET ${leisure_example_target})
            add_dependencies(${leisure_example_target} leisure_example_assets)
        endif()
    endforeach()

    include(cmake/LeisurePackaging.cmake)
endif()
