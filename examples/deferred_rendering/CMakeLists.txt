set(example_name deferred_rendering)
add_executable(${example_name} deferred_rendering.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
