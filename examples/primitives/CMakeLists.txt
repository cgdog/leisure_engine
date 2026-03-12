set(example_name primitives)
add_executable(${example_name} primitives.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)