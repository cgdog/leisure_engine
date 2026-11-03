cmake_minimum_required(VERSION 3.26.0)
if(APPLE)
    project(leisure_engine VERSION 0.0.1 LANGUAGES C CXX OBJC OBJCXX)
else()
    project(leisure_engine VERSION 0.0.1 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC AND NOT CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# Set output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
get_property(_leisure_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_leisure_is_multi_config)
    set(LEISURE_RUNTIME_OUTPUT_DIRECTORY
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>")
else()
    set(LEISURE_RUNTIME_OUTPUT_DIRECTORY
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif()

option(LEISURE_BUILD_EXAMPLES "Build Leisure Engine development examples" ON)
option(LEISURE_BUILD_EDITOR "Build Leisure Engine editor" OFF)
option(LEISURE_BUILD_TESTS "Build Leisure Engine tests" OFF)
option(LEISURE_BUILD_BENCHMARKS
    "Build Leisure Engine ownership and hot-path benchmarks" OFF)
option(LEISURE_ENABLE_ADDRESS_SANITIZER
    "Instrument Leisure Engine-owned sources with AddressSanitizer" OFF)
option(LEISURE_ENABLE_D3D12_ADDRESS_SANITIZER
    "Instrument only the Leisure D3D12 backend with AddressSanitizer" OFF)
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
include(cmake/LeisureSlang.cmake)
leisure_configure_slang()

message(STATUS "Slang source: ${LEISURE_SLANG_SOURCE}")
message(STATUS "build-time slangc: ${LEISURE_SLANGC_EXECUTABLE}")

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
    add_executable(leisure_example_runtime_options_tests
        examples/common/example_runtime_options_tests.cpp)
    target_include_directories(leisure_example_runtime_options_tests
        PRIVATE examples/common)
    target_link_libraries(leisure_example_runtime_options_tests
        PRIVATE leisure_engine GTest::gtest_main)
    add_test(
        NAME leisure_example_runtime_options_tests
        COMMAND leisure_example_runtime_options_tests)

    add_test(
        NAME leisure_gaussian_asset_staging_tests
        COMMAND ${Python3_EXECUTABLE} -B
            "${PROJECT_SOURCE_DIR}/tools/test_fetch_gaussian_bonsai.py")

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
        NAME leisure_architecture_boundary_check
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/check_architecture_boundaries.py"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_architecture_boundary_check
        PROPERTIES
            LABELS "architecture_static_analysis"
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
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}"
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

    add_test(
        NAME leisure_test_shader_artifact_manifest_check
        COMMAND
            ${Python3_EXECUTABLE}
            "${PROJECT_SOURCE_DIR}/tools/shader_artifact_manifest.py"
            --shader-root
            "${PROJECT_SOURCE_DIR}/engine/tests/assets/shaders"
            --manifest
            "${PROJECT_SOURCE_DIR}/engine/tests/assets/shaders/shader_artifacts.json"
            --validate
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_test_shader_artifact_manifest_check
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
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}"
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
    COMMAND ${CMAKE_COMMAND} -E remove_directory
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/engine/shaders"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/engine/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/engine/shaders"
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/engine/shaders"
    COMMENT "Copying runtime shaders"
)
leisure_attach_engine_slang_dxil_assets(
    leisure_runtime_assets
    DESTINATION
        "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/engine/shaders")

if(LEISURE_BUILD_EXAMPLES)
    # All examples share one runtime output directory. Prepare its assets in a
    # single target so parallel example links never race on copy_directory.
    add_custom_target(leisure_example_assets ALL
        COMMAND ${CMAKE_COMMAND}
                "-DBONSAI_CACHE_DIR=${PROJECT_SOURCE_DIR}/.cache/gaussian_splatting/890ff59c837898aa0e9c73c9ab655126d7c19d7a"
                "-DBONSAI_OUTPUT_DIR=${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gaussian_splatting"
                "-DBONSAI_SHA256=75fa3b54517654551df7faf25f776bf7d967636e41b307e7258b722eb3c0fe0f"
                -P "${PROJECT_SOURCE_DIR}/cmake/StageGaussianBonsai.cmake"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gaussian_splatting"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gaussian_splatting/assets/two_gaussians.ply"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gaussian_splatting/two_gaussians.ply"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/DamagedHelmet.glb"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/DamagedHelmet.glb"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/quarry_01_1k.exr"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/quarry_01_1k.exr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/ENVIRONMENT_ASSET_LICENSE.md"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/gltf_demo/ENVIRONMENT_ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/compressed_textures"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${PROJECT_SOURCE_DIR}/examples/compressed_textures/assets"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/compressed_textures"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/compressed_textures/ASSET_LICENSE.md"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/compressed_textures/ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/primitives"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/primitives/checkerboard.png"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/primitives/checkerboard.png"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/animation_demo"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/animation_demo/Fox.glb"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/animation_demo/Fox.glb"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/animation_demo/ASSET_LICENSE.md"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/animation_demo/ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/physics"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/physics/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_refraction"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_refraction/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_scattering"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_scattering/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/bgm.ogg"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio/bgm.ogg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/sfx.wav"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio/sfx.wav"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/ui.mp3"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/audio/ui.mp3"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${PROJECT_SOURCE_DIR}/examples/model_loading"
                "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game"
        COMMENT "Copying example assets"
    )

    # Example-owned shaders stay under resources/game and are compiled from
    # their owning asset roots. They are intentionally excluded from the
    # engine runtime shader package above.
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/common/assets"
        DESTINATION "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/common"
        TARGET_NAME leisure_example_common)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/custom_shader/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/custom_shader"
        TARGET_NAME leisure_example_custom_shader)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/directional_shadow/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/directional_shadow"
        TARGET_NAME leisure_example_directional_shadow)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/deferred_rendering/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/deferred_rendering"
        TARGET_NAME leisure_example_deferred_rendering)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/forward_plus_lights/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/forward_plus_lights"
        TARGET_NAME leisure_example_forward_plus_lights)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/instancing/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/instancing"
        TARGET_NAME leisure_example_instancing)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT
            "${PROJECT_SOURCE_DIR}/examples/multithreaded_rendering/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/multithreaded_rendering"
        TARGET_NAME leisure_example_multithreaded_rendering)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/particles/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/particles"
        TARGET_NAME leisure_example_particles)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/post_processing/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/post_processing"
        TARGET_NAME leisure_example_post_processing)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/pbr_refraction/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_refraction"
        TARGET_NAME leisure_example_pbr_refraction)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/pbr_scattering/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/pbr_scattering"
        TARGET_NAME leisure_example_pbr_scattering)
    leisure_attach_runtime_asset_root(
        leisure_example_assets
        SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/transparency/assets"
        DESTINATION
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/transparency"
        TARGET_NAME leisure_example_transparency)
    add_dependencies(leisure_example_assets leisure_runtime_assets)

    foreach(leisure_example_target IN ITEMS
            primitives resource_test gltf_demo custom_shader directional_shadow
            compressed_texture_quad compressed_skybox animation_demo
            transparency split_screen events input_system
            physics_falling physics_character instancing particles render_texture
            post_processing runtime_overlay frustum_culling forward_plus_lights
            deferred_rendering terrain pbr_refraction pbr_scattering
            audio_demo serialization_demo model_loading custom_mesh
            multithreaded_rendering retained_runtime_ui scene_picking
            tower_defense island_outpost gaussian_splatting)
        if(TARGET ${leisure_example_target})
            add_dependencies(${leisure_example_target} leisure_example_assets)
        endif()
    endforeach()

    include(cmake/LeisurePackaging.cmake)
endif()
