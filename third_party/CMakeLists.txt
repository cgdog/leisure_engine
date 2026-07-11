include("${CMAKE_CURRENT_LIST_DIR}/../cmake/LeisureRHIBackends.cmake")

add_subdirectory(glfw-3.4)
if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
    add_subdirectory(VulkanMemoryAllocator-3.3.0)
endif()
add_subdirectory(glm-1.0.3)
set(SPDLOG_SYSTEM_INCLUDES ON)
add_subdirectory(spdlog-1.17.0)
add_subdirectory(googletest-1.17.0)
add_subdirectory(tinyobjloader-release)
add_subdirectory(tinygltf-release)

# Fixed ufbx snapshot fcc5d6ba444cfd3eb80677dba5e37e493941abe5.
add_library(leisure_ufbx STATIC ufbx-fcc5d6b/ufbx.c)
target_include_directories(leisure_ufbx PUBLIC ufbx-fcc5d6b)
target_compile_options(leisure_ufbx PRIVATE
    $<$<C_COMPILER_ID:MSVC>:/W0>
    $<$<NOT:$<C_COMPILER_ID:MSVC>>:-w>)

set(LEISURE_TINYEXR_SOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/tinyexr-1.0.12")
add_library(leisure_tinyexr STATIC
    ${LEISURE_TINYEXR_SOURCE_DIR}/tinyexr.cc
    ${LEISURE_TINYEXR_SOURCE_DIR}/deps/miniz/miniz.c
)
target_include_directories(leisure_tinyexr
    PUBLIC
        ${LEISURE_TINYEXR_SOURCE_DIR}
        ${LEISURE_TINYEXR_SOURCE_DIR}/deps/miniz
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
add_subdirectory(KTX-Software-4.4.2 EXCLUDE_FROM_ALL)
if(_leisure_build_shared_libs_was_defined)
    set(BUILD_SHARED_LIBS "${_leisure_build_shared_libs}" CACHE BOOL "" FORCE)
else()
    unset(BUILD_SHARED_LIBS CACHE)
endif()
foreach(_leisure_ktx_target IN ITEMS ktx ktx_read)
    if(TARGET ${_leisure_ktx_target})
        target_compile_options(${_leisure_ktx_target} PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/W0>
            $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w>
        )
    endif()
endforeach()

set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
add_subdirectory(JoltPhysics-5.5.0/Build EXCLUDE_FROM_ALL)

if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS OR
   "METAL" IN_LIST LEISURE_RHI_BACKENDS)
    add_library(leisure_imgui STATIC
        imgui-1.92.6/imgui.cpp
        imgui-1.92.6/imgui_draw.cpp
        imgui-1.92.6/imgui_tables.cpp
        imgui-1.92.6/imgui_widgets.cpp
        imgui-1.92.6/backends/imgui_impl_glfw.cpp
        imgui-1.92.6/misc/cpp/imgui_stdlib.cpp
    )
    if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
        target_sources(leisure_imgui PRIVATE
            imgui-1.92.6/backends/imgui_impl_vulkan.cpp)
    endif()
    if("METAL" IN_LIST LEISURE_RHI_BACKENDS)
        set_source_files_properties(
            imgui-1.92.6/backends/imgui_impl_metal.mm
            PROPERTIES
                LANGUAGE CXX
                COMPILE_OPTIONS "-x;objective-c++")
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
    if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
        target_link_libraries(leisure_imgui PUBLIC glfw Vulkan::Vulkan)
    endif()
    if("METAL" IN_LIST LEISURE_RHI_BACKENDS)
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
