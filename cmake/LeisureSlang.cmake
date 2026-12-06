include_guard(GLOBAL)

function(_leisure_get_imported_target_location target output_variable)
    get_target_property(_leisure_location ${target} IMPORTED_LOCATION)
    if(NOT _leisure_location OR _leisure_location MATCHES "-NOTFOUND$")
        get_target_property(
            _leisure_configurations ${target} IMPORTED_CONFIGURATIONS)
        foreach(_leisure_configuration IN LISTS _leisure_configurations)
            string(TOUPPER
                "${_leisure_configuration}" _leisure_configuration_upper)
            get_target_property(
                _leisure_location ${target}
                "IMPORTED_LOCATION_${_leisure_configuration_upper}")
            if(_leisure_location AND
               NOT _leisure_location MATCHES "-NOTFOUND$")
                break()
            endif()
        endforeach()
    endif()
    set(${output_variable} "${_leisure_location}" PARENT_SCOPE)
endfunction()

function(_leisure_find_slang_runtime_file
         output_variable base_name search_roots)
    if(WIN32)
        set(_leisure_names "${base_name}.dll")
        set(_leisure_path_suffixes bin Bin)
    elseif(APPLE)
        set(_leisure_names "lib${base_name}.dylib")
        set(_leisure_path_suffixes lib lib64 Lib)
    else()
        set(_leisure_names "lib${base_name}.so")
        set(_leisure_path_suffixes lib lib64 Lib)
    endif()

    find_file(_leisure_runtime_file
        NAMES ${_leisure_names}
        HINTS ${search_roots}
        PATH_SUFFIXES ${_leisure_path_suffixes}
        NO_CACHE)
    # Some Slang binary SDKs ship only a versioned compiler runtime (for
    # example libslang-compiler.0.dylib) while the other runtime/plugin files
    # retain unversioned names. Model that artifact explicitly instead of
    # weakening package validation or recursively copying the SDK directory.
    if(NOT _leisure_runtime_file AND NOT WIN32)
        set(_leisure_versioned_runtime_files)
        foreach(_leisure_root IN LISTS search_roots)
            foreach(_leisure_suffix IN LISTS _leisure_path_suffixes)
                if(APPLE)
                    file(GLOB _leisure_versioned_candidates
                        LIST_DIRECTORIES FALSE
                        "${_leisure_root}/${_leisure_suffix}/lib${base_name}.[0-9]*.dylib")
                else()
                    file(GLOB _leisure_versioned_candidates
                        LIST_DIRECTORIES FALSE
                        "${_leisure_root}/${_leisure_suffix}/lib${base_name}.so.[0-9]*")
                endif()
                list(APPEND _leisure_versioned_runtime_files
                    ${_leisure_versioned_candidates})
            endforeach()
        endforeach()
        list(REMOVE_DUPLICATES _leisure_versioned_runtime_files)
        list(SORT _leisure_versioned_runtime_files COMPARE NATURAL)
        list(LENGTH _leisure_versioned_runtime_files
            _leisure_versioned_runtime_count)
        if(_leisure_versioned_runtime_count GREATER 0)
            math(EXPR _leisure_versioned_runtime_index
                "${_leisure_versioned_runtime_count} - 1")
            list(GET _leisure_versioned_runtime_files
                ${_leisure_versioned_runtime_index} _leisure_runtime_file)
        endif()
    endif()
    set(${output_variable} "${_leisure_runtime_file}" PARENT_SCOPE)
endfunction()

function(_leisure_add_slang_runtime_target
         target_name base_name search_roots)
    if(TARGET ${target_name})
        return()
    endif()

    _leisure_find_slang_runtime_file(
        _leisure_runtime_file "${base_name}" "${search_roots}")
    if(_leisure_runtime_file)
        add_library(${target_name} SHARED IMPORTED GLOBAL)
        set_target_properties(${target_name} PROPERTIES
            IMPORTED_LOCATION "${_leisure_runtime_file}")
    endif()
endfunction()

function(leisure_configure_slang)
    set(LEISURE_SLANG_ROOT "" CACHE PATH
        "Preferred Slang SDK root. Defaults to SLANG_ROOT, then legacy VULKAN_SDK discovery.")
    set(LEISURE_SLANGC_EXECUTABLE "" CACHE FILEPATH
        "slangc executable used for build-time shader artifact compilation")

    set(_leisure_slang_roots)
    set(_leisure_preferred_slang_root)
    if(LEISURE_SLANG_ROOT)
        list(APPEND _leisure_slang_roots "${LEISURE_SLANG_ROOT}")
        set(_leisure_preferred_slang_root "${LEISURE_SLANG_ROOT}")
    endif()
    if(DEFINED ENV{SLANG_ROOT})
        list(APPEND _leisure_slang_roots "$ENV{SLANG_ROOT}")
        if(NOT _leisure_preferred_slang_root)
            set(_leisure_preferred_slang_root "$ENV{SLANG_ROOT}")
        endif()
    endif()
    if(DEFINED ENV{VULKAN_SDK})
        list(APPEND _leisure_slang_roots "$ENV{VULKAN_SDK}")
    endif()
    list(APPEND _leisure_slang_roots
        "${PROJECT_SOURCE_DIR}/third_party/slang"
        "${PROJECT_SOURCE_DIR}/third_party/Slang")
    list(REMOVE_DUPLICATES _leisure_slang_roots)

    # An explicitly selected Slang root owns all Slang components. Avoid
    # reusing cached or Vulkan SDK package configurations from another version.
    if(_leisure_preferred_slang_root)
        unset(slang_DIR CACHE)
        find_package(slang CONFIG QUIET
            PATHS
                "${_leisure_preferred_slang_root}/cmake"
                "${_leisure_preferred_slang_root}/cmake/slang"
                "${_leisure_preferred_slang_root}/lib/cmake/slang"
            NO_DEFAULT_PATH)
    else()
        find_package(slang CONFIG QUIET
            HINTS ${_leisure_slang_roots}
            PATH_SUFFIXES lib/cmake/slang)
    endif()

    foreach(_leisure_slang_target IN ITEMS
            slang::slang
            slang::slangc
            slang::slang-glslang
            slang::slang-glsl-module)
        if(TARGET ${_leisure_slang_target})
            get_target_property(_leisure_slang_target_is_global
                ${_leisure_slang_target} IMPORTED_GLOBAL)
            if(NOT _leisure_slang_target_is_global)
                set_property(TARGET ${_leisure_slang_target}
                    PROPERTY IMPORTED_GLOBAL TRUE)
            endif()
        endif()
    endforeach()

    if(slang_DIR)
        get_filename_component(
            _leisure_slang_package_root "${slang_DIR}/.." ABSOLUTE)
        if(NOT EXISTS "${_leisure_slang_package_root}/include/slang/slang.h")
            get_filename_component(
                _leisure_slang_package_root "${slang_DIR}/../../.." ABSOLUTE)
        endif()
        list(APPEND _leisure_slang_roots "${_leisure_slang_package_root}")
        list(REMOVE_DUPLICATES _leisure_slang_roots)
    endif()

    if(_leisure_preferred_slang_root)
        set(_leisure_slang_component_roots
            "${_leisure_preferred_slang_root}")
        if(_leisure_slang_package_root)
            list(APPEND _leisure_slang_component_roots
                "${_leisure_slang_package_root}")
        endif()
    else()
        set(_leisure_slang_component_roots "${_leisure_slang_roots}")
    endif()
    list(REMOVE_DUPLICATES _leisure_slang_component_roots)

    # Some SDK layouts omit slangConfig.cmake. Model their binaries with the
    # same imported target names used by the official Slang CMake package.
    if(NOT TARGET slang::slang)
        find_path(_leisure_slang_include_dir
            NAMES slang/slang.h
            HINTS ${_leisure_slang_component_roots}
            PATH_SUFFIXES include Include
            NO_CACHE)
        _leisure_find_slang_runtime_file(
            _leisure_slang_runtime "slang"
            "${_leisure_slang_component_roots}")

        if(WIN32)
            find_library(_leisure_slang_import_library
                NAMES slang
                HINTS ${_leisure_slang_component_roots}
                PATH_SUFFIXES lib Lib
                NO_CACHE)
        else()
            set(_leisure_slang_import_library
                "${_leisure_slang_runtime}")
        endif()

        if(_leisure_slang_include_dir AND
           _leisure_slang_runtime AND
           _leisure_slang_import_library)
            add_library(slang::slang SHARED IMPORTED GLOBAL)
            set_target_properties(slang::slang PROPERTIES
                IMPORTED_LOCATION "${_leisure_slang_runtime}"
                INTERFACE_INCLUDE_DIRECTORIES
                    "${_leisure_slang_include_dir}")
            if(WIN32)
                set_target_properties(slang::slang PROPERTIES
                    IMPORTED_IMPLIB "${_leisure_slang_import_library}")
            endif()
            set(_leisure_slang_source "SDK layout")
        endif()
    else()
        set(_leisure_slang_source "CMake package")
    endif()

    set(_leisure_slangc_override "${LEISURE_SLANGC_EXECUTABLE}")
    if(_leisure_preferred_slang_root AND
       _leisure_slangc_override AND
       EXISTS "${_leisure_slangc_override}")
        file(REAL_PATH "${_leisure_preferred_slang_root}"
            _leisure_preferred_slang_root_real)
        file(REAL_PATH "${_leisure_slangc_override}"
            _leisure_slangc_override_real)
        cmake_path(IS_PREFIX _leisure_preferred_slang_root_real
            "${_leisure_slangc_override_real}" NORMALIZE
            _leisure_slangc_override_is_preferred)
        if(NOT _leisure_slangc_override_is_preferred)
            message(STATUS
                "Ignoring cached LEISURE_SLANGC_EXECUTABLE outside the "
                "selected Slang SDK: ${LEISURE_SLANGC_EXECUTABLE}")
            unset(_leisure_slangc_override)
        endif()
    endif()

    if(_leisure_slangc_override AND
       EXISTS "${_leisure_slangc_override}")
        set(_leisure_slangc "${_leisure_slangc_override}")
    elseif(TARGET slang::slangc)
        _leisure_get_imported_target_location(
            slang::slangc _leisure_slangc)
    else()
        find_program(_leisure_slangc
            NAMES slangc
            HINTS ${_leisure_slang_component_roots}
            PATH_SUFFIXES bin Bin
            NO_CACHE)
    endif()
    if(_leisure_slangc AND NOT TARGET slang::slangc)
        add_executable(slang::slangc IMPORTED GLOBAL)
        set_target_properties(slang::slangc PROPERTIES
            IMPORTED_LOCATION "${_leisure_slangc}")
    endif()
    if(_leisure_slangc)
        set(LEISURE_SLANGC_EXECUTABLE "${_leisure_slangc}" CACHE FILEPATH
            "slangc executable used for build-time shader artifact compilation"
            FORCE)
    endif()

    _leisure_add_slang_runtime_target(
        slang::slang-glslang "slang-glslang"
        "${_leisure_slang_component_roots}")
    _leisure_add_slang_runtime_target(
        slang::slang-glsl-module "slang-glsl-module"
        "${_leisure_slang_component_roots}")
    _leisure_add_slang_runtime_target(
        slang::slang-compiler "slang-compiler"
        "${_leisure_slang_component_roots}")
    if(WIN32 AND "D3D12" IN_LIST LEISURE_RHI_BACKENDS)
        # Slang delegates in-process DXIL generation to DXC at runtime. Keeping
        # this as an imported artifact makes the downstream compiler an explicit
        # package dependency instead of silently resolving it from a developer
        # Vulkan SDK PATH.
        _leisure_add_slang_runtime_target(
            slang::dxcompiler "dxcompiler" "${_leisure_slang_roots}")
    endif()

    set(_leisure_missing_slang_components)
    foreach(_leisure_target IN ITEMS
            slang::slang
            slang::slangc
            slang::slang-compiler
            slang::slang-glslang
            slang::slang-glsl-module)
        if(NOT TARGET ${_leisure_target})
            list(APPEND _leisure_missing_slang_components
                "${_leisure_target}")
        endif()
    endforeach()
    if(WIN32 AND "D3D12" IN_LIST LEISURE_RHI_BACKENDS AND
       NOT TARGET slang::dxcompiler)
        list(APPEND _leisure_missing_slang_components
            "slang::dxcompiler")
    endif()
    if(_leisure_missing_slang_components)
        list(JOIN _leisure_missing_slang_components ", "
            _leisure_missing_slang_components_text)
        message(FATAL_ERROR
            "Slang SDK is incomplete (missing: "
            "${_leisure_missing_slang_components_text}). Set "
            "LEISURE_SLANG_ROOT or SLANG_ROOT to a standalone Slang "
            "installation. VULKAN_SDK is considered only when no standalone "
            "root is selected.")
    endif()

    if(NOT EXISTS "${LEISURE_SLANGC_EXECUTABLE}")
        message(FATAL_ERROR
            "slangc was not found at '${LEISURE_SLANGC_EXECUTABLE}'. Set "
            "LEISURE_SLANGC_EXECUTABLE to a valid compiler executable.")
    endif()

    if(NOT _leisure_slang_source)
        set(_leisure_slang_source "CMake package with SDK supplements")
    endif()
    set(LEISURE_SLANG_SOURCE "${_leisure_slang_source}" PARENT_SCOPE)
    set(LEISURE_SLANGC_EXECUTABLE
        "${LEISURE_SLANGC_EXECUTABLE}" PARENT_SCOPE)
endfunction()
