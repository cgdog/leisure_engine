add_executable(model_loading model_loading.cpp)
target_link_libraries(model_loading PRIVATE leisure_engine)

include(${CMAKE_SOURCE_DIR}/cmake/LeisureRuntimeAssets.cmake)
leisure_copy_runtime_assets(model_loading
    ASSET_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
