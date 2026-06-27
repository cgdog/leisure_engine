set(example_name terrain)
add_executable(${example_name} terrain.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
