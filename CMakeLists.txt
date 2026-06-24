cmake_minimum_required(VERSION 3.26.0)
project(leisure_engine VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

find_package(Vulkan REQUIRED)

add_subdirectory(third_party)
add_subdirectory(engine)
add_subdirectory(examples)
# add_subdirectory(editor)

add_custom_target(leisure_runtime_assets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/engine/shaders"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/examples/gltf_demo/DamagedHelmet.glb"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo/DamagedHelmet.glb"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/gltf_demo/environment.hdr"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/primitives"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/examples/primitives/checkerboard.png"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/primitives/checkerboard.png"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/animation_demo"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/examples/animation_demo/Fox.glb"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/animation_demo/Fox.glb"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/examples/animation_demo/ASSET_LICENSE.md"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/animation_demo/ASSET_LICENSE.md"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/physics"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/physics/environment.hdr"
    COMMENT "Copying runtime shaders and example assets"
)

foreach(leisure_example_target IN ITEMS
        primitives resource_test gltf_demo custom_shader directional_shadow
        animation_demo transparency split_screen events input_system
        physics_falling physics_character instancing)
    if(TARGET ${leisure_example_target})
        add_dependencies(${leisure_example_target} leisure_runtime_assets)
    endif()
endforeach()
