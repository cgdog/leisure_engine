add_executable(custom_shader custom_shader.cpp)
target_link_libraries(custom_shader PRIVATE leisure_engine)
target_include_directories(custom_shader PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/glm
    ${CMAKE_SOURCE_DIR}/third_party/VulkanMemoryAllocator-3.3.0/include
    ${CMAKE_SOURCE_DIR}/third_party/tinygltf-release
    ${CMAKE_SOURCE_DIR}/third_party/glfw-3.4/include
)
