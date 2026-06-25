set(example_name audio_demo)
add_executable(${example_name} audio_demo.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
