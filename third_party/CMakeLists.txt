add_subdirectory(glfw-3.4)
add_subdirectory(VulkanMemoryAllocator-3.3.0)
add_subdirectory(glm-1.0.3)
set(SPDLOG_SYSTEM_INCLUDES ON)
add_subdirectory(spdlog-1.17.0)
add_subdirectory(googletest-1.17.0)
add_subdirectory(tinyobjloader-release)
add_subdirectory(tinygltf-release)

add_library(leisure_imgui STATIC
    imgui-1.92.6/imgui.cpp
    imgui-1.92.6/imgui_draw.cpp
    imgui-1.92.6/imgui_tables.cpp
    imgui-1.92.6/imgui_widgets.cpp
    imgui-1.92.6/backends/imgui_impl_glfw.cpp
    imgui-1.92.6/backends/imgui_impl_vulkan.cpp
)
target_include_directories(leisure_imgui
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/imgui-1.92.6
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/imgui-1.92.6/backends
)
target_link_libraries(leisure_imgui PUBLIC glfw Vulkan::Vulkan)
target_compile_options(leisure_imgui PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W0>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>
)
