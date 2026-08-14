set(example_name multithreaded_rendering)
add_executable(${example_name} multithreaded_rendering.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
