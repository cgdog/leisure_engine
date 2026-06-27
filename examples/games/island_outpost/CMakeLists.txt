set(example_name island_outpost)
add_executable(${example_name} island_outpost.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
