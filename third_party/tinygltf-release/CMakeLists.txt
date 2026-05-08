set(LIB_TARGET "tiny_gltf")
set(LIB_SOURCES tiny_gltf.cc)

add_library(${LIB_TARGET} STATIC ${LIB_SOURCES})
target_include_directories(${LIB_TARGET} SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(${LIB_TARGET} PRIVATE $<$<CXX_COMPILER_ID:Clang,GNU>:-Wno-deprecated-literal-operator>)