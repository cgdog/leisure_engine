get_filename_component(
    LEISURE_RUNTIME_ASSETS_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
get_filename_component(
    LEISURE_RUNTIME_ASSETS_ROOT_DIR
    "${LEISURE_RUNTIME_ASSETS_CMAKE_DIR}/.." ABSOLUTE)

if(NOT LEISURE_RUNTIME_ASSETS_SHADER_DIR)
    if(IS_DIRECTORY
       "${LEISURE_RUNTIME_ASSETS_ROOT_DIR}/engine/shaders")
        set(LEISURE_RUNTIME_ASSETS_SHADER_DIR
            "${LEISURE_RUNTIME_ASSETS_ROOT_DIR}/engine/shaders")
    elseif(IS_DIRECTORY
           "${LEISURE_RUNTIME_ASSETS_ROOT_DIR}/resources/engine/shaders")
        set(LEISURE_RUNTIME_ASSETS_SHADER_DIR
            "${LEISURE_RUNTIME_ASSETS_ROOT_DIR}/resources/engine/shaders")
    else()
        message(FATAL_ERROR
            "Cannot locate Leisure Engine runtime shaders relative to "
            "${CMAKE_CURRENT_LIST_FILE}. Set LEISURE_RUNTIME_ASSETS_SHADER_DIR "
            "to the packaged runtime shader directory.")
    endif()
endif()

function(_leisure_stage_slang_artifacts target_name)
    set(options)
    set(one_value_args
        SOURCE_ROOT ARTIFACT_ROOT ARTIFACT_EXTENSION DESTINATION)
    set(multi_value_args SOURCES)
    cmake_parse_arguments(
        LEISURE_STAGE_SLANG
        "${options}"
        "${one_value_args}"
        "${multi_value_args}"
        ${ARGN})

    set(_leisure_stage_commands)
    foreach(_leisure_stage_source IN LISTS LEISURE_STAGE_SLANG_SOURCES)
        file(REAL_PATH "${_leisure_stage_source}"
            _leisure_stage_source_absolute)
        file(RELATIVE_PATH _leisure_stage_relative
            "${LEISURE_STAGE_SLANG_SOURCE_ROOT}"
            "${_leisure_stage_source_absolute}")
        string(REGEX REPLACE "\\.slang$"
            ".${LEISURE_STAGE_SLANG_ARTIFACT_EXTENSION}"
            _leisure_stage_artifact_relative
            "${_leisure_stage_relative}")
        get_filename_component(_leisure_stage_relative_directory
            "${_leisure_stage_artifact_relative}" DIRECTORY)
        set(_leisure_stage_destination_directory
            "${LEISURE_STAGE_SLANG_DESTINATION}")
        if(_leisure_stage_relative_directory)
            string(APPEND _leisure_stage_destination_directory
                "/${_leisure_stage_relative_directory}")
        endif()
        list(APPEND _leisure_stage_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${_leisure_stage_destination_directory}"
            # Always refresh the staged artifact after the source copy. Runtime
            # freshness checks intentionally compare mtimes; copy_if_different
            # could leave valid build-owned bytecode older than a freshly
            # staged source and trigger unnecessary cold-start compilation.
            COMMAND "${CMAKE_COMMAND}" -E copy
                    "${LEISURE_STAGE_SLANG_ARTIFACT_ROOT}/${_leisure_stage_artifact_relative}"
                    "${LEISURE_STAGE_SLANG_DESTINATION}/${_leisure_stage_artifact_relative}")
    endforeach()

    add_custom_command(
        TARGET ${target_name}
        POST_BUILD
        ${_leisure_stage_commands}
        COMMENT "Staging current Slang artifacts for ${target_name}"
        VERBATIM)
endfunction()

function(leisure_compile_slang_spirv_assets target_name)
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR
            "leisure_compile_slang_spirv_assets target does not exist: "
            "${target_name}")
    endif()
    if(NOT TARGET slang::slangc)
        message(FATAL_ERROR
            "leisure_compile_slang_spirv_assets requires slang::slangc. "
            "Call leisure_configure_slang before using the helper.")
    endif()

    set(options)
    set(one_value_args DESTINATION SOURCE_ROOT ARTIFACT_ROOT TARGET_NAME)
    set(multi_value_args SOURCES)
    cmake_parse_arguments(
        LEISURE_SLANG_SPIRV
        "${options}"
        "${one_value_args}"
        "${multi_value_args}"
        ${ARGN})

    if(NOT LEISURE_SLANG_SPIRV_DESTINATION)
        message(FATAL_ERROR
            "leisure_compile_slang_spirv_assets requires DESTINATION")
    endif()
    if(NOT LEISURE_SLANG_SPIRV_SOURCES)
        message(FATAL_ERROR
            "leisure_compile_slang_spirv_assets requires SOURCES")
    endif()
    if(NOT LEISURE_SLANG_SPIRV_SOURCE_ROOT)
        set(LEISURE_SLANG_SPIRV_SOURCE_ROOT
            "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    file(REAL_PATH "${LEISURE_SLANG_SPIRV_SOURCE_ROOT}"
        _leisure_slang_source_root)
    if(LEISURE_SLANG_SPIRV_ARTIFACT_ROOT)
        set(_leisure_slang_artifact_root
            "${LEISURE_SLANG_SPIRV_ARTIFACT_ROOT}")
    else()
        set(_leisure_slang_artifact_root
            "${CMAKE_CURRENT_BINARY_DIR}/leisure_slang_spirv/${target_name}")
    endif()
    set(_leisure_slang_outputs)
    foreach(_leisure_slang_source IN LISTS LEISURE_SLANG_SPIRV_SOURCES)
        file(REAL_PATH "${_leisure_slang_source}"
            _leisure_slang_source_absolute
            BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        file(RELATIVE_PATH _leisure_slang_relative
            "${_leisure_slang_source_root}"
            "${_leisure_slang_source_absolute}")
        if(_leisure_slang_relative MATCHES "^\\.\\.")
            message(FATAL_ERROR
                "Slang source is outside SOURCE_ROOT: "
                "${_leisure_slang_source_absolute}")
        endif()
        if(NOT _leisure_slang_relative MATCHES "\\.slang$")
            message(FATAL_ERROR
                "Slang source must end in .slang: "
                "${_leisure_slang_source_absolute}")
        endif()

        string(REGEX REPLACE "\\.slang$" ".spv"
            _leisure_slang_artifact_relative
            "${_leisure_slang_relative}")
        set(_leisure_slang_artifact
            "${_leisure_slang_artifact_root}/${_leisure_slang_artifact_relative}")
        set(_leisure_slang_depfile
            "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/leisure_slang_depfiles/${target_name}/spirv/${_leisure_slang_artifact_relative}.d")
        get_filename_component(_leisure_slang_artifact_directory
            "${_leisure_slang_artifact}" DIRECTORY)
        get_filename_component(_leisure_slang_depfile_directory
            "${_leisure_slang_depfile}" DIRECTORY)
        add_custom_command(
            OUTPUT "${_leisure_slang_artifact}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${_leisure_slang_artifact_directory}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${_leisure_slang_depfile_directory}"
            COMMAND "$<TARGET_FILE:slang::slangc>"
                    "${_leisure_slang_source_absolute}"
                    -target spirv
                    -entry main
                    -matrix-layout-column-major
                    -DLE_SHADER_TARGET_VULKAN=1
                    -DLE_SHADER_TARGET_METAL=0
                    -DLE_SHADER_TARGET_D3D12=0
                    -depfile "${_leisure_slang_depfile}"
                    -o "${_leisure_slang_artifact}"
            DEPENDS "${_leisure_slang_source_absolute}"
            DEPFILE "${_leisure_slang_depfile}"
            COMMENT
                "Compiling ${_leisure_slang_relative} to SPIR-V"
            VERBATIM)
        list(APPEND _leisure_slang_outputs "${_leisure_slang_artifact}")
    endforeach()

    if(LEISURE_SLANG_SPIRV_TARGET_NAME)
        set(_leisure_slang_target "${LEISURE_SLANG_SPIRV_TARGET_NAME}")
    else()
        set(_leisure_slang_target "${target_name}_slang_spirv_assets")
    endif()
    if(TARGET ${_leisure_slang_target})
        message(FATAL_ERROR
            "leisure_compile_slang_spirv_assets may only be called once per "
            "target: ${target_name}")
    endif()
    add_custom_target(${_leisure_slang_target}
        DEPENDS ${_leisure_slang_outputs})
    add_dependencies(${target_name} ${_leisure_slang_target})
    _leisure_stage_slang_artifacts(
        ${target_name}
        SOURCE_ROOT "${_leisure_slang_source_root}"
        SOURCES ${LEISURE_SLANG_SPIRV_SOURCES}
        ARTIFACT_ROOT "${_leisure_slang_artifact_root}"
        ARTIFACT_EXTENSION spv
        DESTINATION "${LEISURE_SLANG_SPIRV_DESTINATION}")
endfunction()

function(leisure_attach_engine_slang_spirv_assets target_name)
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR
            "leisure_attach_engine_slang_spirv_assets target does not exist: "
            "${target_name}")
    endif()
    set(options)
    set(one_value_args DESTINATION)
    cmake_parse_arguments(
        LEISURE_ENGINE_SPIRV
        "${options}"
        "${one_value_args}"
        ""
        ${ARGN})
    if(NOT LEISURE_ENGINE_SPIRV_DESTINATION)
        message(FATAL_ERROR
            "leisure_attach_engine_slang_spirv_assets requires DESTINATION")
    endif()

    set(_leisure_engine_spirv_root
        "${CMAKE_BINARY_DIR}/leisure_slang_spirv/engine_runtime")
    if(NOT TARGET leisure_engine_slang_spirv_assets)
        file(GLOB_RECURSE _leisure_engine_slang_sources CONFIGURE_DEPENDS
            "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}/*.slang")
        leisure_compile_slang_spirv_assets(
            ${target_name}
            SOURCE_ROOT "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}"
            SOURCES ${_leisure_engine_slang_sources}
            ARTIFACT_ROOT "${_leisure_engine_spirv_root}"
            TARGET_NAME leisure_engine_slang_spirv_assets
            DESTINATION "${LEISURE_ENGINE_SPIRV_DESTINATION}")
        return()
    endif()

    add_dependencies(${target_name} leisure_engine_slang_spirv_assets)
    file(GLOB_RECURSE _leisure_engine_slang_sources CONFIGURE_DEPENDS
        "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}/*.slang")
    _leisure_stage_slang_artifacts(
        ${target_name}
        SOURCE_ROOT "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}"
        SOURCES ${_leisure_engine_slang_sources}
        ARTIFACT_ROOT "${_leisure_engine_spirv_root}"
        ARTIFACT_EXTENSION spv
        DESTINATION "${LEISURE_ENGINE_SPIRV_DESTINATION}")
endfunction()

function(leisure_compile_slang_dxil_assets target_name)
    if(NOT WIN32)
        return()
    endif()
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR
            "leisure_compile_slang_dxil_assets target does not exist: "
            "${target_name}")
    endif()
    if(NOT TARGET slang::slangc)
        message(FATAL_ERROR
            "leisure_compile_slang_dxil_assets requires slang::slangc. "
            "Call leisure_configure_slang before using the helper.")
    endif()

    set(options)
    set(one_value_args DESTINATION SOURCE_ROOT ARTIFACT_ROOT TARGET_NAME)
    set(multi_value_args SOURCES)
    cmake_parse_arguments(
        LEISURE_SLANG_DXIL
        "${options}"
        "${one_value_args}"
        "${multi_value_args}"
        ${ARGN})

    if(NOT LEISURE_SLANG_DXIL_DESTINATION)
        message(FATAL_ERROR
            "leisure_compile_slang_dxil_assets requires DESTINATION")
    endif()
    if(NOT LEISURE_SLANG_DXIL_SOURCES)
        message(FATAL_ERROR
            "leisure_compile_slang_dxil_assets requires SOURCES")
    endif()
    if(NOT LEISURE_SLANG_DXIL_SOURCE_ROOT)
        set(LEISURE_SLANG_DXIL_SOURCE_ROOT
            "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    if(NOT LEISURE_SLANG_DXIL_ARTIFACT_ROOT)
        set(LEISURE_SLANG_DXIL_ARTIFACT_ROOT
            "${CMAKE_CURRENT_BINARY_DIR}/leisure_slang_dxil/${target_name}")
    endif()
    if(NOT LEISURE_SLANG_DXIL_TARGET_NAME)
        set(LEISURE_SLANG_DXIL_TARGET_NAME
            "${target_name}_slang_dxil_assets")
    endif()

    file(REAL_PATH "${LEISURE_SLANG_DXIL_SOURCE_ROOT}"
        _leisure_slang_source_root)
    set(_leisure_slang_outputs)
    foreach(_leisure_slang_source IN LISTS LEISURE_SLANG_DXIL_SOURCES)
        file(REAL_PATH "${_leisure_slang_source}"
            _leisure_slang_source_absolute
            BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        file(RELATIVE_PATH _leisure_slang_relative
            "${_leisure_slang_source_root}"
            "${_leisure_slang_source_absolute}")
        if(_leisure_slang_relative MATCHES "^\\.\\.")
            message(FATAL_ERROR
                "Slang source is outside SOURCE_ROOT: "
                "${_leisure_slang_source_absolute}")
        endif()
        if(NOT _leisure_slang_relative MATCHES "\\.slang$")
            message(FATAL_ERROR
                "Slang source must end in .slang: "
                "${_leisure_slang_source_absolute}")
        endif()

        string(REGEX REPLACE "\\.slang$" ".dxil"
            _leisure_slang_artifact_relative
            "${_leisure_slang_relative}")
        set(_leisure_slang_artifact
            "${LEISURE_SLANG_DXIL_ARTIFACT_ROOT}/${_leisure_slang_artifact_relative}")
        set(_leisure_slang_depfile
            "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/leisure_slang_depfiles/${target_name}/dxil/${_leisure_slang_artifact_relative}.d")
        get_filename_component(_leisure_slang_artifact_directory
            "${_leisure_slang_artifact}" DIRECTORY)
        get_filename_component(_leisure_slang_depfile_directory
            "${_leisure_slang_depfile}" DIRECTORY)
        add_custom_command(
            OUTPUT "${_leisure_slang_artifact}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${_leisure_slang_artifact_directory}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${_leisure_slang_depfile_directory}"
            COMMAND "$<TARGET_FILE:slang::slangc>"
                    "${_leisure_slang_source_absolute}"
                    -target dxil
                    -profile sm_6_0
                    -entry main
                    -matrix-layout-column-major
                    -DLE_SHADER_TARGET_D3D12=1
                    -DLE_SHADER_TARGET_VULKAN=0
                    -DLE_SHADER_TARGET_METAL=0
                    -depfile "${_leisure_slang_depfile}"
                    -o "${_leisure_slang_artifact}"
            DEPENDS "${_leisure_slang_source_absolute}"
            DEPFILE "${_leisure_slang_depfile}"
            COMMENT
                "Compiling ${_leisure_slang_relative} to DXIL"
            VERBATIM)
        list(APPEND _leisure_slang_outputs "${_leisure_slang_artifact}")
    endforeach()

    if(TARGET ${LEISURE_SLANG_DXIL_TARGET_NAME})
        message(FATAL_ERROR
            "DXIL asset target already exists: "
            "${LEISURE_SLANG_DXIL_TARGET_NAME}")
    endif()
    add_custom_target(${LEISURE_SLANG_DXIL_TARGET_NAME}
        DEPENDS ${_leisure_slang_outputs})
    add_dependencies(${target_name} ${LEISURE_SLANG_DXIL_TARGET_NAME})
    _leisure_stage_slang_artifacts(
        ${target_name}
        SOURCE_ROOT "${_leisure_slang_source_root}"
        SOURCES ${LEISURE_SLANG_DXIL_SOURCES}
        ARTIFACT_ROOT "${LEISURE_SLANG_DXIL_ARTIFACT_ROOT}"
        ARTIFACT_EXTENSION dxil
        DESTINATION "${LEISURE_SLANG_DXIL_DESTINATION}")
endfunction()

function(leisure_attach_engine_slang_dxil_assets target_name)
    if(NOT WIN32)
        return()
    endif()
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR
            "leisure_attach_engine_slang_dxil_assets target does not exist: "
            "${target_name}")
    endif()
    set(options)
    set(one_value_args DESTINATION)
    cmake_parse_arguments(
        LEISURE_ENGINE_DXIL
        "${options}"
        "${one_value_args}"
        ""
        ${ARGN})
    if(NOT LEISURE_ENGINE_DXIL_DESTINATION)
        message(FATAL_ERROR
            "leisure_attach_engine_slang_dxil_assets requires DESTINATION")
    endif()

    set(_leisure_engine_dxil_root
        "${CMAKE_BINARY_DIR}/leisure_slang_dxil/engine_runtime")
    if(NOT TARGET leisure_engine_slang_dxil_assets)
        file(GLOB_RECURSE _leisure_engine_slang_sources CONFIGURE_DEPENDS
            "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}/*.slang")
        leisure_compile_slang_dxil_assets(
            ${target_name}
            SOURCE_ROOT "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}"
            SOURCES ${_leisure_engine_slang_sources}
            ARTIFACT_ROOT "${_leisure_engine_dxil_root}"
            TARGET_NAME leisure_engine_slang_dxil_assets
            DESTINATION "${LEISURE_ENGINE_DXIL_DESTINATION}")
        return()
    endif()

    add_dependencies(${target_name} leisure_engine_slang_dxil_assets)
    file(GLOB_RECURSE _leisure_engine_slang_sources CONFIGURE_DEPENDS
        "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}/*.slang")
    _leisure_stage_slang_artifacts(
        ${target_name}
        SOURCE_ROOT "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}"
        SOURCES ${_leisure_engine_slang_sources}
        ARTIFACT_ROOT "${_leisure_engine_dxil_root}"
        ARTIFACT_EXTENSION dxil
        DESTINATION "${LEISURE_ENGINE_DXIL_DESTINATION}")
endfunction()

# Stage one application-owned asset root and compile every Slang source under
# it into backend artifacts alongside the copied sources. The caller owns the
# destination namespace; this helper never places game content under
# resources/engine.
function(leisure_attach_runtime_asset_root target_name)
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR
            "leisure_attach_runtime_asset_root target does not exist: "
            "${target_name}")
    endif()

    set(options)
    set(one_value_args SOURCE_ROOT DESTINATION TARGET_NAME)
    cmake_parse_arguments(
        LEISURE_ASSET_ROOT
        "${options}"
        "${one_value_args}"
        ""
        ${ARGN})

    if(NOT LEISURE_ASSET_ROOT_SOURCE_ROOT)
        message(FATAL_ERROR
            "leisure_attach_runtime_asset_root requires SOURCE_ROOT")
    endif()
    if(NOT IS_DIRECTORY "${LEISURE_ASSET_ROOT_SOURCE_ROOT}")
        message(FATAL_ERROR
            "Runtime asset root does not exist: "
            "${LEISURE_ASSET_ROOT_SOURCE_ROOT}")
    endif()
    if(NOT LEISURE_ASSET_ROOT_DESTINATION)
        message(FATAL_ERROR
            "leisure_attach_runtime_asset_root requires DESTINATION")
    endif()

    if(LEISURE_ASSET_ROOT_TARGET_NAME)
        set(_leisure_asset_target_prefix
            "${LEISURE_ASSET_ROOT_TARGET_NAME}")
    else()
        set(_leisure_asset_target_prefix "${target_name}_runtime_assets")
    endif()
    string(MAKE_C_IDENTIFIER "${_leisure_asset_target_prefix}"
        _leisure_asset_target_prefix)

    add_custom_command(
        TARGET ${target_name}
        POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E remove_directory
                "${LEISURE_ASSET_ROOT_DESTINATION}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${LEISURE_ASSET_ROOT_DESTINATION}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${LEISURE_ASSET_ROOT_SOURCE_ROOT}"
                "${LEISURE_ASSET_ROOT_DESTINATION}"
        COMMENT
            "Copying runtime asset root from ${LEISURE_ASSET_ROOT_SOURCE_ROOT}")

    file(GLOB_RECURSE _leisure_asset_slang_sources CONFIGURE_DEPENDS
        "${LEISURE_ASSET_ROOT_SOURCE_ROOT}/*.slang")
    if(NOT _leisure_asset_slang_sources)
        return()
    endif()

    leisure_compile_slang_spirv_assets(
        ${target_name}
        SOURCE_ROOT "${LEISURE_ASSET_ROOT_SOURCE_ROOT}"
        SOURCES ${_leisure_asset_slang_sources}
        ARTIFACT_ROOT
            "${CMAKE_BINARY_DIR}/leisure_slang_spirv/${_leisure_asset_target_prefix}"
        TARGET_NAME "${_leisure_asset_target_prefix}_slang_spirv_assets"
        DESTINATION "${LEISURE_ASSET_ROOT_DESTINATION}")

    leisure_compile_slang_dxil_assets(
        ${target_name}
        SOURCE_ROOT "${LEISURE_ASSET_ROOT_SOURCE_ROOT}"
        SOURCES ${_leisure_asset_slang_sources}
        ARTIFACT_ROOT
            "${CMAKE_BINARY_DIR}/leisure_slang_dxil/${_leisure_asset_target_prefix}"
        TARGET_NAME "${_leisure_asset_target_prefix}_slang_dxil_assets"
        DESTINATION "${LEISURE_ASSET_ROOT_DESTINATION}")
endfunction()

function(leisure_copy_runtime_assets target_name)
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR
            "leisure_copy_runtime_assets target does not exist: ${target_name}")
    endif()

    set(options)
    set(one_value_args DESTINATION ASSET_ROOT)
    set(multi_value_args ASSET_DIRECTORIES)
    cmake_parse_arguments(
        LEISURE_RUNTIME_ASSETS
        "${options}"
        "${one_value_args}"
        "${multi_value_args}"
        ${ARGN})

    if(NOT LEISURE_RUNTIME_ASSETS_DESTINATION)
        set(LEISURE_RUNTIME_ASSETS_DESTINATION
            "$<TARGET_FILE_DIR:${target_name}>")
    endif()

    add_custom_command(
        TARGET ${target_name}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/engine/shaders"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${LEISURE_RUNTIME_ASSETS_SHADER_DIR}"
                "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/engine/shaders"
        COMMENT "Copying Leisure Engine runtime shaders for ${target_name}")

    leisure_attach_engine_slang_spirv_assets(
        ${target_name}
        DESTINATION
            "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/engine/shaders")

    leisure_attach_engine_slang_dxil_assets(
        ${target_name}
        DESTINATION
            "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/engine/shaders")

    if(LEISURE_RUNTIME_ASSETS_ASSET_ROOT)
        leisure_attach_runtime_asset_root(
            ${target_name}
            SOURCE_ROOT "${LEISURE_RUNTIME_ASSETS_ASSET_ROOT}"
            DESTINATION
                "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/game"
            TARGET_NAME "${target_name}_game")
    endif()

    foreach(_leisure_asset_directory IN LISTS
            LEISURE_RUNTIME_ASSETS_ASSET_DIRECTORIES)
        get_filename_component(
            _leisure_asset_name "${_leisure_asset_directory}" NAME)
        add_custom_command(
            TARGET ${target_name}
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                    "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/game"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${_leisure_asset_directory}"
                    "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/game/${_leisure_asset_name}"
            COMMENT
                "Copying Leisure runtime assets from ${_leisure_asset_directory}")
    endforeach()
endfunction()
