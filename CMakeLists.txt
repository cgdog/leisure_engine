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

if(LEISURE_BUILD_TESTS)
    include(CTest)
    enable_testing()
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

add_custom_target(leisure_runtime_assets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/engine/shaders"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders"
    COMMENT "Copying runtime shaders"
)

if(LEISURE_BUILD_EXAMPLES)
    add_custom_target(leisure_example_assets ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/DamagedHelmet.glb"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo/DamagedHelmet.glb"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/quarry_01_1k.exr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo/quarry_01_1k.exr"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/ENVIRONMENT_ASSET_LICENSE.md"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo/ENVIRONMENT_ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/compressed_textures"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${PROJECT_SOURCE_DIR}/examples/compressed_textures/assets"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/compressed_textures"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/compressed_textures/ASSET_LICENSE.md"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/compressed_textures/ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/primitives"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/primitives/checkerboard.png"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/primitives/checkerboard.png"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/animation_demo"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/animation_demo/Fox.glb"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/animation_demo/Fox.glb"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/animation_demo/ASSET_LICENSE.md"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/animation_demo/ASSET_LICENSE.md"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/physics"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/physics/environment.hdr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/audio"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/bgm.ogg"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/audio/bgm.ogg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/sfx.wav"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/audio/sfx.wav"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${PROJECT_SOURCE_DIR}/examples/audio/ui.mp3"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/audio/ui.mp3"
        COMMENT "Copying example assets"
    )
    add_dependencies(leisure_example_assets leisure_runtime_assets)

    foreach(leisure_example_target IN ITEMS
            primitives resource_test gltf_demo custom_shader directional_shadow
            compressed_texture_quad compressed_skybox animation_demo
            transparency split_screen events input_system
            physics_falling physics_character instancing render_texture
            post_processing runtime_overlay frustum_culling forward_plus_lights
            deferred_rendering terrain audio_demo serialization_demo)
        if(TARGET ${leisure_example_target})
            add_dependencies(${leisure_example_target} leisure_example_assets)
        endif()
    endforeach()

    include(cmake/LeisurePackaging.cmake)
endif()
