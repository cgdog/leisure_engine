set(example_name frustum_culling)
add_executable(${example_name} frustum_culling.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
