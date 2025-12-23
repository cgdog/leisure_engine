add_library(leisure_engine STATIC)
target_sources(leisure_engine
    PRIVATE
        src/leisure_engine.cpp
)

target_include_directories(leisure_engine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# 编译警告（只影响 engine）
if (MSVC)
    target_compile_options(leisure_engine PRIVATE /W4)
else()
    target_compile_options(leisure_engine PRIVATE -Wall -Wextra -Wpedantic)
endif()