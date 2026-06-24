set(example_name input_system)
add_executable(${example_name} input_system.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
