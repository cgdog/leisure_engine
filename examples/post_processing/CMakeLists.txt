set(example_name post_processing)
add_executable(${example_name} post_processing.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
