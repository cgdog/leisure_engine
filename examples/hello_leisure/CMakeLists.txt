set(example_name example_primitives)
add_executable(${example_name} example_primitives.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)