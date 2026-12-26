set(LEISURE_PACKAGE_TARGETS
    primitives
    resource_test
    gltf_demo
    custom_shader
    directional_shadow
    animation_demo
    transparency
    split_screen
    events
    input_system
    physics_falling
    physics_character
    instancing
    gaussian_splatting_synthetic
    gaussian_splatting_bonsai
    render_texture
    post_processing
    pbr_refraction
    pbr_scattering
    audio_demo
    serialization_demo)

set(_leisure_install_targets)
foreach(_leisure_target IN LISTS LEISURE_PACKAGE_TARGETS)
    if(TARGET ${_leisure_target})
        list(APPEND _leisure_install_targets ${_leisure_target})
        if(APPLE)
            set_property(
                TARGET ${_leisure_target}
                PROPERTY INSTALL_RPATH "@loader_path")
        elseif(UNIX)
            set_property(
                TARGET ${_leisure_target}
                PROPERTY INSTALL_RPATH "$ORIGIN")
        endif()
    endif()
endforeach()

# Windows dependencies are intentionally explicit: all engine dependencies are
# static except the Slang runtime and compiler plugins installed below. Runtime
# dependency scanning on Windows walks into OS/API-set DLLs and is both
# non-deterministic and liable to package components that must remain provided
# by Windows, the Vulkan loader installation, or the MSVC runtime installation.
set(_leisure_runtime_dependency_set_arguments)
if(NOT WIN32)
    list(APPEND _leisure_runtime_dependency_set_arguments
        RUNTIME_DEPENDENCY_SET leisure_runtime_dependencies)
endif()

install(
    TARGETS ${_leisure_install_targets}
    ${_leisure_runtime_dependency_set_arguments}
    RUNTIME DESTINATION "."
    LIBRARY DESTINATION "."
    BUNDLE DESTINATION ".")

install(
    IMPORTED_RUNTIME_ARTIFACTS
        slang::slang
        slang::slang-compiler
        slang::slang-glslang
        slang::slang-glsl-module
    ${_leisure_runtime_dependency_set_arguments}
    RUNTIME DESTINATION "."
    LIBRARY DESTINATION "."
    FRAMEWORK DESTINATION ".")

if(WIN32 AND TARGET slang::dxcompiler)
    install(
        IMPORTED_RUNTIME_ARTIFACTS slang::dxcompiler
        RUNTIME DESTINATION ".")
endif()

if(NOT WIN32)
    set(_leisure_runtime_dependency_directories
        "$<TARGET_FILE_DIR:slang::slang>")
    if("VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
        list(APPEND _leisure_runtime_dependency_directories
            "$<TARGET_FILE_DIR:Vulkan::Vulkan>")
    endif()

    set(_leisure_runtime_dependency_arguments
        DIRECTORIES
            ${_leisure_runtime_dependency_directories})

    if(APPLE)
        list(APPEND _leisure_runtime_dependency_arguments
            PRE_EXCLUDE_REGEXES
                "^@rpath/libslang.*"
                "^@rpath/libvulkan.*"
            POST_EXCLUDE_REGEXES
                "^/System/Library/.*"
                "^/usr/lib/.*")
    elseif(UNIX)
        list(APPEND _leisure_runtime_dependency_arguments
            POST_EXCLUDE_REGEXES
                "^/lib/.*"
                "^/lib64/.*"
                "^/usr/lib/.*"
                "^/usr/lib64/.*")
    endif()

    install(
        RUNTIME_DEPENDENCY_SET leisure_runtime_dependencies
        ${_leisure_runtime_dependency_arguments}
        RUNTIME DESTINATION "."
        LIBRARY DESTINATION "."
        FRAMEWORK DESTINATION ".")
endif()

install(
    DIRECTORY "${PROJECT_SOURCE_DIR}/engine/shaders/"
    DESTINATION "resources/engine/shaders"
    FILES_MATCHING
        PATTERN "*.leshader"
        PATTERN "*.slang"
        PATTERN "*.slangh"
        PATTERN "*.spv"
        PATTERN "*.dxil")

install(
    FILES "${PROJECT_SOURCE_DIR}/cmake/LeisureRuntimeAssets.cmake"
    DESTINATION "cmake")

# Install the already-staged application namespaces so source shaders and the
# SPIR-V/DXIL artifacts produced by leisure_example_assets remain together.
# Only namespaces owned by examples included in LEISURE_PACKAGE_TARGETS are
# part of the example package.
function(leisure_install_staged_game_assets asset_namespace)
    install(
        DIRECTORY
            "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/${asset_namespace}/"
        DESTINATION "resources/game/${asset_namespace}")
endfunction()

foreach(_leisure_game_asset_namespace IN ITEMS
        common
        custom_shader
        directional_shadow
        instancing
        post_processing
        pbr_refraction
        pbr_scattering
        transparency)
    leisure_install_staged_game_assets(${_leisure_game_asset_namespace})
endforeach()

install(
    FILES
        "${PROJECT_SOURCE_DIR}/examples/gltf_demo/DamagedHelmet.glb"
        "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
    DESTINATION "resources/game/gltf_demo")
install(
    FILES "${PROJECT_SOURCE_DIR}/examples/primitives/checkerboard.png"
    DESTINATION "resources/game/primitives")
install(
    FILES
        "${PROJECT_SOURCE_DIR}/examples/animation_demo/Fox.glb"
        "${PROJECT_SOURCE_DIR}/examples/animation_demo/ASSET_LICENSE.md"
    DESTINATION "resources/game/animation_demo")
install(
    FILES "${PROJECT_SOURCE_DIR}/examples/gltf_demo/environment.hdr"
    DESTINATION "resources/game/physics")
install(
    FILES
        "${PROJECT_SOURCE_DIR}/examples/audio/bgm.ogg"
        "${PROJECT_SOURCE_DIR}/examples/audio/sfx.wav"
        "${PROJECT_SOURCE_DIR}/examples/audio/ui.mp3"
    DESTINATION "resources/game/audio")
install(FILES "${PROJECT_SOURCE_DIR}/Readme.md" DESTINATION "." COMPONENT Documentation)

# Only the authored fixture is redistributable here. Never sweep a downloaded
# Bonsai asset from the staged runtime directory into the package.
install(DIRECTORY "${PROJECT_SOURCE_DIR}/examples/gaussian_splatting/assets/"
    DESTINATION "resources/game/gaussian_splatting")
install(FILES "${PROJECT_SOURCE_DIR}/examples/gaussian_splatting/README.md"
    DESTINATION "examples/gaussian_splatting" COMPONENT Documentation)
install(FILES
    "${PROJECT_SOURCE_DIR}/docs/3DGS_IMPLEMENTATION_ZH.md"
    "${PROJECT_SOURCE_DIR}/docs/3DGS_INTEGRATION_PLAN_ZH.md"
    "${PROJECT_SOURCE_DIR}/docs/EXAMPLES.md"
    "${PROJECT_SOURCE_DIR}/docs/FEATURES.md"
    "${PROJECT_SOURCE_DIR}/docs/GAME_INTEGRATION.md"
    "${PROJECT_SOURCE_DIR}/docs/NATIVE_BUILD.md"
    "${PROJECT_SOURCE_DIR}/docs/PLATFORM_EVENT_DIAGNOSTICS.md"
    "${PROJECT_SOURCE_DIR}/docs/PROJECT_LAYOUT.md"
    "${PROJECT_SOURCE_DIR}/docs/RENDERING_COORDINATE_CONVENTIONS.md"
    "${PROJECT_SOURCE_DIR}/docs/RENDERING_GUIDE.md"
    "${PROJECT_SOURCE_DIR}/docs/RUNTIME_SYSTEMS.md"
    "${PROJECT_SOURCE_DIR}/docs/SESSION_DISPLAY_SUSPENSION.md"
    "${PROJECT_SOURCE_DIR}/docs/UI_GUIDE.md"
    "${PROJECT_SOURCE_DIR}/docs/WEBGPU_BUILD.md"
    "${PROJECT_SOURCE_DIR}/docs/WEBGPU_RHI_INTEGRATION_PLAN_ZH.md"
    DESTINATION "docs" COMPONENT Documentation)
install(FILES "${PROJECT_SOURCE_DIR}/tools/fetch_gaussian_bonsai.py"
    DESTINATION "tools")

if(APPLE AND "VULKAN" IN_LIST LEISURE_RHI_BACKENDS)
    get_filename_component(_leisure_vulkan_library_dir
        "${Vulkan_LIBRARY}" DIRECTORY)
    find_file(LEISURE_MOLTENVK_DYLIB
        NAMES libMoltenVK.dylib
        HINTS "${_leisure_vulkan_library_dir}"
        NO_DEFAULT_PATH
        NO_CACHE)
    if(NOT LEISURE_MOLTENVK_DYLIB)
        message(FATAL_ERROR
            "MoltenVK is required when packaging the Vulkan backend on macOS.")
    endif()

    configure_file(
        "${CMAKE_CURRENT_LIST_DIR}/MoltenVK_icd.json.in"
        "${CMAKE_BINARY_DIR}/MoltenVK_icd.json"
        @ONLY)
    install(
        FILES
            "${LEISURE_MOLTENVK_DYLIB}"
            "${CMAKE_BINARY_DIR}/MoltenVK_icd.json"
        DESTINATION ".")
    file(REAL_PATH
        "${Vulkan_LIBRARY}" LEISURE_VULKAN_RUNTIME_LIBRARY)
    install(
        FILES "${LEISURE_VULKAN_RUNTIME_LIBRARY}"
        DESTINATION "."
        RENAME "libvulkan.1.dylib")
endif()

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "${PROJECT_NAME}")
set(CPACK_PACKAGE_VENDOR "Leisure Engine")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME
    "${PROJECT_NAME}-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)

include(CPack)
