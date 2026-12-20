add_library(leisure_gaussian_viewer STATIC gaussian_viewer.cpp)
target_link_libraries(leisure_gaussian_viewer PUBLIC leisure_engine)

add_executable(gaussian_splatting_synthetic synthetic.cpp)
target_link_libraries(gaussian_splatting_synthetic PRIVATE leisure_gaussian_viewer)

# Native builds can fetch the PLY after linking. Browser builds need the
# external model at link time and only include it when explicitly requested.
if(NOT EMSCRIPTEN OR LEISURE_WEB_BONSAI_FILE)
    add_executable(gaussian_splatting_bonsai bonsai.cpp)
    target_link_libraries(gaussian_splatting_bonsai PRIVATE leisure_gaussian_viewer)
    if(EMSCRIPTEN)
        leisure_web_preload(gaussian_splatting_bonsai "${LEISURE_WEB_BONSAI_FILE}"
            /resources/game/gaussian_splatting/bonsai.ply)
    endif()
else()
    message(STATUS "Web Bonsai example disabled. Set LEISURE_WEB_BONSAI_FILE to a local Bonsai PLY to enable it.")
endif()
