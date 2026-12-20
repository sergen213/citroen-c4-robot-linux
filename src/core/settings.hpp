#pragma once

#include "rendering/quality/GraphicSettings.hpp"
#include "assets/SourceProfile.hpp"
#include "core/runtime_conf.hpp"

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
// Race HUD placement on wide screens: Centered keeps the authentic 4:3 pillarbox,
// Edges moves the side panels to the screen edges; Auto is Centered for Original only.
enum class HudLayout : std::uint8_t { Auto, Centered, Edges };
// Enhanced UI and world texture pack use; Auto is off for the Original preset and on otherwise.
enum class PackMode : std::uint8_t { Auto, Off, On };
// Rebindable original keyboard controls, in source key order (key_cuu..key_c).
enum class InputAction : std::uint8_t { Accelerate, Brake, Left, Right, Transform, Jump, Handbrake, Camera };
inline constexpr std::size_t input_action_count = 8;
// USB HID keyboard usage IDs (identical to SDL_Scancode values).
using KeyBindings = std::array<std::uint16_t, input_action_count>;
// Recovered original keys: arrows drive, D car/robot, S jump, Space brake, C camera.
inline constexpr KeyBindings original_key_bindings{82, 81, 80, 79, 7, 22, 44, 6};
// Optional WASD layout: W/A/S/D drive, E car/robot, Q jump; arrows always keep working.
inline constexpr KeyBindings wasd_key_bindings{26, 22, 4, 7, 8, 20, 44, 6};
// Schema 3 adds ui_pack_mode.
inline constexpr int settings_version = 3;

struct Settings {
    std::filesystem::path game_dir;
    std::string renderer = "opengl";
    std::uint32_t rt_effects = 0;
    rendering::quality::GraphicSettings graphics;
    assets::SourceProfile source_profile = assets::original_source_profile;
    bool source_cgm_explicit = false;
    bool source_stq_explicit = false;
    bool source_atq_explicit = false;
    bool source_mtq_explicit = false;
    int width = 1280;
    int height = 720;
    bool fullscreen = false;
    FullscreenMode fullscreen_mode = FullscreenMode::Borderless;
    int refresh_rate = 0; // Exclusive fullscreen Hz; 0 selects the display's desktop rate.
    bool vsync = true;
    int frame_limit = 60;
    FrameInterpolation frame_interpolation = FrameInterpolation::Auto;
    HudLayout hud_layout = HudLayout::Auto;
    std::string language = "en"; // Native settings panel text: en or tr.
    int music_volume = 100, effects_volume = 100; // Native mixer groups below original master_vol.
    KeyBindings key_bindings = original_key_bindings;
    bool gamepad = true;
    int gamepad_deadzone = 25; // Percent of analog stick/trigger travel ignored.
    bool vibration = false;
    // Enhanced pack directories (manifest.json); empty selects the pack bundled with the release, if any.
    std::filesystem::path ui_pack;
    PackMode ui_pack_mode = PackMode::Auto;
    std::filesystem::path world_texture_pack;
    PackMode world_texture_pack_enabled = PackMode::Auto;
    // Fields of a newer runtime.conf schema (future_version > settings_version): ignored, kept as their
    // verbatim lines and written back unchanged, with the newer version number, by save_settings.
    int future_version = 0;
    std::string future_fields;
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

// Enhanced/Ultra infer the authored high texture tiers ATQ2/MTQ2, CGM3 and STQ2 (Ultra STQ3)
// for selectors not set explicitly; Original/Custom keep the saved values (0 by default).
// MTQ2 is the original's own high tier: it also doubles the particle budget (C4.wdl:304-305).
assets::SourceProfile effective_source_profile(const Settings& settings);
// Explicit flag of a preset-inferred source selector (ATQ, MTQ, STQ, CGM); null for the others.
bool* source_selector_explicit(Settings& settings, std::uint8_t assets::SourceProfile::* member) noexcept;
bool source_selector_is_explicit(const Settings& settings, std::uint8_t assets::SourceProfile::* member) noexcept;
bool source_profile_requires_restart(const Settings& active, const Settings& requested,
                                     const assets::SourceProfile& loaded);
// Resolved frame interpolation: Auto is off for the Original preset and on otherwise.
bool frame_interpolation_enabled(const Settings& settings) noexcept;
// Resolved HUD layout: Auto anchors to the screen edges except in the Original preset.
bool hud_edges_enabled(const Settings& settings) noexcept;
std::string_view hud_layout_name(HudLayout layout) noexcept;
// Fields the native settings panel applies immediately (no renderer rebuild).
void copy_live_settings(Settings& to, const Settings& from);
// Display fields guarded by the keep-or-revert confirmation.
void copy_display_settings(Settings& to, const Settings& from);
bool display_settings_differ(const Settings& a, const Settings& b) noexcept;
// Empty when every binding is a distinct, non-reserved keyboard key; otherwise the reason.
std::string_view key_bindings_error(const KeyBindings& bindings) noexcept;
// Resolved pack mode: Auto is off for the Original preset and on otherwise.
bool pack_enabled(PackMode mode, const Settings& settings) noexcept;
// Canonical path of the running executable (/proc/self/exe); empty when unavailable.
std::filesystem::path current_executable();
// Pack of KIND ("ui" or "world") shipped with the release that EXECUTABLE belongs to:
// PREFIX/share/citroen-c4-robot/enhanced/KIND beside PREFIX/bin (AppImage, installed prefix), else
// ROOT/enhanced/V/KIND for an updater-managed ROOT/versions/V/bin. Requires KIND/manifest.json.
std::optional<std::filesystem::path> bundled_pack_directory(const std::filesystem::path& executable,
                                                            std::string_view kind);
// UI pack directory selected for the next launch: C4_UI_PACK overrides runtime.conf; otherwise
// ui_pack_mode gates ui_pack, or the bundled pack when ui_pack is empty.
std::optional<std::filesystem::path> selected_ui_pack(const Settings& settings);
// World texture pack for the next scene load: world_texture_pack_enabled gates C4_WORLD_TEXTURE_PACK,
// then the runtime.conf directory, then the bundled pack.
std::optional<std::filesystem::path> selected_world_texture_pack(const Settings& settings);
Arguments parse_arguments(int argc, char** argv);
Settings load_settings(const std::filesystem::path& path);
void save_settings(const std::filesystem::path& path, const Settings& settings);
std::string_view help_text();
// True for asset tools that take a PATH value (inspect-asset, dump-skeleton, dump-animations).
bool asset_tool_takes_path(std::string_view tool);

} // namespace c4
