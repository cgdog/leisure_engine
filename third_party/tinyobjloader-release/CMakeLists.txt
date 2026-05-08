set(LIB_TARGET "tinyobjloader")
set(LIB_SOURCES tiny_obj_loader.cc)

add_library(${LIB_TARGET} STATIC ${LIB_SOURCES})
target_include_directories(${LIB_TARGET} SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})