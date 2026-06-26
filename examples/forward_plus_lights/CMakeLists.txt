set(example_name forward_plus_lights)
add_executable(${example_name} forward_plus_lights.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
