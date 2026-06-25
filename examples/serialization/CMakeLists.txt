set(example_name serialization_demo)
add_executable(${example_name} serialization_demo.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
