set(example_name render_texture)
add_executable(${example_name} render_texture.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
