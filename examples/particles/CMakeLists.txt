set(example_name particles)
add_executable(${example_name} particles.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
