set(example_name pbr_scattering)
add_executable(${example_name} pbr_scattering.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
