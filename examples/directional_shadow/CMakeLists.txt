set(example_name directional_shadow)
add_executable(${example_name} directional_shadow.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
