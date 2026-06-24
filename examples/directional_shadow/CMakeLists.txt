set(example_name directional_shadow)
add_executable(${example_name} directional_shadow.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
target_include_directories(${example_name} PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/glfw-3.4/include
)
