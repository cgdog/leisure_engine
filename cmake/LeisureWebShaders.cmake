# Stage WGSL and target-specific reflection beside the virtual .slang paths.
# Each input has a single build rule even when shared by multiple Web examples.
function(leisure_compile_web_shaders target_name source_root destination)
    set(tools "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools")
    get_filename_component(source_root "${source_root}" ABSOLUTE)
    get_filename_component(destination "${destination}" ABSOLUTE
        BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${source_root}/*.slang")
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS "${source_root}/*.slangh")
    set(outputs)
    foreach(source IN LISTS sources)
        file(RELATIVE_PATH relative "${source_root}" "${source}")
        string(REGEX REPLACE "\\.slang$" ".wgsl" relative "${relative}")
        set(shader "${destination}/${relative}")
        add_custom_command(
            OUTPUT "${shader}" "${shader}.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${tools}/compile_web_shader.py"
                --slangc "${LEISURE_SLANGC_EXECUTABLE}"
                --root "${source_root}" --source "${source}" --output "${shader}"
            DEPENDS "${source}" ${headers} "${LEISURE_SLANGC_EXECUTABLE}"
                "${tools}/compile_web_shader.py" "${tools}/shader_artifact_manifest.py"
            COMMENT "Compiling WebGPU shader ${relative}"
            VERBATIM)
        list(APPEND outputs "${shader}" "${shader}.json")
    endforeach()
    add_custom_target(${target_name} DEPENDS ${outputs})
    set_property(TARGET ${target_name} PROPERTY LEISURE_WEB_SHADER_FILES "${outputs}")
endfunction()
