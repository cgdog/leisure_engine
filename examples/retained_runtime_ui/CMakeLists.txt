set(example_name retained_runtime_ui)
add_executable(${example_name} retained_runtime_ui.cpp)
target_link_libraries(${example_name} PRIVATE leisure_engine)
leisure_copy_runtime_assets(
    ${example_name}
    ASSET_DIRECTORIES
        "${PROJECT_SOURCE_DIR}/examples/primitives")

if(LEISURE_BUILD_TESTS)
    add_test(
        NAME leisure_retained_runtime_ui_screenshot_validator_self_test
        COMMAND
            ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_SOURCE_DIR}/validate_screenshot.py"
            --self-test
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
    set_tests_properties(
        leisure_retained_runtime_ui_screenshot_validator_self_test
        PROPERTIES
            LABELS "example_smoke_no_window;retained_runtime_ui"
    )

    if(LEISURE_ENABLE_DISPLAY_SMOKE_TESTS)
        add_test(
            NAME leisure_retained_runtime_ui_display_screenshot
            COMMAND
                ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/validate_screenshot.py"
                --run-example
                $<TARGET_FILE:${example_name}>
                --artifact-dir
                "${CMAKE_BINARY_DIR}/test_artifacts/retained_runtime_ui_display"
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        )
        set_tests_properties(
            leisure_retained_runtime_ui_display_screenshot
            PROPERTIES
                LABELS "example_smoke_display;retained_runtime_ui"
        )
    endif()
endif()
