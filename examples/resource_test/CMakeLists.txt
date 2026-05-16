cmake_minimum_required(VERSION 3.15)
project(resource_test)

# Add executable
add_executable(resource_test resource_test.cpp)

# Link with engine library
target_link_libraries(resource_test PRIVATE leisure_engine)

# Include directories
target_include_directories(resource_test PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/include
)
