add_executable(leisure_editor)

target_sources(leisure_editor
    PRIVATE
        src/main.cpp
        src/asset_database.cpp
        src/asset_diagnostics.cpp
        src/asset_import_settings.cpp
        src/asset_manifest.cpp
        src/asset_preview.cpp
        src/asset_reference.cpp
        src/editor_app.cpp
        src/editor_bounds.cpp
        src/editor_camera_visualization.cpp
        src/editor_command.cpp
        src/editor_document.cpp
        src/editor_gizmo.cpp
        src/editor_light_visualization.cpp
        src/editor_log.cpp
        src/editor_material_asset.cpp
        src/editor_play_session.cpp
        src/editor_project.cpp
        src/editor_runtime_inspection.cpp
        src/editor_status.cpp
        src/editor_transform.cpp
        src/editor_viewport_drop.cpp
        src/project_action_guard.cpp
        src/scene_runtime_bridge.cpp
        src/scene_serializer.cpp
)

target_include_directories(leisure_editor
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(leisure_editor
    PRIVATE
        leisure_engine
)

leisure_copy_runtime_assets(leisure_editor)

if(LEISURE_BUILD_TESTS)
    add_executable(leisure_editor_serialization_tests)
    target_sources(leisure_editor_serialization_tests
        PRIVATE
            src/editor_document.cpp
            src/editor_project.cpp
            src/scene_serializer.cpp
            tests/editor_serialization_tests.cpp
    )
    target_include_directories(leisure_editor_serialization_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_serialization_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_serialization_tests
        COMMAND leisure_editor_serialization_tests
    )

    add_executable(leisure_editor_project_action_tests)
    target_sources(leisure_editor_project_action_tests
        PRIVATE
            src/project_action_guard.cpp
            tests/project_action_guard_tests.cpp
    )
    target_include_directories(leisure_editor_project_action_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_project_action_tests
        PRIVATE
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_project_action_tests
        COMMAND leisure_editor_project_action_tests
    )

    add_executable(leisure_editor_document_tests)
    target_sources(leisure_editor_document_tests
        PRIVATE
            src/editor_command.cpp
            src/editor_document.cpp
            tests/editor_document_tests.cpp
    )
    target_include_directories(leisure_editor_document_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_document_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_document_tests
        COMMAND leisure_editor_document_tests
    )

    add_executable(leisure_editor_play_session_tests)
    target_sources(leisure_editor_play_session_tests
        PRIVATE
            src/editor_document.cpp
            src/editor_play_session.cpp
            src/editor_status.cpp
            tests/editor_play_session_tests.cpp
    )
    target_include_directories(leisure_editor_play_session_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_play_session_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_play_session_tests
        COMMAND leisure_editor_play_session_tests
    )

    add_executable(leisure_editor_runtime_inspection_tests)
    target_sources(leisure_editor_runtime_inspection_tests
        PRIVATE
            src/editor_runtime_inspection.cpp
            tests/editor_runtime_inspection_tests.cpp
    )
    target_include_directories(leisure_editor_runtime_inspection_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_runtime_inspection_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_runtime_inspection_tests
        COMMAND leisure_editor_runtime_inspection_tests
    )

    add_executable(leisure_editor_log_tests)
    target_sources(leisure_editor_log_tests
        PRIVATE
            src/editor_log.cpp
            tests/editor_log_tests.cpp
    )
    target_include_directories(leisure_editor_log_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_log_tests
        PRIVATE
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_log_tests
        COMMAND leisure_editor_log_tests
    )

    add_executable(leisure_editor_scene_runtime_bridge_tests)
    target_sources(leisure_editor_scene_runtime_bridge_tests
        PRIVATE
            src/asset_diagnostics.cpp
            src/asset_preview.cpp
            src/editor_document.cpp
            src/editor_project.cpp
            src/scene_runtime_bridge.cpp
            tests/scene_runtime_bridge_tests.cpp
    )
    target_include_directories(leisure_editor_scene_runtime_bridge_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_scene_runtime_bridge_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_scene_runtime_bridge_tests
        COMMAND leisure_editor_scene_runtime_bridge_tests
    )

    add_executable(leisure_scene_node_hierarchy_tests)
    target_sources(leisure_scene_node_hierarchy_tests
        PRIVATE
            tests/scene_node_hierarchy_tests.cpp
    )
    target_link_libraries(leisure_scene_node_hierarchy_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_scene_node_hierarchy_tests
        COMMAND leisure_scene_node_hierarchy_tests
    )

    add_executable(leisure_editor_asset_database_tests)
    target_sources(leisure_editor_asset_database_tests
        PRIVATE
            src/asset_database.cpp
            tests/asset_database_tests.cpp
    )
    target_include_directories(leisure_editor_asset_database_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_asset_database_tests
        PRIVATE
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_asset_database_tests
        COMMAND leisure_editor_asset_database_tests
    )

    add_executable(leisure_editor_asset_manifest_tests)
    target_sources(leisure_editor_asset_manifest_tests
        PRIVATE
            src/asset_manifest.cpp
            tests/asset_manifest_tests.cpp
    )
    target_include_directories(leisure_editor_asset_manifest_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_asset_manifest_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_asset_manifest_tests
        COMMAND leisure_editor_asset_manifest_tests
    )

    add_executable(leisure_editor_asset_import_settings_tests)
    target_sources(leisure_editor_asset_import_settings_tests
        PRIVATE
            src/asset_import_settings.cpp
            tests/asset_import_settings_tests.cpp
    )
    target_include_directories(leisure_editor_asset_import_settings_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_asset_import_settings_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_asset_import_settings_tests
        COMMAND leisure_editor_asset_import_settings_tests
    )

    add_executable(leisure_editor_material_asset_tests)
    target_sources(leisure_editor_material_asset_tests
        PRIVATE
            src/editor_document.cpp
            src/editor_material_asset.cpp
            src/editor_project.cpp
            tests/editor_material_asset_tests.cpp
    )
    target_include_directories(leisure_editor_material_asset_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_material_asset_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_material_asset_tests
        COMMAND leisure_editor_material_asset_tests
    )

    add_executable(leisure_editor_asset_reference_tests)
    target_sources(leisure_editor_asset_reference_tests
        PRIVATE
            src/asset_database.cpp
            src/asset_reference.cpp
            src/editor_document.cpp
            src/editor_material_asset.cpp
            src/editor_project.cpp
            tests/asset_reference_tests.cpp
    )
    target_include_directories(leisure_editor_asset_reference_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_asset_reference_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_asset_reference_tests
        COMMAND leisure_editor_asset_reference_tests
    )

    add_executable(leisure_editor_viewport_drop_tests)
    target_sources(leisure_editor_viewport_drop_tests
        PRIVATE
            src/editor_viewport_drop.cpp
            tests/editor_viewport_drop_tests.cpp
    )
    target_include_directories(leisure_editor_viewport_drop_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_viewport_drop_tests
        PRIVATE
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_viewport_drop_tests
        COMMAND leisure_editor_viewport_drop_tests
    )

    add_executable(leisure_editor_asset_preview_tests)
    target_sources(leisure_editor_asset_preview_tests
        PRIVATE
            src/asset_preview.cpp
            tests/asset_preview_tests.cpp
    )
    target_include_directories(leisure_editor_asset_preview_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_SOURCE_DIR}/engine/include
    )
    target_link_libraries(leisure_editor_asset_preview_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_asset_preview_tests
        COMMAND leisure_editor_asset_preview_tests
    )

    add_executable(leisure_editor_asset_diagnostics_tests)
    target_sources(leisure_editor_asset_diagnostics_tests
        PRIVATE
            src/asset_diagnostics.cpp
            src/asset_preview.cpp
            src/editor_project.cpp
            tests/asset_diagnostics_tests.cpp
    )
    target_include_directories(leisure_editor_asset_diagnostics_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_SOURCE_DIR}/engine/include
    )
    target_link_libraries(leisure_editor_asset_diagnostics_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_asset_diagnostics_tests
        COMMAND leisure_editor_asset_diagnostics_tests
    )

    add_executable(leisure_editor_transform_tests)
    target_sources(leisure_editor_transform_tests
        PRIVATE
            src/editor_document.cpp
            src/editor_transform.cpp
            tests/editor_transform_tests.cpp
    )
    target_include_directories(leisure_editor_transform_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_transform_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_transform_tests
        COMMAND leisure_editor_transform_tests
    )

    add_executable(leisure_editor_bounds_tests)
    target_sources(leisure_editor_bounds_tests
        PRIVATE
            src/editor_bounds.cpp
            tests/editor_bounds_tests.cpp
    )
    target_include_directories(leisure_editor_bounds_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_bounds_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_bounds_tests
        COMMAND leisure_editor_bounds_tests
    )

    add_executable(leisure_editor_gizmo_tests)
    target_sources(leisure_editor_gizmo_tests
        PRIVATE
            src/editor_document.cpp
            src/editor_gizmo.cpp
            src/editor_transform.cpp
            tests/editor_gizmo_tests.cpp
    )
    target_include_directories(leisure_editor_gizmo_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_gizmo_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_gizmo_tests
        COMMAND leisure_editor_gizmo_tests
    )

    add_executable(leisure_editor_camera_visualization_tests)
    target_sources(leisure_editor_camera_visualization_tests
        PRIVATE
            src/editor_camera_visualization.cpp
            tests/editor_camera_visualization_tests.cpp
    )
    target_include_directories(leisure_editor_camera_visualization_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_camera_visualization_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_camera_visualization_tests
        COMMAND leisure_editor_camera_visualization_tests
    )

    add_executable(leisure_editor_light_visualization_tests)
    target_sources(leisure_editor_light_visualization_tests
        PRIVATE
            src/editor_light_visualization.cpp
            tests/editor_light_visualization_tests.cpp
    )
    target_include_directories(leisure_editor_light_visualization_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(leisure_editor_light_visualization_tests
        PRIVATE
            leisure_engine
            GTest::gtest_main
    )
    add_test(
        NAME leisure_editor_light_visualization_tests
        COMMAND leisure_editor_light_visualization_tests
    )
endif()
