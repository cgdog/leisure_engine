set(example_name split_screen)
add_executable(${example_name} split_screen.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)