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

    if(LEISURE_RUNTIME_ASSETS_ASSET_ROOT)
        add_custom_command(
            TARGET ${target_name}
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                    "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/game"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${LEISURE_RUNTIME_ASSETS_ASSET_ROOT}"
                    "${LEISURE_RUNTIME_ASSETS_DESTINATION}/resources/game"
            COMMENT
                "Copying Leisure runtime asset root from ${LEISURE_RUNTIME_ASSETS_ASSET_ROOT}")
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
