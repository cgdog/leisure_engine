set(example_name transparency)
add_executable(${example_name} transparency.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)