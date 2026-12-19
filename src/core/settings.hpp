#pragma once

#include "rendering/quality/GraphicSettings.hpp"
#include "assets/SourceProfile.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace c4 {

// Fullscreen presentation: desktop-sized borderless window or an exclusive display mode.
enum class FullscreenMode : std::uint8_t { Borderless, Exclusive };

// Presentation-only blending between 32 Hz source ticks; Auto is off for the Original preset.
enum class FrameInterpolation : std::uint8_t { Auto, Off, On };
// Rebindable original keyboard controls, in source key order (key_cuu..key_c).
enum class InputAction : std::uint8_t { Accelerate, Brake, Left, Right, Transform, Jump, Handbrake, Camera };
inline constexpr std::size_t input_action_count = 8;
// USB HID keyboard usage IDs (identical to SDL_Scancode values).
using KeyBindings = std::array<std::uint16_t, input_action_count>;
// Recovered original keys: arrows drive, D car/robot, S jump, Space brake, C camera.
inline constexpr KeyBindings original_key_bindings{82, 81, 80, 79, 7, 22, 44, 6};
// Optional WASD layout: W/A/S/D drive, E car/robot, Q jump; arrows always keep working.
inline constexpr KeyBindings wasd_key_bindings{26, 22, 4, 7, 8, 20, 44, 6};
inline constexpr int settings_version = 2;

struct Settings {
    std::filesystem::path game_dir;
    std::string renderer = "opengl";
    std::uint32_t rt_effects = 0;
    rendering::quality::GraphicSettings graphics;
    assets::SourceProfile source_profile = assets::original_source_profile;
    bool source_cgm_explicit = false;
    bool source_stq_explicit = false;
    int width = 1280;
    int height = 720;
    bool fullscreen = false;
    FullscreenMode fullscreen_mode = FullscreenMode::Borderless;
    int refresh_rate = 0; // Exclusive fullscreen Hz; 0 selects the display's desktop rate.
    bool vsync = true;
    int frame_limit = 60;
    FrameInterpolation frame_interpolation = FrameInterpolation::Auto;
    std::string language = "en"; // Native settings panel text: en or tr.
    int music_volume = 100, effects_volume = 100; // Native mixer groups below original master_vol.
    KeyBindings key_bindings = original_key_bindings;
    bool gamepad = true;
    int gamepad_deadzone = 25; // Percent of analog stick/trigger travel ignored.
    bool vibration = false;
    std::filesystem::path ui_pack; // Enhanced UI pack directory (manifest.json); empty is off.
    bool ui_pack_enabled = true;
    std::uint64_t frames = 0;
    std::uint64_t source_frames = 0;
    std::filesystem::path capture;
    std::filesystem::path mesh;
    std::filesystem::path texture;
    std::filesystem::path world;
    std::filesystem::path audio;
    std::filesystem::path inspect_audio;
    double audio_seconds = 1.0;
    std::filesystem::path diagnostics_json;
    std::string animation;
    float percentage = 0.0f;
    bool percentage_supplied = false;
    bool audio_loop = false;
    bool inspection_requested = false;
    bool graphics_capabilities = false;
    std::filesystem::path input_script;
    bool diagnostics = false;
    // Developer validation modes below are never persisted to runtime.conf.
    bool headless = false;                  // native gameplay without window/GPU/audio device
    std::filesystem::path self_test;        // JSON report path; implies headless
    std::filesystem::path soak;             // JSON report path of the restart soak; implies headless
    int soak_restarts = 50;                 // --soak race restarts (Pause -> Restart)
    int soak_menu_cycles = 20;              // --soak Pause -> Menu -> Play round trips
    std::string validation;                 // validate-physics/-animation/-renderer or benchmark
    std::filesystem::path record;           // live source-frame input, InputScenario text
    std::filesystem::path replay;           // recorded InputScenario to replay and verify
    std::string asset_tool;                 // list-assets, validate-assets, inspect-asset, dump-*
    std::filesystem::path asset_tool_path;  // file or archive::member for path-taking asset tools
};

struct Arguments {
    Settings settings;
    bool help = false;
};

assets::SourceProfile effective_source_profile(const Settings& settings);
bool source_profile_requires_restart(const Settings& active, const Settings& requested,
                                     const assets::SourceProfile& loaded);
// Resolved frame interpolation: Auto is off for the Original preset and on otherwise.
bool frame_interpolation_enabled(const Settings& settings) noexcept;
// Fields the native settings panel applies immediately (no renderer rebuild).
void copy_live_settings(Settings& to, const Settings& from);
// Display fields guarded by the keep-or-revert confirmation.
void copy_display_settings(Settings& to, const Settings& from);
bool display_settings_differ(const Settings& a, const Settings& b) noexcept;
// Empty when every binding is a distinct, non-reserved keyboard key; otherwise the reason.
std::string_view key_bindings_error(const KeyBindings& bindings) noexcept;
// UI pack directory selected for the next launch: C4_UI_PACK overrides runtime.conf.
std::optional<std::filesystem::path> selected_ui_pack(const Settings& settings);
Arguments parse_arguments(int argc, char** argv);
std::filesystem::path config_path();
Settings load_settings(const std::filesystem::path& path);
void save_settings(const std::filesystem::path& path, const Settings& settings);
std::string_view help_text();
// True for asset tools that take a PATH value (inspect-asset, dump-skeleton, dump-animations).
bool asset_tool_takes_path(std::string_view tool);

} // namespace c4
