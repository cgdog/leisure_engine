set(example_name pbr_refraction)
add_executable(${example_name} pbr_refraction.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
