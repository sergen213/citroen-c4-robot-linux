add_library(native_assets STATIC Resources.cpp Images.cpp GpuImage.cpp GpuImageRuntime.cpp GpuImageBc.cpp Meshes.cpp Animation.cpp LegacyModels.cpp World.cpp)
target_include_directories(native_assets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Decodes the restored Enhanced pack images (PNG); libpng ships in the release runtime already.
find_package(PNG REQUIRED)
target_link_libraries(native_assets PRIVATE PNG::PNG)
target_compile_features(native_assets PUBLIC cxx_std_20)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(native_assets PRIVATE -ffp-contract=off)
endif()

add_executable(asset_inspector ../../tools/asset-inspector/main.cpp)
target_link_libraries(asset_inspector PRIVATE native_assets)

add_executable(world_inspector ../../tools/world-inspector/main.cpp)
target_link_libraries(world_inspector PRIVATE native_assets)

# --validate-assets reads the installed share/citroen-c4-robot/tools manifest next to
# the executable; build-tree runs fall back to this source-tree copy.
target_compile_definitions(citroen-c4-robot PRIVATE
    C4_SOURCE_ASSET_MANIFEST="${PROJECT_SOURCE_DIR}/tools/original-assets.json")

if(BUILD_TESTING)
    add_executable(native_assets_test ../../tests/test_assets.cpp)
    target_link_libraries(native_assets_test PRIVATE native_assets PNG::PNG)
    add_test(NAME native_assets_behavior COMMAND native_assets_test)
    add_executable(native_animation_test ../../tests/test_animation.cpp ../core/render_scene.cpp
        ../core/world_texture_pack.cpp)
    target_link_libraries(native_animation_test PRIVATE native_assets native_materials c4_game_ui c4_settings)
    add_test(NAME native_animation_behavior COMMAND native_animation_test)
    add_executable(native_world_test ../../tests/test_world.cpp)
    target_link_libraries(native_world_test PRIVATE native_assets)
    add_test(NAME native_world_parser COMMAND native_world_test)
    # Same cache entry as src/game; defined here too because this directory is configured first.
    set(C4_ORIGINAL_ASSET_ROOT "${PROJECT_SOURCE_DIR}/work/original/app" CACHE PATH
        "Read-only imported original resources for native source behavior checks")
    add_test(NAME native_asset_tools
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/test_asset_tools.py"
            --runtime "$<TARGET_FILE:citroen-c4-robot>" --assets "${C4_ORIGINAL_ASSET_ROOT}")
    set_tests_properties(native_asset_tools PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()
