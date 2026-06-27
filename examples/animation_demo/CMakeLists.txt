set(example_name animation_demo)
add_executable(${example_name} animation_demo.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
