set(example_name gltf_demo)
add_executable(${example_name} gltf_demo.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)