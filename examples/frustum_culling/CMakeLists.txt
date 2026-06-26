set(example_name frustum_culling)
add_executable(${example_name} frustum_culling.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
target_include_directories(${example_name} PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/glfw-3.4/include
)
