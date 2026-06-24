set(example_name split_screen)
add_executable(${example_name} split_screen.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
target_include_directories(${example_name} PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/glm
    ${CMAKE_SOURCE_DIR}/third_party/VulkanMemoryAllocator-3.3.0/include
    ${CMAKE_SOURCE_DIR}/third_party/tinygltf-release
    ${CMAKE_SOURCE_DIR}/third_party/glfw-3.4/include
)
