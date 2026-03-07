set(engine_name leisure_engine)

add_library(${engine_name} STATIC)
target_sources(${engine_name}
    PRIVATE
    src/core/engine.cpp
)

target_include_directories(${engine_name}
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# 编译警告（只影响 engine）
if (MSVC)
    target_compile_options(${engine_name} PRIVATE /W4)
else()
    target_compile_options(${engine_name} PRIVATE -Wall -Wextra -Wpedantic)
endif()