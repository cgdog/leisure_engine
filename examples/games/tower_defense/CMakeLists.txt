set(example_name tower_defense)
add_executable(${example_name} tower_defense.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
