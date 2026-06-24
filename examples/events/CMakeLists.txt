set(example_name events)
add_executable(${example_name} events.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
