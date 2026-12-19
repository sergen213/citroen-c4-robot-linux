cmake_minimum_required(VERSION 3.24)
project(CitroenC4RobotNative VERSION 0.1.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(C4_ENABLE_VULKAN "Build the independent Vulkan renderer" ON)
set(C4_VERSION "${PROJECT_VERSION}" CACHE STRING "Native game/runtime package version")
if(NOT C4_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(-[A-Za-z0-9.-]+)?$")
    message(FATAL_ERROR "C4_VERSION must be a semantic version without a leading v")
endif()

include(GNUInstallDirs)
set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH FALSE)
include(CTest)
find_package(PkgConfig REQUIRED)
find_package(SDL3 3.2.0 CONFIG QUIET)
if(TARGET SDL3::SDL3-static)
    set(C4_SDL_TARGET SDL3::SDL3-static)
else()
    pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3>=3.2.0)
    set(C4_SDL_TARGET PkgConfig::SDL3)
endif()
find_package(OpenGL REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

add_library(c4_warnings INTERFACE)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(c4_warnings INTERFACE -Wall -Wextra -Wpedantic)
    # Recovered source CPU math has explicit FLOAT rounding; never fuse its operations.
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-ffp-contract=off>")
endif()

add_library(c4_settings STATIC src/core/settings.cpp src/core/runtime_conf.cpp)
target_include_directories(c4_settings PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(c4_settings PRIVATE c4_warnings)

# --self-test embeds its earned two-lap route so installed builds can run it too.
set(C4_SELF_TEST_ROUTE "${PROJECT_SOURCE_DIR}/tests/data/race_two_lap.input")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${C4_SELF_TEST_ROUTE}")
file(READ "${C4_SELF_TEST_ROUTE}" C4_SELF_TEST_ROUTE_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," C4_SELF_TEST_ROUTE_BYTES "${C4_SELF_TEST_ROUTE_HEX}")
file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/generated/self_test_route.cpp" @ONLY CONTENT
"#include \"core/self_test_route.hpp\"
namespace c4 {
namespace {
constexpr unsigned char route[] = {@C4_SELF_TEST_ROUTE_BYTES@};
} // namespace
const std::span<const unsigned char> self_test_route{route};
} // namespace c4
")

add_executable(citroen-c4-robot
    src/main.cpp src/platform/runtime.cpp src/core/render_scene.cpp src/core/world_texture_pack.cpp
    src/core/game_session.cpp src/core/game_render_bridge.cpp src/core/frame_interpolation.cpp
    src/core/effect_interpolation.cpp src/core/headless.cpp src/core/asset_tools.cpp src/core/replay.cpp src/core/self_test.cpp
    src/core/validate_soak.cpp src/core/validate_physics.cpp src/core/validate_animation.cpp
    src/core/validate_renderer.cpp
    "${PROJECT_BINARY_DIR}/generated/self_test_route.cpp")
target_link_libraries(citroen-c4-robot PRIVATE c4_settings ${C4_SDL_TARGET} OpenGL::GL c4_warnings)
target_compile_definitions(citroen-c4-robot PRIVATE C4_VERSION="${C4_VERSION}")
install(TARGETS citroen-c4-robot RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(PROGRAMS tools/import_assets.py DESTINATION "${CMAKE_INSTALL_DATADIR}/citroen-c4-robot/tools")
install(FILES tools/original-assets.json DESTINATION "${CMAKE_INSTALL_DATADIR}/citroen-c4-robot/tools")
install(FILES README.md BUILDING.md CHANGELOG.md DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/citroen-c4-robot")
install(FILES
    docs/PROGRESS.md docs/REVERSE_ENGINEERING.md docs/ENGINE_ARCHITECTURE.md
    docs/GRAPHICS_ROADMAP.md docs/KNOWN_ISSUES.md docs/FUNCTION_MAP.md
    docs/file-formats.md docs/physics.md docs/animation.md docs/compatibility.md
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/citroen-c4-robot/docs")

# These directories supply independently owned native targets and test hooks.
add_subdirectory(src/assets)
add_subdirectory(src/audio)
add_subdirectory(src/physics)
add_subdirectory(src/rendering)
add_subdirectory(src/game)
if(C4_ENABLE_VULKAN)
    add_subdirectory(src/rendering/vulkan)
    target_link_libraries(citroen-c4-robot PRIVATE citroen_vulkan)
    target_compile_definitions(citroen-c4-robot PRIVATE C4_ENABLE_VULKAN=1)
else()
    target_compile_definitions(citroen-c4-robot PRIVATE C4_ENABLE_VULKAN=0)
endif()
add_subdirectory(launcher)
add_subdirectory(updater)
target_link_libraries(c4_settings PUBLIC native_quality)
target_link_libraries(citroen-c4-robot PRIVATE
    native_assets native_audio native_physics native_game c4_game_ui
    native_materials native_quality_gl)

if(BUILD_TESTING)
    add_executable(c4-settings-test src/core/settings_test.cpp)
    target_link_libraries(c4-settings-test PRIVATE c4_settings c4_warnings)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(c4-settings-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME runtime-settings COMMAND c4-settings-test)
    add_executable(c4-frame-interpolation-test src/core/frame_interpolation_test.cpp src/core/frame_interpolation.cpp)
    target_link_libraries(c4-frame-interpolation-test PRIVATE c4_settings native_assets native_materials c4_warnings)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(c4-frame-interpolation-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME frame-interpolation COMMAND c4-frame-interpolation-test)
    add_executable(c4-effect-interpolation-test src/core/effect_interpolation_test.cpp src/core/effect_interpolation.cpp)
    target_link_libraries(c4-effect-interpolation-test PRIVATE native_assets c4_warnings)
    target_include_directories(c4-effect-interpolation-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    add_test(NAME effect-interpolation COMMAND c4-effect-interpolation-test)
    add_test(NAME importer-safety
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s tests -p test_import_assets.py)
    set_tests_properties(importer-safety PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    add_executable(c4-replay-state-tool tests/replay_state_tool.cpp src/core/replay.cpp)
    target_link_libraries(c4-replay-state-tool PRIVATE c4_settings native_game c4_game_ui c4_warnings)
    # Gameplay validation needs the user's imported original assets.
    if(EXISTS "${C4_ORIGINAL_ASSET_ROOT}/kaynak_kap.rc4")
        add_test(NAME native-headless
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/test_headless.py"
                --runtime "$<TARGET_FILE:citroen-c4-robot>"
                --game-dir "${C4_ORIGINAL_ASSET_ROOT}"
                --input-script "${PROJECT_SOURCE_DIR}/tests/source_backend_compare.input")
        set_tests_properties(native-headless PROPERTIES TIMEOUT 120)
        add_test(NAME native-replay
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/test_replay.py"
                --runtime "$<TARGET_FILE:citroen-c4-robot>"
                --state-tool "$<TARGET_FILE:c4-replay-state-tool>"
                --game-dir "${C4_ORIGINAL_ASSET_ROOT}"
                --input-script "${PROJECT_SOURCE_DIR}/tests/source_backend_compare.input")
        set_tests_properties(native-replay PROPERTIES TIMEOUT 120)
        # The report is exclusively created; remove the previous run's first.
        add_test(NAME c4_self_test
            COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
                "SDL_VIDEODRIVER=c4-headless-must-not-open-video" "SDL_AUDIODRIVER=c4-headless-must-not-open-audio"
                "$<TARGET_FILE:citroen-c4-robot>" --game-dir "${C4_ORIGINAL_ASSET_ROOT}"
                --self-test "${PROJECT_BINARY_DIR}/self-test.json")
        set_tests_properties(c4_self_test PROPERTIES TIMEOUT 900 FIXTURES_REQUIRED c4_self_test_report)
        add_test(NAME c4_self_test_clean COMMAND "${CMAKE_COMMAND}" -E rm -f "${PROJECT_BINARY_DIR}/self-test.json")
        foreach(mode IN ITEMS physics animation)
            add_test(NAME c4_validate_${mode}
                COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
                    "SDL_VIDEODRIVER=c4-headless-must-not-open-video" "SDL_AUDIODRIVER=c4-headless-must-not-open-audio"
                    "$<TARGET_FILE:citroen-c4-robot>" --game-dir "${C4_ORIGINAL_ASSET_ROOT}" --validate-${mode})
        endforeach()
        set_tests_properties(c4_validate_physics PROPERTIES TIMEOUT 900)
        set_tests_properties(c4_validate_animation PROPERTIES TIMEOUT 300)
        set_tests_properties(c4_self_test_clean PROPERTIES FIXTURES_SETUP c4_self_test_report)
    endif()
    find_program(C4_XVFB_EXECUTABLE NAMES Xvfb)
    find_program(C4_XVFB_RUN_EXECUTABLE NAMES xvfb-run)
    if(C4_XVFB_EXECUTABLE AND C4_XVFB_RUN_EXECUTABLE)
        add_test(NAME native-x11-window
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/test_native_window.py"
                --runtime "$<TARGET_FILE:citroen-c4-robot>"
                --xvfb-run "${C4_XVFB_RUN_EXECUTABLE}")
        set_tests_properties(native-x11-window PROPERTIES TIMEOUT 45)
    endif()
    # Virtual uinput Xbox 360 pad end to end. The pad is a system-wide device that other
    # running games would also see, so these skip (77) unless C4_UINPUT_TESTS=1.
    if(EXISTS "${C4_ORIGINAL_ASSET_ROOT}/kaynak_kap.rc4")
        add_test(NAME native-gamepad-uinput
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/gamepad_uinput/pad_flow.py"
                --require-opt-in --runtime "$<TARGET_FILE:citroen-c4-robot>" --game-dir "${C4_ORIGINAL_ASSET_ROOT}")
        add_test(NAME native-window-modes-kwin
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/gamepad_uinput/window_modes.py"
                --require-opt-in --runtime "$<TARGET_FILE:citroen-c4-robot>" --game-dir "${C4_ORIGINAL_ASSET_ROOT}")
        set_tests_properties(native-gamepad-uinput native-window-modes-kwin PROPERTIES
            TIMEOUT 1200 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
    endif()
endif()
