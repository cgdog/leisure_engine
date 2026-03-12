set(LIB_TARGET "tiny_gltf")
set(LIB_SOURCES tiny_gltf.cc)

add_library(${LIB_TARGET} STATIC ${LIB_SOURCES})
target_include_directories(${LIB_TARGET} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})