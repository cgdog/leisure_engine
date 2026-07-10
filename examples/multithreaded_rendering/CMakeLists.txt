set(example_name multithreaded_rendering)
add_executable(${example_name} multithreaded_rendering.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
add_custom_command(TARGET ${example_name} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${example_name}>/resources/engine/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PROJECT_SOURCE_DIR}/engine/shaders/instanced_color.vert.slang"
            "$<TARGET_FILE_DIR:${example_name}>/resources/engine/shaders/instanced_color.vert.slang"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PROJECT_SOURCE_DIR}/engine/shaders/instanced_color.vert.spv"
            "$<TARGET_FILE_DIR:${example_name}>/resources/engine/shaders/instanced_color.vert.spv"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PROJECT_SOURCE_DIR}/engine/shaders/multithreaded_color.frag.slang"
            "$<TARGET_FILE_DIR:${example_name}>/resources/engine/shaders/multithreaded_color.frag.slang"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PROJECT_SOURCE_DIR}/engine/shaders/multithreaded_color.frag.spv"
            "$<TARGET_FILE_DIR:${example_name}>/resources/engine/shaders/multithreaded_color.frag.spv"
)
