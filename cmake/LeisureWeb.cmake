include_guard(GLOBAL)

function(leisure_configure_web)
    if(LEISURE_BUILD_EDITOR OR LEISURE_BUILD_BENCHMARKS)
        message(FATAL_ERROR "Use a native build for the editor or benchmarks")
    endif()

    # These tools run on the build host. They must never be linked into WASM.
    find_program(LEISURE_SLANGC_EXECUTABLE NAMES slangc
        HINTS "${LEISURE_SLANG_ROOT}/bin" "$ENV{SLANG_ROOT}/bin"
        NO_CMAKE_FIND_ROOT_PATH REQUIRED)

    # Dawn v20261105.214757 is the port pinned by Emscripten 7.0.5.
    set(LEISURE_EMDAWNWEBGPU_PORT
        "${PROJECT_SOURCE_DIR}/third_party/emdawnwebgpu/emdawnwebgpu.port.py"
        CACHE FILEPATH "Local Emdawnwebgpu port")
    if(NOT EXISTS "${LEISURE_EMDAWNWEBGPU_PORT}")
        message(FATAL_ERROR "Missing WebGPU port: ${LEISURE_EMDAWNWEBGPU_PORT}")
    endif()

    add_library(leisure_webgpu INTERFACE)
    # Emscripten reads the port and its JavaScript inputs at link time, so
    # compiler-generated dependency files do not cover changes to these files.
    get_filename_component(port_directory "${LEISURE_EMDAWNWEBGPU_PORT}" DIRECTORY)
    file(GLOB port_sources CONFIGURE_DEPENDS
        "${port_directory}/webgpu/src/*.js" "${port_directory}/webgpu/src/webgpu.cpp")
    set_property(TARGET leisure_webgpu PROPERTY INTERFACE_LINK_DEPENDS
        "${LEISURE_EMDAWNWEBGPU_PORT}" ${port_sources})
    set(LEISURE_WEB_BONSAI_FILE "" CACHE FILEPATH
        "Optional local Bonsai PLY for the Web Gaussian viewer")
    set(LEISURE_WEB_FONT_FILE "" CACHE FILEPATH
        "Optional local TTF font with CJK glyphs for Web UI")
    target_compile_options(leisure_webgpu INTERFACE
        "--use-port=${LEISURE_EMDAWNWEBGPU_PORT}")
    target_link_options(leisure_webgpu INTERFACE
        "--use-port=${LEISURE_EMDAWNWEBGPU_PORT}"
        -sUSE_GLFW=3
        -sJSPI=1
        -sEXIT_RUNTIME=1
        -sSTACK_SIZE=4194304
        -sINITIAL_MEMORY=134217728
        -sALLOW_MEMORY_GROWTH=1)
endfunction()

# Generate shaders once per asset root. The source paths are retained in the
# virtual file system because both .leshader and the resource locator use them.
function(leisure_web_shader_root name source_root mount)
    set(staging "${CMAKE_CURRENT_BINARY_DIR}/web-assets/${name}")
    set(target "leisure_web_shaders_${name}")
    leisure_compile_web_shaders("${target}" "${source_root}" "${staging}")
    file(GLOB_RECURSE files CONFIGURE_DEPENDS RELATIVE "${source_root}"
        "${source_root}/*.slang" "${source_root}/*.slangh"
        "${source_root}/*.leshader" "${source_root}/*.lepostprocess")
    foreach(file IN LISTS files)
        configure_file("${source_root}/${file}" "${staging}/${file}" COPYONLY)
        set_property(TARGET "${target}" APPEND PROPERTY LEISURE_WEB_SHADER_FILES
            "${staging}/${file}")
    endforeach()
    set_property(TARGET "${target}" PROPERTY LEISURE_WEB_MOUNT "${staging}@${mount}")
endfunction()

function(leisure_web_mount_shaders target name)
    set(bundle "leisure_web_shaders_${name}")
    if(TARGET "${bundle}")
        add_dependencies("${target}" "${bundle}")
        get_target_property(files "${bundle}" LEISURE_WEB_SHADER_FILES)
        get_target_property(mount "${bundle}" LEISURE_WEB_MOUNT)
        set_property(TARGET "${target}" APPEND PROPERTY LINK_DEPENDS "${files}")
        target_link_options("${target}" PRIVATE "SHELL:--preload-file \"${mount}\"")
    endif()
endfunction()

function(leisure_web_preload target source mount)
    if(NOT EXISTS "${source}" OR IS_DIRECTORY "${source}")
        message(FATAL_ERROR "Missing Web asset for ${target}: ${source}")
    endif()
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${source}")
    target_link_options(${target} PRIVATE "SHELL:--preload-file \"${source}@${mount}\"")
endfunction()

function(leisure_web_page target)
    set_target_properties(${target} PROPERTIES SUFFIX ".html")
    set(shell "${CMAKE_CURRENT_BINARY_DIR}/web-shells/${target}.html")
    if(LEISURE_WEB_FONT_FILE AND NOT target STREQUAL "events")
        leisure_web_preload(${target} "${LEISURE_WEB_FONT_FILE}" /resources/engine/fonts/ui.ttf)
    endif()
    configure_file("${PROJECT_SOURCE_DIR}/examples/web/shell.html.in" "${shell}" @ONLY)
    target_link_options(${target} PRIVATE "SHELL:--shell-file \"${shell}\"")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${shell}")
endfunction()

function(leisure_prepare_web_assets)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/LeisureWebShaders.cmake")
    leisure_web_shader_root(engine "${PROJECT_SOURCE_DIR}/engine/shaders" /resources/engine/shaders)
    if(LEISURE_BUILD_TESTS)
        leisure_web_page(leisure_rhi_conformance_tests)
        leisure_web_mount_shaders(leisure_rhi_conformance_tests engine)
        leisure_web_shader_root(tests "${PROJECT_SOURCE_DIR}/engine/tests/assets/shaders" /tests/shaders)
        leisure_web_mount_shaders(leisure_rhi_conformance_tests tests)
    endif()
    if(LEISURE_BUILD_EXAMPLES)
        leisure_prepare_example_assets()
        get_property(examples DIRECTORY PROPERTY LEISURE_WEB_EXAMPLE_TARGETS)
        list(JOIN examples "\",\"" names)
        set(LEISURE_WEB_EXAMPLES "[\"${names}\"]")
        set(index "${CMAKE_CURRENT_BINARY_DIR}/web-shells/index.html")
        configure_file("${PROJECT_SOURCE_DIR}/examples/web/index.html.in" "${index}" @ONLY)
        file(GENERATE OUTPUT "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/index.html" INPUT "${index}")
    endif()
endfunction()

function(leisure_register_web_tests)
    # Playwright and Pillow are needed only when running browser tests. Let
    # developers keep these in a separate environment from the shader tools.
    set(LEISURE_WEB_TEST_PYTHON "${Python3_EXECUTABLE}" CACHE FILEPATH
        "Host Python interpreter with Playwright and Pillow")
    set(runner "${LEISURE_WEB_TEST_PYTHON}" -B "${PROJECT_SOURCE_DIR}/tools/test_web_examples.py"
        --root "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}")
    add_test(NAME leisure_rhi_conformance_tests COMMAND ${runner}
        --examples leisure_rhi_conformance_tests
        --output "${CMAKE_BINARY_DIR}/test_artifacts/web_rhi")
    set_tests_properties(leisure_rhi_conformance_tests PROPERTIES
        LABELS "webgpu;rhi;conformance" TIMEOUT 180)

    if(LEISURE_BUILD_EXAMPLES AND LEISURE_ENABLE_DISPLAY_SMOKE_TESTS)
        if(LEISURE_DISPLAY_SMOKE_EXAMPLES STREQUAL "all")
            get_property(examples DIRECTORY PROPERTY LEISURE_WEB_EXAMPLE_TARGETS)
        else()
            string(REPLACE "," ";" examples "${LEISURE_DISPLAY_SMOKE_EXAMPLES}")
        endif()
        add_test(NAME leisure_web_example_smoke COMMAND ${runner}
            --examples ${examples} --output "${CMAKE_BINARY_DIR}/test_artifacts/web_examples")
        set_tests_properties(leisure_web_example_smoke PROPERTIES
            LABELS "webgpu;example_smoke_display")
    endif()
endfunction()
