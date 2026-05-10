set(engine_name leisure_engine)

add_library(${engine_name} STATIC)
target_sources(${engine_name}
    PRIVATE
    src/core/engine.cpp
    src/core/glfw_window.cpp
    src/rhi/vulkan_rhi_device.cpp
)

target_include_directories(${engine_name}
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

find_package(Vulkan REQUIRED)
target_link_libraries(${engine_name} PRIVATE Vulkan::Vulkan glfw)
message(STATUS "Vulkan found: ${Vulkan_FOUND}")
message(STATUS "Vulkan version: ${Vulkan_VERSION}")
target_link_libraries(${engine_name} PUBLIC glm::glm)

# Set log configs
target_link_libraries(${engine_name} PUBLIC spdlog::spdlog_header_only)
target_compile_definitions(${engine_name}
    PRIVATE
    $<$<CONFIG:Release>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_OFF>
)
target_compile_definitions(${engine_name}
    PRIVATE
    $<$<CONFIG:Debug>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG>
)

# Compiler warning (Only affect leisure_engine)
target_compile_options(${engine_name} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
)