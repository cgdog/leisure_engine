add_executable(leisure_editor)

target_sources(leisure_editor
    PRIVATE
        src/main.cpp
        src/asset_database.cpp
        src/asset_reference.cpp
        src/editor_app.cpp
        src/editor_bounds.cpp
        src/editor_camera_visualization.cpp
        src/editor_command.cpp
        src/editor_document.cpp
        src/editor_gizmo.cpp
        src/editor_light_visualization.cpp
        src/editor_project.cpp
        src/editor_transform.cpp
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

    add_executable(leisure_editor_asset_reference_tests)
    target_sources(leisure_editor_asset_reference_tests
        PRIVATE
            src/asset_reference.cpp
            src/editor_document.cpp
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
