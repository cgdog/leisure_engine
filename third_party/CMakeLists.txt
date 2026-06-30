include(FetchContent)

add_subdirectory(glfw-3.4)
if(LEISURE_RHI_BACKEND STREQUAL "VULKAN")
    add_subdirectory(VulkanMemoryAllocator-3.3.0)
endif()
add_subdirectory(glm-1.0.3)
set(SPDLOG_SYSTEM_INCLUDES ON)
add_subdirectory(spdlog-1.17.0)
add_subdirectory(googletest-1.17.0)
add_subdirectory(tinyobjloader-release)
add_subdirectory(tinygltf-release)

FetchContent_Declare(
    tinyexr
    GIT_REPOSITORY https://github.com/syoyo/tinyexr.git
    GIT_TAG v1.0.12
    GIT_SHALLOW TRUE
)
FetchContent_GetProperties(tinyexr)
if(NOT tinyexr_POPULATED)
    if(POLICY CMP0169)
        cmake_policy(PUSH)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Populate(tinyexr)
    if(POLICY CMP0169)
        cmake_policy(POP)
    endif()
endif()

add_library(leisure_tinyexr STATIC
    ${tinyexr_SOURCE_DIR}/tinyexr.cc
    ${tinyexr_SOURCE_DIR}/deps/miniz/miniz.c
)
target_include_directories(leisure_tinyexr
    PUBLIC
        ${tinyexr_SOURCE_DIR}
        ${tinyexr_SOURCE_DIR}/deps/miniz
)
target_compile_options(leisure_tinyexr PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W0>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>
)

set(KTX_FEATURE_TESTS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_TOOLS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_DOC OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_JNI OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_PY OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_LOADTEST_APPS OFF CACHE STRING "" FORCE)
set(KTX_FEATURE_GL_UPLOAD OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_VK_UPLOAD OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_KTX1 ON CACHE BOOL "" FORCE)
set(KTX_FEATURE_KTX2 ON CACHE BOOL "" FORCE)
set(KTX_GIT_VERSION_FULL v4.4.2 CACHE STRING "" FORCE)
if(DEFINED BUILD_SHARED_LIBS)
    set(_leisure_build_shared_libs_was_defined TRUE)
    set(_leisure_build_shared_libs "${BUILD_SHARED_LIBS}")
else()
    set(_leisure_build_shared_libs_was_defined FALSE)
endif()
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    ktx
    URL https://github.com/KhronosGroup/KTX-Software/archive/refs/tags/v4.4.2.tar.gz
)
FetchContent_MakeAvailable(ktx)
if(_leisure_build_shared_libs_was_defined)
    set(BUILD_SHARED_LIBS "${_leisure_build_shared_libs}" CACHE BOOL "" FORCE)
else()
    unset(BUILD_SHARED_LIBS CACHE)
endif()
if(TARGET ktx)
    target_compile_options(ktx PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W0>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>
    )
endif()

set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
add_subdirectory(JoltPhysics-5.5.0/Build EXCLUDE_FROM_ALL)

if(LEISURE_RHI_BACKEND STREQUAL "VULKAN" OR
   LEISURE_RHI_BACKEND STREQUAL "METAL")
    add_library(leisure_imgui STATIC
        imgui-1.92.6/imgui.cpp
        imgui-1.92.6/imgui_draw.cpp
        imgui-1.92.6/imgui_tables.cpp
        imgui-1.92.6/imgui_widgets.cpp
        imgui-1.92.6/backends/imgui_impl_glfw.cpp
    )
    if(LEISURE_RHI_BACKEND STREQUAL "VULKAN")
        target_sources(leisure_imgui PRIVATE
            imgui-1.92.6/backends/imgui_impl_vulkan.cpp)
    elseif(LEISURE_RHI_BACKEND STREQUAL "METAL")
        target_sources(leisure_imgui PRIVATE
            imgui-1.92.6/backends/imgui_impl_metal.mm)
        target_compile_definitions(leisure_imgui PUBLIC IMGUI_IMPL_METAL_CPP)
    endif()
    target_include_directories(leisure_imgui
        PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}/imgui-1.92.6
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/imgui-1.92.6/backends
    )
    if(LEISURE_RHI_BACKEND STREQUAL "VULKAN")
        target_link_libraries(leisure_imgui PUBLIC glfw Vulkan::Vulkan)
    elseif(LEISURE_RHI_BACKEND STREQUAL "METAL")
        target_include_directories(leisure_imgui SYSTEM PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}/metal-cpp)
        target_link_libraries(leisure_imgui PUBLIC
            glfw
            "-framework Foundation"
            "-framework QuartzCore"
            "-framework Metal")
    endif()
    target_compile_options(leisure_imgui PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W0>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>
    )
endif()
