include_guard(GLOBAL)

# One mapping from the repository to game:// paths for every backend.
# Native applications share a resources directory. Each standalone Web page
# preloads only the files consumed by the targets passed after the paths.
function(leisure_example_asset source_path game_path)
    set(source "${PROJECT_SOURCE_DIR}/examples/${source_path}")
    if(EMSCRIPTEN)
        foreach(target IN LISTS ARGN)
            leisure_web_preload(${target} "${source}" "/resources/game/${game_path}")
        endforeach()
    else()
        set(output "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/${game_path}")
        get_filename_component(directory "${output}" DIRECTORY)
        add_custom_command(TARGET leisure_example_assets POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${directory}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${source}" "${output}"
            VERBATIM)
    endif()
endfunction()

function(leisure_attach_examples_in directory)
    get_directory_property(targets DIRECTORY "${directory}" BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(kind "${target}" TYPE)
        if(NOT kind STREQUAL "EXECUTABLE")
            continue()
        endif()
        if(EMSCRIPTEN)
            set_property(DIRECTORY APPEND PROPERTY LEISURE_WEB_EXAMPLE_TARGETS "${target}")
            leisure_web_page(${target})
            if(NOT target STREQUAL "events")
                leisure_web_mount_shaders(${target} engine)
                leisure_web_mount_shaders(${target} common)
                get_filename_component(sample "${directory}" NAME)
                leisure_web_mount_shaders(${target} "${sample}")
            endif()
        else()
            add_dependencies(${target} leisure_example_assets)
        endif()
    endforeach()
    get_directory_property(children DIRECTORY "${directory}" SUBDIRECTORIES)
    foreach(child IN LISTS children)
        leisure_attach_examples_in("${child}")
    endforeach()
endfunction()

function(leisure_prepare_example_assets)
    # The native shader staging step replaces the owning directory. Run it
    # before adding files shared across samples (e.g. the PBR environment).
    file(GLOB roots CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/examples/*/assets/shaders")
    foreach(root IN LISTS roots)
        file(RELATIVE_PATH relative "${PROJECT_SOURCE_DIR}/examples" "${root}")
        string(REPLACE "/assets/shaders" "" name "${relative}")
        if(EMSCRIPTEN)
            leisure_web_shader_root("${name}" "${root}" "/resources/game/${name}/shaders")
        else()
            leisure_attach_runtime_asset_root(leisure_example_assets
                SOURCE_ROOT "${PROJECT_SOURCE_DIR}/examples/${name}/assets"
                DESTINATION "${LEISURE_RUNTIME_OUTPUT_DIRECTORY}/resources/game/${name}"
                TARGET_NAME "leisure_example_${name}")
        endif()
    endforeach()
    leisure_attach_examples_in("${PROJECT_SOURCE_DIR}/examples")

    leisure_example_asset(primitives/checkerboard.png primitives/checkerboard.png
        primitives animation_demo retained_runtime_ui)
    foreach(file IN ITEMS DamagedHelmet.glb environment.hdr quarry_01_1k.exr ENVIRONMENT_ASSET_LICENSE.md)
        leisure_example_asset(gltf_demo/${file} gltf_demo/${file} gltf_demo)
    endforeach()
    leisure_example_asset(gltf_demo/environment.hdr physics/environment.hdr
        physics_falling physics_character terrain)
    foreach(target IN ITEMS pbr_refraction pbr_scattering)
        leisure_example_asset(gltf_demo/environment.hdr ${target}/environment.hdr ${target})
    endforeach()
    foreach(file IN ITEMS bgm.ogg sfx.wav ui.mp3)
        leisure_example_asset(audio/${file} audio/${file} audio_demo)
    endforeach()
    file(GLOB_RECURSE models CONFIGURE_DEPENDS
        RELATIVE "${PROJECT_SOURCE_DIR}/examples/model_loading"
        "examples/model_loading/*.fbx" "examples/model_loading/*.glb" "examples/model_loading/*.png")
    foreach(file IN ITEMS ${models} ASSET_LICENSE.md)
        leisure_example_asset(model_loading/${file} ${file} model_loading)
    endforeach()
    foreach(file IN ITEMS Fox.glb ASSET_LICENSE.md)
        leisure_example_asset(animation_demo/${file} animation_demo/${file} animation_demo)
    endforeach()
    leisure_example_asset(compressed_textures/assets/FlightHelmet_baseColor_basis.ktx2
        compressed_textures/FlightHelmet_baseColor_basis.ktx2 compressed_texture_quad)
    leisure_example_asset(compressed_textures/assets/cubemap_yokohama_basis_rd.ktx2
        compressed_textures/cubemap_yokohama_basis_rd.ktx2 compressed_skybox)
    leisure_example_asset(compressed_textures/ASSET_LICENSE.md
        compressed_textures/ASSET_LICENSE.md compressed_texture_quad compressed_skybox)
    leisure_example_asset(gaussian_splatting/assets/two_gaussians.ply
        gaussian_splatting/two_gaussians.ply gaussian_splatting_synthetic)
endfunction()
