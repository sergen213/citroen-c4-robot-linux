#include "settings.hpp"

#undef NDEBUG
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

namespace quality = c4::rendering::quality;
using c4::assets::SourceProfile;

struct SourceControl {
    const char* option;
    const char* key;
    unsigned maximum;
    std::uint8_t SourceProfile::* member;
};

constexpr SourceControl source_controls[] = {
    {"--source-atq", "source_atq", 2, &SourceProfile::atq},
    {"--source-mtq", "source_mtq", 2, &SourceProfile::mtq},
    {"--source-stq", "source_stq", 3, &SourceProfile::stq},
    {"--source-cgm", "source_cgm", 3, &SourceProfile::cgm},
    {"--source-shq", "source_shq", 2, &SourceProfile::shq},
    {"--source-ano", "source_ano", 1, &SourceProfile::ano},
    {"--source-bloom", "source_bloom", 1, &SourceProfile::bloom},
};

void assert_no_graphics_overrides(const quality::GraphicSettings& graphics) {
    assert(!graphics.samples && !graphics.post_aa && !graphics.ssao && !graphics.shadows);
    assert(!graphics.pbr && !graphics.internal_hdr && !graphics.bloom);
    assert(!graphics.exposure_ev && !graphics.tone_mapping);
    assert(!graphics.texture_filtering);
    assert(!graphics.denoising);
    assert(!graphics.backend_override);
    assert(graphics.material_overrides.empty());
}

void assert_same_graphics(const quality::GraphicSettings& actual,
                          const quality::GraphicSettings& expected) {
    assert(actual.preset == expected.preset && actual.samples == expected.samples);
    assert(actual.post_aa == expected.post_aa && actual.ssao == expected.ssao);
    assert(actual.shadows == expected.shadows && actual.pbr == expected.pbr);
    assert(actual.internal_hdr == expected.internal_hdr && actual.bloom == expected.bloom);
    assert(actual.exposure_ev == expected.exposure_ev && actual.tone_mapping == expected.tone_mapping);
    assert(actual.backend_override == expected.backend_override);
    assert(actual.texture_filtering == expected.texture_filtering);
    assert(actual.denoising == expected.denoising);
    assert(actual.material_overrides.size() == expected.material_overrides.size());
    for (std::size_t i = 0; i < actual.material_overrides.size(); ++i) {
        const auto& a = actual.material_overrides[i];
        const auto& e = expected.material_overrides[i];
        assert(a.material_name == e.material_name);
        assert(a.metallic == e.metallic && a.roughness == e.roughness && a.reflectivity == e.reflectivity);
    }
}

struct Environment {
    const char* key;
    std::string previous;
    bool existed;

    Environment(const char* name, const char* value) : key(name) {
        const char* old = std::getenv(key);
        existed = old != nullptr;
        if (old) previous = old;
        if (::setenv(key, value, 1) != 0) throw std::runtime_error("setenv failed");
    }
    ~Environment() {
        if (existed) ::setenv(key, previous.c_str(), 1);
        else ::unsetenv(key);
    }
};

struct Directory {
    std::filesystem::path path;
    Directory() {
        char pattern[] = "/tmp/c4-settings-test-XXXXXX";
        const char* created = ::mkdtemp(pattern);
        if (!created) throw std::runtime_error("mkdtemp failed");
        path = created;
    }
    ~Directory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

c4::Arguments parse(std::initializer_list<const char*> options) {
    std::vector<char*> argv{const_cast<char*>("c4-runtime")};
    for (const char* option : options) argv.push_back(const_cast<char*>(option));
    return c4::parse_arguments(static_cast<int>(argv.size()), argv.data());
}

template<class F> void rejects(F operation) {
    bool rejected = false;
    try { operation(); }
    catch (const std::exception&) { rejected = true; }
    assert(rejected);
}

std::string file_text(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    assert(file.good());
}

void corrupt(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::trunc);
    file << text;
    file.close();
    assert(file.good());
    rejects([&] { c4::load_settings(path); });
}

// Selectors Enhanced/Ultra infer when unset: ATQ, MTQ, STQ and CGM.
constexpr std::array<std::uint8_t SourceProfile::*, 4> inferred_members{
    &SourceProfile::atq, &SourceProfile::mtq, &SourceProfile::stq, &SourceProfile::cgm};
bool inferred_selector(std::uint8_t SourceProfile::* member) {
    c4::Settings probe;
    return c4::source_selector_explicit(probe, member) != nullptr;
}
bool no_explicit_selector(const c4::Settings& settings) {
    for (const auto member : inferred_members)
        if (c4::source_selector_is_explicit(settings, member)) return false;
    return true;
}
bool all_inferred_explicit(const c4::Settings& settings) {
    return settings.source_atq_explicit && settings.source_mtq_explicit &&
           settings.source_stq_explicit && settings.source_cgm_explicit;
}

void test_source_cgm_precedence(const std::filesystem::path& path) {
    c4::save_settings(path, {});
    for (const char* preset : {"original", "enhanced", "ultra", "custom"}) {
        const auto implicit = parse({"--quality", preset}).settings;
        const bool modern = implicit.graphics.preset == quality::Preset::Enhanced ||
                            implicit.graphics.preset == quality::Preset::Ultra;
        SourceProfile defaults = c4::assets::original_source_profile;
        defaults.atq = defaults.mtq = modern ? 2 : 0; // The game's own high-resolution texture tiers.
        defaults.cgm = modern ? 3 : 0;
        defaults.stq = implicit.graphics.preset == quality::Preset::Ultra ? 3 : modern ? 2 : 0;
        assert(no_explicit_selector(implicit));
        assert(implicit.source_profile == c4::assets::original_source_profile);
        assert(c4::effective_source_profile(implicit) == defaults);
        c4::save_settings(path, implicit);
        const auto restored = c4::load_settings(path);
        assert(no_explicit_selector(restored));
        assert(restored.source_profile == implicit.source_profile);
        assert(c4::effective_source_profile(restored) == defaults);
        c4::save_settings(path, {});
        for (const auto& control : source_controls) {
            if (!inferred_selector(control.member)) continue;
            for (unsigned value = 0; value <= control.maximum; ++value) {
                const auto text = std::to_string(value);
                auto expected = defaults;
                expected.*control.member = static_cast<std::uint8_t>(value);
                for (const auto& selected :
                     {parse({"--quality", preset, control.option, text.c_str()}).settings,
                      parse({control.option, text.c_str(), "--quality", preset}).settings}) {
                    for (const auto member : inferred_members)
                        assert(c4::source_selector_is_explicit(selected, member) == (control.member == member));
                    assert(c4::effective_source_profile(selected) == expected);
                    c4::save_settings(path, selected);
                    const auto restored_selected = c4::load_settings(path);
                    assert(restored_selected.source_profile == selected.source_profile);
                    for (const auto member : inferred_members)
                        assert(c4::source_selector_is_explicit(restored_selected, member) ==
                               c4::source_selector_is_explicit(selected, member));
                    assert(c4::effective_source_profile(restored_selected) == expected);
                    assert(c4::effective_source_profile(parse({"--quality", preset}).settings) == expected);
                }
                c4::save_settings(path, {});
            }
        }
        for (const char* next : {"original", "enhanced", "ultra", "custom"}) {
            auto request = implicit;
            request.graphics.preset = parse({"--quality", next}).settings.graphics.preset;
            assert(!c4::source_profile_requires_restart(implicit, request, defaults));
            assert(!c4::source_profile_requires_restart(request, request, defaults));
        }
        for (const bool selectors_first : {false, true}) {
            {
                std::ofstream config(path, std::ios::trunc);
                config << "version 1\n";
                if (!selectors_first) config << "quality " << preset << '\n';
                config << "source_atq 0\nsource_mtq 0\nsource_stq 0\nsource_cgm 0\n";
                if (selectors_first) config << "quality " << preset << '\n';
            }
            const auto explicit_zero = c4::load_settings(path);
            assert(all_inferred_explicit(explicit_zero));
            assert(c4::effective_source_profile(explicit_zero) == c4::assets::original_source_profile);
            c4::save_settings(path, explicit_zero);
            const auto restored_zero = c4::load_settings(path);
            assert(all_inferred_explicit(restored_zero));
            assert(c4::effective_source_profile(restored_zero) == c4::assets::original_source_profile);
        }
        c4::save_settings(path, {});
    }
    const auto implicit = parse({"--quality", "ultra", "--source-atq", "1", "--source-mtq", "1",
                                 "--source-stq", "1", "--source-shq", "1",
                                 "--source-ano", "1", "--source-bloom", "1"}).settings;
    auto expected = implicit.source_profile;
    expected.cgm = 3;
    assert(c4::effective_source_profile(implicit) == expected);
    c4::save_settings(path, implicit);
    const auto restored = c4::load_settings(path);
    assert(!restored.source_cgm_explicit && restored.source_stq_explicit);
    assert(restored.source_profile == implicit.source_profile);
    assert(c4::effective_source_profile(restored) == expected);
    expected.cgm = 0;
    assert(c4::effective_source_profile(parse({"--quality", "original"}).settings) == expected);
    assert(c4::effective_source_profile(parse({"--quality", "custom"}).settings) == expected);
    const auto minimum = parse({"--source-cgm", "0"}).settings;
    c4::save_settings(path, minimum);
    const auto restored_minimum = c4::load_settings(path);
    assert(restored_minimum.source_cgm_explicit && restored_minimum.source_stq_explicit);
    assert(restored_minimum.source_profile == expected);
    assert(c4::effective_source_profile(restored_minimum) == expected);
    for (const char* preset : {"enhanced", "ultra"})
        assert(c4::effective_source_profile(parse({"--quality", preset}).settings) == expected);
    const auto overridden = parse({"--source-cgm", "2"}).settings;
    expected.cgm = 2;
    assert(overridden.source_cgm_explicit && c4::effective_source_profile(overridden) == expected);
    auto omitted_stq = implicit;
    omitted_stq.source_stq_explicit = false;
    expected.cgm = 3;
    expected.stq = 3;
    assert(c4::effective_source_profile(omitted_stq) == expected);
    c4::save_settings(path, {});
    for (const char* renderer : {"opengl", "vulkan"}) {
        const auto all_zero = parse({"--quality", "custom", "--renderer", renderer,
                                     "--source-atq", "0", "--source-mtq", "0", "--source-stq", "0",
                                     "--source-cgm", "0", "--source-shq", "0", "--source-ano", "0",
                                     "--source-bloom", "0"}).settings;
        assert(all_inferred_explicit(all_zero));
        assert(c4::effective_source_profile(all_zero) == c4::assets::original_source_profile);
    }
    const auto ultra = parse({"--quality", "ultra"}).settings;
    const auto loaded = c4::effective_source_profile(ultra);
    auto request = ultra;
    request.graphics.preset = quality::Preset::Original;
    assert(!c4::source_profile_requires_restart(ultra, request, loaded));
    assert(c4::effective_source_profile(request).cgm == 0 && loaded.cgm == 3);
    assert(c4::effective_source_profile(request).stq == 0 && loaded.stq == 3);
    assert(c4::effective_source_profile(request).atq == 0 && loaded.atq == 2);
    assert(c4::effective_source_profile(request).mtq == 0 && loaded.mtq == 2);
    request.source_cgm_explicit = true;
    assert(c4::source_profile_requires_restart(ultra, request, loaded));
    request.source_profile.atq = 2;
    request.source_profile.mtq = 2;
    request.source_profile.cgm = 3;
    request.source_profile.stq = 3;
    assert(!c4::source_profile_requires_restart(ultra, request, loaded));
    request.source_profile.mtq = 1;
    assert(c4::source_profile_requires_restart(ultra, request, loaded));
    request = ultra;
    request.source_stq_explicit = true;
    assert(c4::source_profile_requires_restart(ultra, request, loaded));
    request.source_profile.stq = 3;
    assert(!c4::source_profile_requires_restart(ultra, request, loaded));
    request.source_profile.stq = 2;
    assert(c4::source_profile_requires_restart(ultra, request, loaded));
    request.source_stq_explicit = false;
    assert(!c4::source_profile_requires_restart(ultra, request, loaded));
    request = ultra;
    request.source_atq_explicit = true; // Explicit ATQ0 on Ultra drops the high tier.
    assert(c4::source_profile_requires_restart(ultra, request, loaded));
    request.source_profile.atq = 2;
    assert(!c4::source_profile_requires_restart(ultra, request, loaded));
    c4::save_settings(path, {});
}

void test_native_settings_v2(const std::filesystem::path& path) {
    // Defaults write no version 2 fields, so an untouched Original config stays minimal.
    c4::save_settings(path, {});
    {
        std::ifstream saved(path);
        const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
        assert(text.starts_with("version 3\n"));
        for (const char* key : {"fullscreen_mode", "refresh_rate", "language", "music_volume", "effects_volume",
                                "gamepad", "vibration", "ui_pack", "bind_", "frame_interpolation",
                                "world_texture_pack"})
            assert(text.find(key) == std::string::npos);
    }
    c4::Settings requested;
    requested.fullscreen = true;
    requested.fullscreen_mode = c4::FullscreenMode::Exclusive;
    requested.refresh_rate = 144;
    requested.language = "tr";
    requested.music_volume = 40;
    requested.effects_volume = 0;
    requested.key_bindings = c4::wasd_key_bindings;
    requested.gamepad = false;
    requested.gamepad_deadzone = 35;
    requested.vibration = true;
    requested.frame_interpolation = c4::FrameInterpolation::Off;
    requested.ui_pack = "/packs/c4 ui";
    requested.ui_pack_mode = c4::PackMode::Off;
    c4::save_settings(path, requested);
    const auto restored = c4::load_settings(path);
    assert(restored.fullscreen && restored.fullscreen_mode == c4::FullscreenMode::Exclusive);
    assert(restored.refresh_rate == 144 && restored.language == "tr");
    assert(restored.music_volume == 40 && restored.effects_volume == 0);
    assert(restored.key_bindings == c4::wasd_key_bindings);
    assert(!restored.gamepad && restored.gamepad_deadzone == 35 && restored.vibration);
    assert(restored.frame_interpolation == c4::FrameInterpolation::Off);
    assert(restored.ui_pack == "/packs/c4 ui" && restored.ui_pack_mode == c4::PackMode::Off);
    {
        // UI pack: Auto follows the preset like the world pack; the environment always wins.
        Environment none("C4_UI_PACK", "");
        assert(!c4::selected_ui_pack(restored));
        auto enabled = restored;
        enabled.ui_pack_mode = c4::PackMode::On;
        assert(c4::selected_ui_pack(enabled) == std::filesystem::path("/packs/c4 ui"));
        enabled.ui_pack_mode = c4::PackMode::Auto;
        assert(!c4::selected_ui_pack(enabled)); // Original preset.
        enabled.graphics.preset = quality::Preset::Enhanced;
        assert(c4::selected_ui_pack(enabled) == std::filesystem::path("/packs/c4 ui"));
        enabled.ui_pack.clear(); // No bundled pack beside this test binary.
        assert(!c4::selected_ui_pack(enabled));
        Environment override_pack("C4_UI_PACK", "/override");
        assert(c4::selected_ui_pack(restored) == std::filesystem::path("/override"));
    }
    {
        // Schema 2 files (0.1.5) keep their meaning: a configured enabled pack applies in every preset,
        // ui_pack_enabled off stays off, and an untouched file follows the preset.
        write_text(path, "version 2\nui_pack \"/packs/old\"\n");
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::On);
        write_text(path, "version 2\nui_pack \"/packs/old\"\nui_pack_enabled off\n");
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::Off);
        write_text(path, "version 2\nui_pack_enabled off\n");
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::Off);
        write_text(path, "version 2\nwidth 800\n");
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::Auto);
        // Exact output of the 0.1.5 writer (v0.1.5 c4::save_settings) after its UI pack checkbox changed a file
        // this release saved: it rewrites ui_pack_enabled and keeps ui_pack_mode verbatim. Its edit wins.
        const std::string head = "version 3\ngame_dir \"\"\nrenderer \"opengl\"\nwidth 1280\nheight 720\nfullscreen off\n"
                                 "vsync on\nframe_limit 60\nrt_effects 0\nquality original\nui_pack \"/packs/c4 ui\"\n";
        write_text(path, head + "ui_pack_enabled off\nui_pack_mode on\n"); // 0.1.6 On, then unchecked in 0.1.5.
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::Off);
        write_text(path, head + "ui_pack_mode off\n"); // 0.1.6 Off, then checked in 0.1.5.
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::On);
        // Untouched by 0.1.5, this release's own choice stays.
        write_text(path, head + "ui_pack_enabled off\nui_pack_mode off\n");
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::Off);
        write_text(path, head + "ui_pack_mode auto\n");
        assert(c4::load_settings(path).ui_pack_mode == c4::PackMode::Auto);
        // Each mode survives a save; schema 2 readers still see ui_pack_enabled off for Off.
        for (const auto mode : {c4::PackMode::Auto, c4::PackMode::Off, c4::PackMode::On}) {
            for (const char* pack : {"", "/packs/c4 ui"}) {
                c4::Settings saved;
                saved.ui_pack = pack;
                saved.ui_pack_mode = mode;
                c4::save_settings(path, saved);
                const auto loaded = c4::load_settings(path);
                assert(loaded.ui_pack_mode == mode && loaded.ui_pack == pack);
                assert((file_text(path).find("ui_pack_enabled off\n") != std::string::npos) ==
                       (mode == c4::PackMode::Off));
            }
        }
    }
    {
        // Bundled packs: PREFIX/share beside PREFIX/bin, else ROOT/enhanced/V for ROOT/versions/V/bin.
        Directory root;
        const auto manifest = [](const std::filesystem::path& directory) {
            std::filesystem::create_directories(directory);
            write_text(directory / "manifest.json", "{}");
        };
        const auto appimage = root.path / "usr/bin/citroen-c4-robot";
        assert(!c4::bundled_pack_directory(appimage, "ui"));
        manifest(root.path / "usr/share/citroen-c4-robot/enhanced/ui");
        assert(c4::bundled_pack_directory(appimage, "ui") == root.path / "usr/share/citroen-c4-robot/enhanced/ui");
        assert(!c4::bundled_pack_directory(appimage, "world"));
        const auto managed = root.path / "native/versions/0.1.6/bin/citroen-c4-robot";
        manifest(root.path / "native/enhanced/0.1.5/world");
        assert(!c4::bundled_pack_directory(managed, "world")); // Another version's packs never apply.
        manifest(root.path / "native/enhanced/0.1.6/world");
        assert(c4::bundled_pack_directory(managed, "world") == root.path / "native/enhanced/0.1.6/world");
        assert(!c4::bundled_pack_directory(root.path / "native/other/0.1.6/bin/citroen-c4-robot", "world"));
        // Managed packs are used only as the real tree c4-updater verified: a symlinked component falls back to
        // the original art until the updater replaces it.
        const auto linked = root.path / "native/versions/0.1.7/bin/citroen-c4-robot";
        std::filesystem::create_directory_symlink(root.path / "native/enhanced/0.1.6", root.path / "native/enhanced/0.1.7");
        assert(!c4::bundled_pack_directory(linked, "world"));
        std::filesystem::remove(root.path / "native/enhanced/0.1.7");
        manifest(root.path / "native/enhanced/0.1.7/ui");
        std::filesystem::create_directory_symlink(root.path / "native/enhanced/0.1.6/world", root.path / "native/enhanced/0.1.7/world");
        assert(c4::bundled_pack_directory(linked, "ui") && !c4::bundled_pack_directory(linked, "world"));
        std::filesystem::remove(root.path / "native/enhanced/0.1.7/ui/manifest.json");
        std::filesystem::create_symlink(root.path / "native/enhanced/0.1.6/world/manifest.json",
                                        root.path / "native/enhanced/0.1.7/ui/manifest.json");
        assert(!c4::bundled_pack_directory(linked, "ui"));
        assert(!c4::bundled_pack_directory({}, "ui"));
    }
    {
        // World texture pack: Auto follows the preset (Original off), explicit modes win,
        // and the environment replaces only the directory, never the Original default.
        Environment none("C4_WORLD_TEXTURE_PACK", "");
        c4::Settings world;
        world.world_texture_pack = "/packs/c4 world";
        world.graphics.preset = quality::Preset::Original;
        assert(!c4::selected_world_texture_pack(world));
        world.graphics.preset = quality::Preset::Enhanced;
        assert(c4::selected_world_texture_pack(world) == std::filesystem::path("/packs/c4 world"));
        world.world_texture_pack_enabled = c4::PackMode::Off;
        assert(!c4::selected_world_texture_pack(world));
        world.graphics.preset = quality::Preset::Original;
        world.world_texture_pack_enabled = c4::PackMode::On;
        assert(c4::selected_world_texture_pack(world) == std::filesystem::path("/packs/c4 world"));
        c4::save_settings(path, world);
        const auto loaded = c4::load_settings(path);
        assert(loaded.world_texture_pack == "/packs/c4 world");
        assert(loaded.world_texture_pack_enabled == c4::PackMode::On);
        world.world_texture_pack_enabled = c4::PackMode::Auto;
        c4::save_settings(path, world);
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            assert(text.find("world_texture_pack_enabled") == std::string::npos);
        }
        Environment override_pack("C4_WORLD_TEXTURE_PACK", "/override");
        assert(!c4::selected_world_texture_pack(world)); // Original + Auto stays original.
        world.graphics.preset = quality::Preset::Ultra;
        assert(c4::selected_world_texture_pack(world) == std::filesystem::path("/override"));
        world.world_texture_pack.clear();
        assert(c4::selected_world_texture_pack(world) == std::filesystem::path("/override"));
    }

    // A version 1 file upgrades: new fields take defaults and the next save writes version 2.
    {
        std::ofstream old(path, std::ios::trunc);
        old << "version 1\nwidth 1024\nheight 768\nfullscreen on\nframe_limit 75\n";
    }
    auto upgraded = c4::load_settings(path);
    assert(upgraded.width == 1024 && upgraded.fullscreen && upgraded.frame_limit == 75);
    assert(upgraded.fullscreen_mode == c4::FullscreenMode::Borderless && upgraded.language == "en");
    assert(upgraded.key_bindings == c4::original_key_bindings && upgraded.music_volume == 100);
    c4::save_settings(path, upgraded);
    assert(c4::load_settings(path).width == 1024);

    for (const char* text : {"version 1\nlanguage tr\n", "version 1\nbind_jump 8\n",
                             "version 1\nframe_interpolation on\n", "version 2\nframe_interpolation yes\n",
                             "version 2\nlanguage de\n", "version 2\nfullscreen_mode windowed\n",
                             "version 2\nmusic_volume 101\n", "version 2\neffects_volume -1\n",
                             "version 2\nrefresh_rate 1001\n", "version 2\ngamepad_deadzone 4\n",
                             "version 2\nvibration yes\n", "version 2\nui_pack unquoted\n",
                             "version 2\nworld_texture_pack unquoted\n",
                             "version 2\nworld_texture_pack_enabled yes\n",
                             "version 1\nworld_texture_pack_enabled on\n",
                             "version 2\nui_pack_mode on\n", "version 3\nui_pack_mode yes\n",
                             "version 3\nui_pack_mode on\nui_pack_mode off\n",
                             "version 2\nbind_jump 7\n", "version 2\nbind_jump 41\n",
                             "version 2\nbind_camera 82\n", "version 2\nbind_left 3\n",
                             "version 2\nlanguage tr\nlanguage en\n"})
        corrupt(path, text);
    assert(c4::key_bindings_error(c4::original_key_bindings).empty());
    assert(c4::key_bindings_error(c4::wasd_key_bindings).empty());
    auto duplicate = c4::original_key_bindings;
    duplicate[static_cast<std::size_t>(c4::InputAction::Camera)] = duplicate[static_cast<std::size_t>(c4::InputAction::Jump)];
    assert(!c4::key_bindings_error(duplicate).empty());
    auto invalid = requested;
    invalid.key_bindings = duplicate;
    rejects([&] { c4::save_settings(path, invalid); });
    invalid = requested;
    invalid.language = "de";
    rejects([&] { c4::save_settings(path, invalid); });
    c4::save_settings(path, {});
}

void test_material_overrides(const std::filesystem::path& path) {
    const auto requested = parse({"--material-override", " Body, \"paint\"\\layer =0,1",
                                  "--material-override", "body=1,0,0",
                                  "--material-override", "Body=0.125,0.75,1"}).settings;
    const auto& overrides = requested.graphics.material_overrides;
    assert(overrides.size() == 3);
    assert(overrides[0].material_name == " Body, \"paint\"\\layer ");
    assert(overrides[0].metallic == 0 && overrides[0].roughness == 1 && !overrides[0].reflectivity);
    assert(overrides[1].material_name == "body" && overrides[1].reflectivity == 0);
    assert(overrides[2].material_name == "Body" && overrides[2].reflectivity == 1);
    rejects([] { parse({"--material-override"}); });
    for (const char* value : {"", "=0,1", "Body", "Body=0", "Body=0,1,0,1",
                              "Body=,1", "Body=0,", "Body=0,1,", "Body=0,,1",
                              "Body=0,1x", "Body=0,1=0", "Body\n=0,1", "Body\t=0,1"})
        rejects([&] { parse({"--material-override", value}); });
    for (const char* scalar : {"", "-0.01", "1.000001", "nan", "inf", "-inf", "1e999",
                               "+0.5", " 0.5", "0.5 ", "0x1p0", "0.5x"}) {
        for (const auto& value : {std::string("Body=") + scalar + ",1",
                                  std::string("Body=0,") + scalar,
                                  std::string("Body=0,1,") + scalar})
            rejects([&] { parse({"--material-override", value.c_str()}); });
    }
    const auto repeated = parse({"--material-override", "Body=1,0,1",
                                 "--material-override", "Body=0,1"}).settings.graphics;
    assert(repeated.material_overrides.size() == 1);
    assert(repeated.material_overrides[0].metallic == 0 && repeated.material_overrides[0].roughness == 1);
    assert(!repeated.material_overrides[0].reflectivity);
    c4::save_settings(path, requested);
    assert_same_graphics(c4::load_settings(path).graphics, requested.graphics);
    assert_same_graphics(parse({}).settings.graphics, requested.graphics);
    {
        std::ifstream config(path);
        const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
        assert(text.find("material_override \"body=1,0,0\"\n") != std::string::npos);
        assert(text.find("material_override \"Body=0.125,0.75,1\"\n") != std::string::npos);
    }
    auto expected = requested.graphics;
    expected.material_overrides[2] = {"Body", 0.25f, 0.5f, {}};
    assert_same_graphics(parse({"--material-override", "Body=0.25,0.5"}).settings.graphics, expected);
    for (const char* preset : {"original", "enhanced", "ultra", "custom"}) {
        assert_no_graphics_overrides(parse({"--quality", preset}).settings.graphics);
        for (const auto& reset :
             {parse({"--material-override", "Body=0,1", "--quality", preset}).settings.graphics,
              parse({"--quality", preset, "--material-override", "Body=0,1"}).settings.graphics}) {
            assert(reset.material_overrides.size() == 1);
            assert(reset.material_overrides[0].material_name == "Body" && !reset.material_overrides[0].reflectivity);
        }
    }
    for (unsigned control = 0; control <= 127; ++control) {
        if (control >= 32 && control != 127) continue;
        auto invalid = requested;
        invalid.graphics.material_overrides[0].material_name = "Body" + std::string(1, static_cast<char>(control));
        rejects([&] { c4::save_settings(path, invalid); });
        assert_same_graphics(c4::load_settings(path).graphics, requested.graphics);
    }
    for (const char* name : {"", "Body=paint"}) {
        auto invalid = requested;
        invalid.graphics.material_overrides[0].material_name = name;
        rejects([&] { c4::save_settings(path, invalid); });
    }
    for (const float scalar : {-0.01f, 1.01f, std::numeric_limits<float>::quiet_NaN(),
                               std::numeric_limits<float>::infinity()}) {
        for (unsigned field = 0; field < 3; ++field) {
            auto invalid = requested;
            auto& material = invalid.graphics.material_overrides[0];
            if (field == 0) material.metallic = scalar;
            else if (field == 1) material.roughness = scalar;
            else material.reflectivity = scalar;
            rejects([&] { c4::save_settings(path, invalid); });
        }
    }
    auto duplicate = requested;
    duplicate.graphics.material_overrides.push_back(overrides[0]);
    rejects([&] { c4::save_settings(path, duplicate); });
    assert_same_graphics(c4::load_settings(path).graphics, requested.graphics);
    for (const char* record : {"material_override", "material_override Body=0,1",
                               "material_override \"Body=0,1", "material_override \"=0,1\"",
                               "material_override \"Body=,1\"", "material_override \"Body=0,1,\"",
                               "material_override \"Body=nan,1\"", "material_override \"Body=0,2\"",
                               "material_override \"Body=0,1,inf\"",
                               "material_override \"Body=0,1,0,1\"",
                               "material_override \"Body=0,1\"tail",
                               "material_override \"Body=0,1\"\nmaterial_override \"Body=1,0\""})
        corrupt(path, std::string("version 1\n") + record + "\n");
    for (unsigned control = 0; control <= 127; ++control) {
        if (control >= 32 && control != 127) continue;
        corrupt(path, "version 1\nmaterial_override \"Body" + std::string(1, static_cast<char>(control)) + "=0,1\"\n");
    }
    assert(c4::help_text().find("--material-override NAME=metallic,roughness[,reflectivity]") != std::string_view::npos);
    c4::save_settings(path, {});
}

} // namespace

namespace {

void remove_snapshots(const std::filesystem::path& path) {
    for (int schema = 1; schema <= 5; ++schema) std::filesystem::remove(c4::runtime_conf_snapshot(path, schema));
}

// Newer-schema fields survive older readers byte-for-byte; same/older-schema mistakes stay fatal.
void test_future_schema(const std::filesystem::path& path) {
    remove_snapshots(path);
    const std::string future_lines = "hdr_future  \"a  b\" 2\nnext_gen_field 7\n";
    write_text(path, "version 4\nwidth 1024\nhdr_future  \"a  b\" 2\nlanguage tr\nnext_gen_field 7\n");
    auto loaded = c4::load_settings(path);
    assert(loaded.width == 1024 && loaded.language == "tr");
    assert(loaded.future_version == 4 && loaded.future_fields == future_lines);
    loaded.music_volume = 40;
    c4::save_settings(path, loaded);
    const auto saved = file_text(path);
    assert(saved.starts_with("version 4\n") && saved.ends_with(future_lines));
    auto again = c4::load_settings(path);
    assert(again.music_volume == 40 && again.future_version == 4 && again.future_fields == future_lines);
    c4::save_settings(path, again);
    assert(file_text(path) == saved); // A re-save of an unchanged newer file is byte-identical.
    assert(!std::filesystem::exists(c4::runtime_conf_snapshot(path, 3))); // Same schema: no snapshot.
    // The version line may follow a newer field; the decision waits for it.
    write_text(path, "future_key 1\nversion 5\n");
    loaded = c4::load_settings(path);
    assert(loaded.future_version == 5 && loaded.future_fields == "future_key 1\n");
    // Version 3 files written by this release never carry future fields and keep version 3.
    write_text(path, "version 3\nwidth 800\n");
    loaded = c4::load_settings(path);
    assert(loaded.future_version == 0 && loaded.future_fields.empty());
    c4::save_settings(path, loaded);
    assert(file_text(path).starts_with("version 3\n"));
    // 0.1.5 (schema 2) keeps this release's ui_pack_mode verbatim as a newer-schema field.
    for (const char* text : {"version 2\nfuture_key 1\n", "future_key 1\nversion 2\n", "version 1\nfuture_key 1\n",
                             "version 3\nfuture_key 1\n", "future_key 1\nversion 3\n",
                             "version 4\nfuture_key 1\nfuture_key 2\n", "version 4\nfuture_key\n",
                             "version 4\nfuture_key   \nwidth 640\n", "version 4\nFuture_key 1\n", "version 4\n#note 1\n",
                             "version 4\n2key 1\n", "version 4\nwidth 9000\n", "version 4\nwidth 640\nwidth 800\n",
                             "version 4\nlanguage de\n", "version 4\nversion 4\n", "version 1000\n", "version 0\n",
                             "version 4\nbind_jump 82\n"})
        corrupt(path, text);
    std::filesystem::remove(path);
}

// Rollback to a release reading only schema 1 and forward again never loses either generation's settings.
void test_runtime_conf_generations(const std::filesystem::path& path) {
    using Action = c4::RuntimeConfSwitch::Action;
    remove_snapshots(path);
    std::filesystem::remove(path);
    assert(c4::runtime_conf_schema(path) == 0);
    assert(c4::select_runtime_conf(path, true).action == Action::Unchanged);
    assert(c4::select_runtime_conf(path, false).action == Action::Unchanged);
    write_text(path, "width 640\n");
    assert(c4::runtime_conf_schema(path) == 0);
    write_text(path, "  version   2 \n");
    assert(c4::runtime_conf_schema(path) == 2);

    // The first save by this release keeps the 0.1.4 (schema 1) file as its snapshot, once per upgrade.
    const std::string v1 = "version 1\nwidth 1024\nheight 768\nquality original\n";
    write_text(path, v1);
    auto settings = c4::load_settings(path);
    settings.music_volume = 30;
    c4::save_settings(path, settings);
    const auto v1_snapshot = c4::runtime_conf_snapshot(path, 1);
    assert(v1_snapshot == std::filesystem::path(path.string() + ".v1.bak"));
    assert(file_text(v1_snapshot) == v1);
    assert(std::filesystem::status(v1_snapshot).permissions() ==
           (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
    settings.music_volume = 35;
    c4::save_settings(path, settings);
    assert(file_text(v1_snapshot) == v1);
    const std::string v2 = file_text(path);
    assert(v2.starts_with("version 3\n") && v2.find("music_volume 35\n") != std::string::npos);

    // Rollback to a schema 1 reader: the newer file is kept, the schema 1 settings come back.
    auto change = c4::select_runtime_conf(path, true);
    assert(change.action == Action::Restored && change.kept_schema == 3 && change.restored_schema == 1);
    assert(change.kept == c4::runtime_conf_snapshot(path, 3));
    assert(file_text(path) == v1 && file_text(change.kept) == v2 && !std::filesystem::exists(v1_snapshot));
    assert(c4::select_runtime_conf(path, true).action == Action::Unchanged);
    // The older release changes its settings; forward again restores the newer ones and keeps these.
    const std::string v1_edited = "version 1\nwidth 800\nheight 600\n";
    write_text(path, v1_edited);
    change = c4::select_runtime_conf(path, false);
    assert(change.action == Action::Restored && change.kept == v1_snapshot && change.restored_schema == 3);
    assert(file_text(path) == v2 && file_text(v1_snapshot) == v1_edited);
    assert(!std::filesystem::exists(c4::runtime_conf_snapshot(path, 3)));
    assert(c4::load_settings(path).music_volume == 35);
    assert(c4::select_runtime_conf(path, false).action == Action::Unchanged);
    // Second rollback picks the edited schema 1 settings.
    assert(c4::select_runtime_conf(path, true).action == Action::Restored && file_text(path) == v1_edited);
    assert(c4::select_runtime_conf(path, false).action == Action::Restored && file_text(path) == v2);

    // No schema 1 snapshot (fresh 0.1.5 install): the older release starts from defaults, nothing is lost.
    std::filesystem::remove(v1_snapshot);
    change = c4::select_runtime_conf(path, true);
    assert(change.action == Action::Reset && !std::filesystem::exists(path) && file_text(change.kept) == v2);
    // A deliberately missing file is never resurrected.
    assert(c4::select_runtime_conf(path, false).action == Action::Unchanged && !std::filesystem::exists(path));

    // Forward restores the newest snapshot; a newer-schema file is left to the tolerant reader.
    write_text(c4::runtime_conf_snapshot(path, 4), "version 4\nwidth 1600\nnext_gen_field 1\n");
    write_text(path, v1);
    change = c4::select_runtime_conf(path, false);
    assert(change.action == Action::Restored && change.restored_schema == 4);
    assert(c4::load_settings(path).width == 1600 && file_text(c4::runtime_conf_snapshot(path, 3)) == v2);
    assert(c4::select_runtime_conf(path, false).action == Action::Unchanged);

    assert(c4::legacy_runtime_conf_reader("0.1.4") && c4::legacy_runtime_conf_reader("0.0.9"));
    assert(!c4::legacy_runtime_conf_reader("0.1.5") && !c4::legacy_runtime_conf_reader("0.1.5-rc.1"));
    assert(!c4::legacy_runtime_conf_reader("0.1.10") && !c4::legacy_runtime_conf_reader("1.0.0"));
    for (const char* version : {"", "0.1", "0.1.x", "0.1.4.2", "v0.1.4"})
        rejects([&] { c4::legacy_runtime_conf_reader(version); });
    remove_snapshots(path);
    std::filesystem::remove(path);
}
} // namespace

int main() {
    Directory directory;
    Environment xdg("XDG_CONFIG_HOME", directory.path.c_str());
    const auto path = c4::config_path();
    assert(path == directory.path / "citroen-c4-robot/runtime.conf");
    const auto defaults = parse({}).settings;
    assert(defaults.width == 1280 && defaults.height == 720);
    assert(defaults.renderer == "opengl" && defaults.frames == 0);
    assert(defaults.source_frames == 0);
    assert(defaults.vsync && !defaults.fullscreen && defaults.frame_limit == 60);
    assert(defaults.world.empty() && defaults.audio.empty() && defaults.diagnostics_json.empty());
    assert(defaults.animation.empty() && defaults.percentage == 0.0f && !defaults.audio_loop);
    assert(defaults.inspect_audio.empty() && defaults.audio_seconds == 1.0);
    assert(defaults.rt_effects == 0);
    assert(!defaults.percentage_supplied);
    assert(!defaults.inspection_requested && !defaults.graphics_capabilities && defaults.input_script.empty());
    assert(defaults.graphics.preset == quality::Preset::Original);
    assert_no_graphics_overrides(defaults.graphics);
    assert(defaults.source_profile == c4::assets::original_source_profile);
    test_material_overrides(path);
    test_source_cgm_precedence(path);
    test_native_settings_v2(path);
    test_future_schema(path);
    test_runtime_conf_generations(path);
    const SourceProfile maximum_source{2, 2, 3, 3, 2, 1, 1};
    for (const auto& control : source_controls) {
        for (unsigned value = 0; value <= control.maximum; ++value) {
            const auto text = std::to_string(value);
            SourceProfile expected{};
            expected.*control.member = static_cast<std::uint8_t>(value);
            assert(parse({control.option, text.c_str()}).settings.source_profile == expected);
        }
        const auto upper = std::to_string(control.maximum);
        SourceProfile expected{};
        expected.*control.member = static_cast<std::uint8_t>(control.maximum);
        assert(parse({control.option, "0", control.option, upper.c_str()}).settings.source_profile == expected);
        assert(parse({control.option, upper.c_str(), control.option, "0"}).settings.source_profile ==
               c4::assets::original_source_profile);
        rejects([&] { parse({control.option}); });
        const auto invalid = std::to_string(control.maximum + 1);
        rejects([&] { parse({control.option, invalid.c_str()}); });
        for (const char* value : {"", "-1", "+1", "1.0", "1x", " 1", "1 ", "nan", "0x1",
                                  "9999999999999999999999999999999"})
            rejects([&] { parse({control.option, value}); });
    }
    for (const char* preset : {"original", "enhanced", "ultra", "custom"}) {
        const auto before = parse({"--source-atq", "2", "--source-mtq", "2", "--source-stq", "3",
                                   "--source-cgm", "3", "--source-shq", "2", "--source-ano", "1",
                                   "--source-bloom", "1", "--quality", preset}).settings;
        const auto after = parse({"--quality", preset, "--source-atq", "2", "--source-mtq", "2",
                                  "--source-stq", "3", "--source-cgm", "3", "--source-shq", "2",
                                  "--source-ano", "1", "--source-bloom", "1"}).settings;
        assert(before.source_profile == maximum_source && after.source_profile == maximum_source);
    }
    const auto source_bloom_only = parse({"--source-bloom", "1", "--bloom", "off"}).settings;
    assert(source_bloom_only.source_profile.bloom == 1 && source_bloom_only.graphics.bloom == false);
    const auto modern_bloom_only = parse({"--bloom", "on", "--source-bloom", "0"}).settings;
    assert(modern_bloom_only.source_profile.bloom == 0 && modern_bloom_only.graphics.bloom == true);
    assert(parse({"--renderer", "vulkan", "--rt-gi", "on", "--source-atq", "2"})
               .settings.source_profile.atq == 2);
    assert(parse({"--source-atq", "2", "--renderer", "vulkan", "--rt-gi", "on"})
               .settings.source_profile.atq == 2);
    const auto explicit_inspection = parse({"--inspect"}).settings;
    assert(explicit_inspection.inspection_requested && !explicit_inspection.graphics_capabilities);
    for (const char* selector : {"--world", "--mesh", "--texture", "--inspect-audio"}) {
        const auto selected = parse({selector, "original.asset"}).settings;
        assert(selected.inspection_requested && !selected.graphics_capabilities);
        assert(parse({"--inspect", selector, "original.asset"}).settings.inspection_requested);
        assert(parse({selector, "original.asset", "--inspect"}).settings.inspection_requested);
        rejects([&] { parse({"--graphics-capabilities", selector, "original.asset"}); });
        rejects([&] { parse({selector, "original.asset", "--graphics-capabilities"}); });
        rejects([&] { parse({"--input-script", "drive.json", selector, "original.asset"}); });
        rejects([&] { parse({selector, "original.asset", "--input-script", "drive.json"}); });
    }
    assert(parse({"--animation", "donus", "--mesh", "car.mdl"}).settings.inspection_requested);
    assert(parse({"--inspect", "--animation", "donus", "--mesh", "car.mdl"}).settings.inspection_requested);
    assert(parse({"--animation", "donus", "--mesh", "car.mdl", "--inspect"}).settings.inspection_requested);
    assert(parse({"--audio", "start.wav", "--frames", "1"}).settings.inspection_requested);
    assert(parse({"--inspect", "--audio", "start.wav", "--frames", "1"}).settings.inspection_requested);
    assert(parse({"--audio", "start.wav", "--frames", "1", "--inspect"}).settings.inspection_requested);
    const auto capabilities = parse({"--graphics-capabilities"}).settings;
    assert(capabilities.graphics_capabilities && capabilities.inspection_requested);
    assert(capabilities.game_dir.empty() && capabilities.frames == 0);
    for (const auto& queried :
         {parse({"--inspect", "--graphics-capabilities"}).settings,
          parse({"--graphics-capabilities", "--inspect"}).settings,
          parse({"--game-dir", "original game", "--graphics-capabilities"}).settings,
          parse({"--graphics-capabilities", "--game-dir", "original game"}).settings,
          parse({"--renderer", "vulkan", "--quality", "ultra", "--graphics-capabilities"}).settings})
        assert(queried.graphics_capabilities && queried.inspection_requested);
    for (const char* option : {"--frames", "--capture", "--diagnostics-json", "--input-script"}) {
        rejects([&] { parse({"--graphics-capabilities", option, "1"}); });
        rejects([&] { parse({option, "1", "--graphics-capabilities"}); });
    }
    rejects([] { parse({"--diagnostics", "--graphics-capabilities"}); });
    rejects([] { parse({"--graphics-capabilities", "--diagnostics"}); });
    rejects([] { parse({"--graphics-capabilities", "--animation", "donus", "--mesh", "car.mdl"}); });
    rejects([] { parse({"--animation", "donus", "--mesh", "car.mdl", "--graphics-capabilities"}); });
    rejects([] { parse({"--graphics-capabilities", "--audio", "start.wav", "--frames", "1"}); });
    rejects([] { parse({"--audio", "start.wav", "--frames", "1", "--graphics-capabilities"}); });
    const auto scripted = parse({"--input-script", "drive.json", "--frames", "12"}).settings;
    assert(scripted.input_script == "drive.json" && scripted.frames == 12);
    assert(!scripted.inspection_requested && !scripted.graphics_capabilities);
    assert(parse({"--frames", "12", "--input-script", "drive.json"}).settings.input_script == "drive.json");
    assert(parse({"--input-script", "drive.json"}).settings.input_script == "drive.json");
    assert(parse({"--input-script", "first.json", "--input-script", "last.json"}).settings.input_script == "last.json");
    rejects([] { parse({"--input-script"}); });
    rejects([] { parse({"--input-script", ""}); });
    rejects([] { parse({"--diagnostics", "--input-script", "drive.json"}); });
    rejects([] { parse({"--input-script", "drive.json", "--diagnostics"}); });
    rejects([] { parse({"--inspect", "--input-script", "drive.json"}); });
    rejects([] { parse({"--input-script", "drive.json", "--inspect"}); });
    rejects([] { parse({"--input-script", "drive.json", "--animation", "donus", "--mesh", "car.mdl"}); });
    rejects([] { parse({"--animation", "donus", "--mesh", "car.mdl", "--input-script", "drive.json"}); });
    rejects([] { parse({"--input-script", "drive.json", "--audio", "start.wav", "--frames", "1"}); });
    rejects([] { parse({"--audio", "start.wav", "--frames", "1", "--input-script", "drive.json"}); });
    assert(parse({"--source-frames", "1"}).settings.source_frames == 1);
    assert(parse({"--source-frames", "10000000"}).settings.source_frames == 10000000);
    assert(parse({"--source-frames", "00032"}).settings.source_frames == 32);
    assert(parse({"--source-frames", "1", "--source-frames", "32"}).settings.source_frames == 32);
    assert(parse({"--source-frames", "32", "--source-frames", "1"}).settings.source_frames == 1);
    rejects([] { parse({"--source-frames"}); });
    for (const char* value : {"", "0", "10000001", "-1", "+1", "1.0", "1x", " 1", "1 ",
                              "nan", "0x1", "18446744073709551616"})
        rejects([&] { parse({"--source-frames", value}); });
    rejects([] { parse({"--source-frames", "0", "--source-frames", "1"}); });
    rejects([] { parse({"--source-frames", "1", "--source-frames", "0"}); });
    for (const char* alias : {"--source-frame", "--sourceframes", "--source-frames=1", "--source-frames1"})
        rejects([&] { parse({alias, "1"}); });
    for (const auto& bounded :
         {parse({"--source-frames", "32", "--capture", "source.ppm"}).settings,
          parse({"--capture", "source.ppm", "--source-frames", "32"}).settings}) {
        assert(bounded.source_frames == 32 && bounded.frames == 0 && bounded.capture == "source.ppm");
        assert(!bounded.inspection_requested && !bounded.graphics_capabilities && !bounded.diagnostics);
    }
    for (const auto& bounded :
         {parse({"--source-frames", "32", "--frames", "500", "--capture", "source.ppm",
                 "--input-script", "drive.json", "--diagnostics-json", "source.json"}).settings,
          parse({"--diagnostics-json", "source.json", "--input-script", "drive.json",
                 "--capture", "source.ppm", "--frames", "500", "--source-frames", "32"}).settings}) {
        assert(bounded.source_frames == 32 && bounded.frames == 500 && bounded.capture == "source.ppm");
        assert(bounded.input_script == "drive.json" && bounded.diagnostics_json == "source.json");
        assert(!bounded.inspection_requested);
    }
    assert(parse({"--input-script", "drive.json", "--source-frames", "32"}).settings.frames == 0);
    assert(parse({"--source-frames", "32", "--input-script", "drive.json"}).settings.input_script == "drive.json");
    for (const char* mode : {"--inspect", "--diagnostics", "--graphics-capabilities"}) {
        rejects([&] { parse({"--source-frames", "1", mode}); });
        rejects([&] { parse({mode, "--source-frames", "1"}); });
    }
    for (const char* selector : {"--mesh", "--texture", "--world", "--animation", "--inspect-audio"}) {
        rejects([&] { parse({"--source-frames", "1", selector, "original.asset"}); });
        rejects([&] { parse({selector, "original.asset", "--source-frames", "1"}); });
    }
    rejects([] { parse({"--source-frames", "1", "--animation", "donus", "--mesh", "car.mdl"}); });
    rejects([] { parse({"--animation", "donus", "--mesh", "car.mdl", "--source-frames", "1"}); });
    rejects([] { parse({"--source-frames", "1", "--audio", "start.wav", "--frames", "10"}); });
    rejects([] { parse({"--audio", "start.wav", "--frames", "10", "--source-frames", "1"}); });
    assert(c4::help_text().find("--source-frames N") != std::string_view::npos);

    for (const auto& [name, preset] :
         {std::pair{"original", quality::Preset::Original},
          std::pair{"enhanced", quality::Preset::Enhanced},
          std::pair{"ultra", quality::Preset::Ultra},
          std::pair{"custom", quality::Preset::Custom}}) {
        const auto requested = parse({"--quality", name}).settings;
        assert(requested.graphics.preset == preset);
        assert_no_graphics_overrides(requested.graphics);
        assert(requested.renderer == (preset == quality::Preset::Enhanced || preset == quality::Preset::Ultra
                                      ? "vulkan" : "opengl"));
        assert(requested.rt_effects == (preset == quality::Preset::Ultra ? 7u : 0u));
    }
    for (const auto& overridden :
         {parse({"--renderer", "vulkan", "--quality", "original"}).settings,
          parse({"--quality", "original", "--renderer", "vulkan"}).settings}) {
        assert(overridden.graphics.preset == quality::Preset::Original);
        assert(overridden.renderer == "vulkan" && overridden.rt_effects == 0);
        assert(overridden.graphics.backend_override);
    }
    for (const auto& overridden :
         {parse({"--rt-shadows", "off", "--quality", "ultra"}).settings,
          parse({"--quality", "ultra", "--rt-shadows", "off"}).settings}) {
        assert(overridden.graphics.preset == quality::Preset::Ultra);
        assert(overridden.renderer == "vulkan" && overridden.rt_effects == 5);
        assert(overridden.graphics.backend_override);
    }
    for (const auto& overridden :
         {parse({"--renderer", "opengl", "--rt-reflections", "off", "--rt-shadows", "off",
                 "--rt-gi", "off", "--quality", "ultra"}).settings,
          parse({"--quality", "ultra", "--renderer", "opengl", "--rt-reflections", "off",
                 "--rt-shadows", "off", "--rt-gi", "off"}).settings}) {
        assert(overridden.graphics.preset == quality::Preset::Ultra);
        assert(overridden.renderer == "opengl" && overridden.rt_effects == 0);
        assert(overridden.graphics.backend_override);
    }
    for (const auto& overridden :
         {parse({"--renderer", "vulkan", "--rt-reflections", "on", "--quality", "original"}).settings,
          parse({"--quality", "original", "--renderer", "vulkan", "--rt-reflections", "on"}).settings}) {
        assert(overridden.graphics.preset == quality::Preset::Original);
        assert(overridden.renderer == "vulkan" && overridden.rt_effects == 1);
        assert(overridden.graphics.backend_override);
    }
    const auto last_original = parse({"--quality", "ultra", "--quality", "original"}).settings;
    assert(last_original.graphics.preset == quality::Preset::Original);
    assert(last_original.renderer == "opengl" && last_original.rt_effects == 0);
    const auto last_ultra = parse({"--quality", "original", "--quality", "ultra"}).settings;
    assert(last_ultra.graphics.preset == quality::Preset::Ultra);
    assert(last_ultra.renderer == "vulkan" && last_ultra.rt_effects == 7);
    const auto last_custom = parse({"--quality", "ultra", "--quality", "custom"}).settings;
    assert(last_custom.graphics.preset == quality::Preset::Custom);
    assert(last_custom.renderer == "opengl" && last_custom.rt_effects == 0);
    for (const auto& matching :
         {parse({"--renderer", "opengl", "--quality", "original"}).settings,
          parse({"--quality", "original", "--renderer", "opengl"}).settings,
          parse({"--renderer", "vulkan", "--quality", "ultra"}).settings,
          parse({"--quality", "ultra", "--renderer", "vulkan"}).settings}) {
        assert(matching.graphics.backend_override);
    }
    for (const char* option : {"--rt-reflections", "--rt-shadows", "--rt-gi"}) {
        assert(parse({option, "off", "--quality", "original"}).settings.graphics.backend_override);
        assert(parse({"--quality", "original", option, "off"}).settings.graphics.backend_override);
    }
    assert(!parse({"--msaa", "4"}).settings.graphics.backend_override);
    assert(!last_original.graphics.backend_override && !last_ultra.graphics.backend_override);
    assert(!last_custom.graphics.backend_override);
    rejects([] { parse({"--quality", "ultra", "--renderer", "opengl"}); });
    rejects([] { parse({"--renderer", "opengl", "--quality", "ultra"}); });
    const auto graphics = parse({"--quality", "ultra", "--msaa", "8", "--post-aa", "fxaa",
                                 "--ssao", "on", "--shadows", "high", "--pbr", "on",
                                 "--internal-hdr", "on", "--bloom", "on",
                                 "--exposure-ev", "-2.5", "--tone-map", "aces",
                                 "--texture-filter", "anisotropic", "--denoising", "high"}).settings.graphics;
    assert(graphics.preset == quality::Preset::Ultra && graphics.samples == 8u);
    assert(graphics.post_aa == quality::PostAA::Fxaa && graphics.ssao == true);
    assert(graphics.shadows == quality::ShadowQuality::High && graphics.pbr == true);
    assert(graphics.internal_hdr == true && graphics.bloom == true);
    assert(graphics.exposure_ev == -2.5f && graphics.tone_mapping == quality::ToneMapping::Aces);
    assert(graphics.texture_filtering == quality::TextureFiltering::Anisotropic);
    assert(graphics.denoising == quality::Denoising::High);
    const auto graphics_before_preset =
        parse({"--msaa", "8", "--post-aa", "fxaa", "--ssao", "on", "--shadows", "high",
               "--pbr", "on", "--internal-hdr", "on", "--bloom", "on",
               "--exposure-ev", "-2.5", "--tone-map", "aces", "--texture-filter", "anisotropic",
               "--denoising", "high", "--quality", "ultra"}).settings.graphics;
    assert_same_graphics(graphics_before_preset, graphics);
    assert(parse({"--msaa", "1"}).settings.graphics.samples == 1u);
    assert(parse({"--msaa", "2"}).settings.graphics.samples == 2u);
    assert(parse({"--msaa", "4"}).settings.graphics.samples == 4u);
    assert(parse({"--post-aa", "off"}).settings.graphics.post_aa == quality::PostAA::Off);
    assert(parse({"--shadows", "off"}).settings.graphics.shadows == quality::ShadowQuality::Off);
    assert(parse({"--shadows", "low"}).settings.graphics.shadows == quality::ShadowQuality::Low);
    assert(parse({"--tone-map", "reinhard"}).settings.graphics.tone_mapping == quality::ToneMapping::Reinhard);
    assert(parse({"--exposure-ev", "-10"}).settings.graphics.exposure_ev == -10.0f);
    assert(parse({"--exposure-ev", "10"}).settings.graphics.exposure_ev == 10.0f);
    assert(parse({"--exposure-ev", "0"}).settings.graphics.exposure_ev == 0.0f);
    assert(parse({"--texture-filter", "original"}).settings.graphics.texture_filtering ==
           quality::TextureFiltering::Original);
    assert(parse({"--texture-filter", "trilinear"}).settings.graphics.texture_filtering ==
           quality::TextureFiltering::Trilinear);
    assert(parse({"--texture-filter", "anisotropic"}).settings.graphics.texture_filtering ==
           quality::TextureFiltering::Anisotropic);
    rejects([] { parse({"--texture-filter"}); });
    for (const char* value : {"", "linear", "on", "Original", "TRILINEAR", " anisotropic", "original "})
        rejects([&] { parse({"--texture-filter", value}); });
    assert(parse({"--denoising", "off"}).settings.graphics.denoising == quality::Denoising::Off);
    assert(parse({"--denoising", "standard"}).settings.graphics.denoising == quality::Denoising::Standard);
    assert(parse({"--denoising", "high"}).settings.graphics.denoising == quality::Denoising::High);
    for (const char* value : {"on", "low", "medium", "HIGH", "Standard", " standard", "high "})
        rejects([&] { parse({"--denoising", value}); });
    const auto repeated_graphics =
        parse({"--quality", "original", "--msaa", "8", "--post-aa", "fxaa", "--ssao", "on",
               "--shadows", "high", "--pbr", "on", "--internal-hdr", "on", "--bloom", "on",
               "--exposure-ev", "10", "--tone-map", "aces", "--texture-filter", "anisotropic",
               "--denoising", "high", "--quality", "ultra",
               "--msaa", "2", "--post-aa", "off", "--ssao", "off", "--shadows", "low",
               "--pbr", "off", "--internal-hdr", "off", "--bloom", "off",
               "--exposure-ev", "0", "--tone-map", "reinhard", "--texture-filter", "original",
               "--denoising", "off", "--quality", "enhanced"}).settings.graphics;
    assert(repeated_graphics.preset == quality::Preset::Enhanced && repeated_graphics.samples == 2u);
    assert(repeated_graphics.post_aa == quality::PostAA::Off && repeated_graphics.ssao == false);
    assert(repeated_graphics.shadows == quality::ShadowQuality::Low && repeated_graphics.pbr == false);
    assert(repeated_graphics.internal_hdr == false && repeated_graphics.bloom == false);
    assert(repeated_graphics.exposure_ev == 0.0f);
    assert(repeated_graphics.texture_filtering == quality::TextureFiltering::Original);
    assert(repeated_graphics.denoising == quality::Denoising::Off);
    assert(repeated_graphics.tone_mapping == quality::ToneMapping::Reinhard);
    for (const char* option : {"--quality", "--msaa", "--post-aa", "--ssao", "--shadows",
                               "--pbr", "--internal-hdr", "--bloom", "--exposure-ev", "--tone-map",
                               "--texture-filter", "--denoising"}) {
        rejects([&] { parse({option}); });
        rejects([&] { parse({option, ""}); });
        rejects([&] { parse({option, "--quality", "original"}); });
    }
    for (const char* value : {"Original", "ULTRA", "high", "unknown", " enhanced"})
        rejects([&] { parse({"--quality", value}); });
    for (const char* value : {"0", "3", "16", "-1", "+2", "2.0", "2x", " 2",
                              "999999999999999999999999"})
        rejects([&] { parse({"--msaa", value}); });
    for (const char* value : {"on", "FXAA", "taa", " off"})
        rejects([&] { parse({"--post-aa", value}); });
    for (const char* value : {"on", "medium", "HIGH", " low"})
        rejects([&] { parse({"--shadows", value}); });
    for (const char* value : {"off", "ACES", "linear", " reinhard"})
        rejects([&] { parse({"--tone-map", value}); });
    for (const char* option : {"--ssao", "--pbr", "--internal-hdr", "--bloom"})
        for (const char* value : {"true", "false", "1", "0", "ON", "Off", " on"})
            rejects([&] { parse({option, value}); });
    for (const char* value : {"-10.000001", "10.000001", "nan", "NaN", "NAN", "inf", "INF",
                              "-inf", "1e999", "2.5x", " 2.5", "2.5 ", "+2.5", "0x1p2",
                              ".", "-", "--1", "1.2.3"})
        rejects([&] { parse({"--exposure-ev", value}); });

    const auto limits = parse({"--width", "320", "--height", "240", "--frame-limit", "0",
                               "--frames", "18446744073709551615", "--fullscreen",
                               "--vsync", "off", "--frame-interpolation", "on", "--game-dir", "game dir",
                               "--renderer", "opengl", "--capture", "frame.ppm",
                               "--mesh", "models/car.mesh", "--texture", "images/car.png",
                               "--world", "maps/main.wmb", "--animation", "donus",
                               "--percentage", "37.5", "--audio", "sounds/start.wav",
                               "--audio-loop", "--diagnostics-json", "inspection.json"}).settings;
    assert(limits.width == 320 && limits.height == 240 && limits.frame_limit == 0);
    assert(limits.frames == UINT64_MAX && limits.fullscreen && !limits.vsync);
    assert(limits.frame_interpolation == c4::FrameInterpolation::On);
    {
        c4::Settings smoothing;
        assert(!c4::frame_interpolation_enabled(smoothing));
        smoothing.graphics.backend_override = true; // Picking a renderer keeps Original fidelity.
        assert(!c4::frame_interpolation_enabled(smoothing));
        smoothing.graphics.preset = c4::rendering::quality::Preset::Enhanced;
        assert(c4::frame_interpolation_enabled(smoothing));
        smoothing.frame_interpolation = c4::FrameInterpolation::Off;
        assert(!c4::frame_interpolation_enabled(smoothing));
        smoothing.graphics.preset = c4::rendering::quality::Preset::Original;
        smoothing.frame_interpolation = c4::FrameInterpolation::On;
        assert(c4::frame_interpolation_enabled(smoothing));
    }
    {
        // HUD layout: Auto keeps the authentic 4:3 pillarbox only for Original; explicit modes win.
        c4::Settings hud;
        assert(!c4::hud_edges_enabled(hud));
        hud.graphics.preset = c4::rendering::quality::Preset::Enhanced;
        assert(c4::hud_edges_enabled(hud));
        hud.hud_layout = c4::HudLayout::Centered;
        assert(!c4::hud_edges_enabled(hud));
        hud.graphics.preset = c4::rendering::quality::Preset::Original;
        hud.hud_layout = c4::HudLayout::Edges;
        assert(c4::hud_edges_enabled(hud));
        const auto display = parse({"--hud-layout", "edges", "--sharpen", "65", "--dof", "on",
                                    "--taa", "off", "--render-scale", "67", "--motion-blur", "on"}).settings;
        assert(display.hud_layout == c4::HudLayout::Edges);
        assert(display.graphics.sharpen == 65u && display.graphics.depth_of_field == true);
        assert(display.graphics.taa == false && display.graphics.render_scale == 67u &&
               display.graphics.motion_blur == true);
        for (const char* value : {"49", "101", "0", "67%"})
            rejects([&] { parse({"--render-scale", value}); });
        rejects([&] { parse({"--taa", "yes"}); });
        assert(parse({"--sharpen", "0"}).settings.graphics.sharpen == 0u);
        for (const char* value : {"101", "-1", "40%", "", "auto"})
            rejects([&] { parse({"--sharpen", value}); });
        for (const char* value : {"on", "left", "Edges", ""})
            rejects([&] { parse({"--hud-layout", value}); });
        rejects([&] { parse({"--dof", "1"}); });
        // runtime.conf keeps only non-default values and restores them exactly.
        const auto path = std::filesystem::temp_directory_path() /
            ("c4-display-settings-" + std::to_string(::getpid()) + ".conf");
        c4::save_settings(path, {});
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            for (const char* key : {"sharpen", "dof", "hud_layout", "taa", "render_scale", "motion_blur"})
                assert(text.find(key) == std::string::npos);
        }
        c4::save_settings(path, display);
        const auto loaded = c4::load_settings(path);
        assert(loaded.hud_layout == c4::HudLayout::Edges);
        assert(loaded.graphics.sharpen == 65u && loaded.graphics.depth_of_field == true);
        assert(loaded.graphics.taa == false && loaded.graphics.render_scale == 67u && loaded.graphics.motion_blur == true);
        for (const char* text : {"version 2\nsharpen 101\n", "version 2\ndof yes\n", "version 2\nhud_layout wide\n",
                                 "version 2\nrender_scale 40\n", "version 2\ntaa 1\n", "version 2\nmotion_blur yes\n"}) {
            { std::ofstream bad(path, std::ios::trunc); bad << text; }
            bool rejected = false;
            try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
            assert(rejected);
        }
        std::filesystem::remove(path);
    }
    {
        // Ray-tracing cost controls: 50/75/100 % resolution and 1..8 rays, saved only when set.
        const auto rt = parse({"--rt-resolution-scale", "75", "--rt-ray-budget", "4"}).settings;
        assert(rt.graphics.rt_resolution_scale == 75u && rt.graphics.rt_ray_budget == 4u);
        for (const char* value : {"60", "0", "101", "75%", ""})
            rejects([&] { parse({"--rt-resolution-scale", value}); });
        for (const char* value : {"0", "9", "auto", ""})
            rejects([&] { parse({"--rt-ray-budget", value}); });
        const auto path = std::filesystem::temp_directory_path() /
            ("c4-rt-settings-" + std::to_string(::getpid()) + ".conf");
        c4::save_settings(path, {});
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            for (const char* key : {"rt_resolution_scale", "rt_ray_budget"}) assert(text.find(key) == std::string::npos);
        }
        c4::save_settings(path, rt);
        const auto loaded = c4::load_settings(path);
        assert(loaded.graphics.rt_resolution_scale == 75u && loaded.graphics.rt_ray_budget == 4u);
        for (const char* text : {"version 2\nrt_resolution_scale 60\n", "version 2\nrt_ray_budget 9\n"}) {
            { std::ofstream bad(path, std::ios::trunc); bad << text; }
            bool rejected = false;
            try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
            assert(rejected);
        }
        std::filesystem::remove(path);
    }
    {
        // Particle presentation overrides: on/off flags, written to runtime.conf only when set.
        const auto particles = parse({"--soft-particles", "off", "--particle-glow", "on",
                                      "--particle-smoothing", "off"}).settings;
        assert(particles.graphics.soft_particles == false && particles.graphics.particle_glow == true &&
               particles.graphics.particle_smoothing == false);
        assert(!parse({}).settings.graphics.soft_particles && !parse({}).settings.graphics.particle_glow);
        for (const char* flag : {"--soft-particles", "--particle-glow", "--particle-smoothing"})
            for (const char* value : {"1", "yes", ""}) rejects([&] { parse({flag, value}); });
        const auto path = std::filesystem::temp_directory_path() /
            ("c4-particle-settings-" + std::to_string(::getpid()) + ".conf");
        c4::save_settings(path, {});
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            for (const char* key : {"soft_particles", "particle_glow", "particle_smoothing"})
                assert(text.find(key) == std::string::npos);
        }
        c4::save_settings(path, particles);
        const auto loaded = c4::load_settings(path);
        assert(loaded.graphics.soft_particles == false && loaded.graphics.particle_glow == true &&
               loaded.graphics.particle_smoothing == false);
        assert(c4::rendering::quality::requested_profile(loaded.graphics) == c4::rendering::quality::Preset::Custom);
        { std::ofstream bad(path, std::ios::trunc); bad << "version 2\nparticle_glow maybe\n"; }
        bool rejected = false;
        try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
        assert(rejected);
        std::filesystem::remove(path);
    }
    {
        // Sun shadow overrides: on/off flags, written to runtime.conf only when set.
        const auto lighting = parse({"--vehicle-shadows", "off", "--soft-shadows", "on"}).settings;
        assert(lighting.graphics.vehicle_shadows == false && lighting.graphics.soft_shadows == true);
        assert(!parse({}).settings.graphics.vehicle_shadows && !parse({}).settings.graphics.soft_shadows);
        for (const char* flag : {"--vehicle-shadows", "--soft-shadows"})
            for (const char* value : {"1", "yes", ""}) rejects([&] { parse({flag, value}); });
        const auto path = std::filesystem::temp_directory_path() /
            ("c4-lighting-settings-" + std::to_string(::getpid()) + ".conf");
        c4::save_settings(path, {});
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            for (const char* key : {"vehicle_shadows", "soft_shadows"}) assert(text.find(key) == std::string::npos);
        }
        c4::save_settings(path, lighting);
        const auto loaded = c4::load_settings(path);
        assert(loaded.graphics.vehicle_shadows == false && loaded.graphics.soft_shadows == true);
        assert(c4::rendering::quality::requested_profile(loaded.graphics) == c4::rendering::quality::Preset::Custom);
        // Keys past the old 64-field mask still reject duplicates.
        { std::ofstream bad(path, std::ios::trunc); bad << "version 2\nsoft_shadows on\nsoft_shadows off\n"; }
        bool rejected = false;
        try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
        assert(rejected);
        // Version 1 files predate these keys.
        { std::ofstream old(path, std::ios::trunc); old << "version 1\nvehicle_shadows on\n"; }
        rejected = false;
        try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
        assert(rejected);
        std::filesystem::remove(path);
    }
    {
        // Material shading overrides: on/off flags, written to runtime.conf only when set.
        const auto materials = parse({"--fresnel-reflections", "off", "--specular-aa", "on",
                                      "--environment-reflections", "off"}).settings;
        assert(materials.graphics.fresnel_reflections == false && materials.graphics.specular_aa == true &&
               materials.graphics.environment_reflections == false);
        assert(!parse({}).settings.graphics.fresnel_reflections && !parse({}).settings.graphics.specular_aa &&
               !parse({}).settings.graphics.environment_reflections);
        for (const char* flag : {"--fresnel-reflections", "--specular-aa", "--environment-reflections"})
            for (const char* value : {"1", "yes", ""}) rejects([&] { parse({flag, value}); });
        const auto path = std::filesystem::temp_directory_path() /
            ("c4-material-settings-" + std::to_string(::getpid()) + ".conf");
        c4::save_settings(path, {});
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            for (const char* key : {"fresnel_reflections", "specular_aa", "environment_reflections"})
                assert(text.find(key) == std::string::npos);
        }
        c4::save_settings(path, materials);
        const auto loaded = c4::load_settings(path);
        assert(loaded.graphics.fresnel_reflections == false && loaded.graphics.specular_aa == true &&
               loaded.graphics.environment_reflections == false);
        assert(c4::rendering::quality::requested_profile(loaded.graphics) == c4::rendering::quality::Preset::Custom);
        { std::ofstream old(path, std::ios::trunc); old << "version 1\nspecular_aa on\n"; }
        bool rejected = false;
        try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
        assert(rejected);
        std::filesystem::remove(path);
    }
    {
        // Water/sky presentation overrides: on/off flags, written to runtime.conf only when set.
        const auto water = parse({"--enhanced-water", "off", "--atmosphere", "on", "--hdr-sky", "off"}).settings;
        assert(water.graphics.enhanced_water == false && water.graphics.atmosphere == true &&
               water.graphics.hdr_sky == false);
        const auto defaults = parse({}).settings.graphics;
        assert(!defaults.enhanced_water && !defaults.atmosphere && !defaults.hdr_sky);
        assert(!parse({"--quality", "enhanced"}).settings.graphics.atmosphere);
        for (const char* flag : {"--enhanced-water", "--atmosphere", "--hdr-sky"})
            for (const char* value : {"1", "yes", ""}) rejects([&] { parse({flag, value}); });
        const auto path = std::filesystem::temp_directory_path() /
            ("c4-water-sky-settings-" + std::to_string(::getpid()) + ".conf");
        c4::save_settings(path, {});
        {
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            for (const char* key : {"enhanced_water", "atmosphere", "hdr_sky"})
                assert(text.find(key) == std::string::npos);
        }
        c4::save_settings(path, water);
        const auto loaded = c4::load_settings(path);
        assert(loaded.graphics.enhanced_water == false && loaded.graphics.atmosphere == true &&
               loaded.graphics.hdr_sky == false);
        assert(c4::rendering::quality::requested_profile(loaded.graphics) == c4::rendering::quality::Preset::Custom);
        { std::ofstream bad(path, std::ios::trunc); bad << "version 2\natmosphere thick\n"; }
        bool rejected = false;
        try { c4::load_settings(path); } catch (const std::exception&) { rejected = true; }
        assert(rejected);
        std::filesystem::remove(path);
    }
    assert(!limits.diagnostics && limits.capture == "frame.ppm");
    assert(parse({"--diagnostics"}).settings.diagnostics);
    assert(limits.mesh == "models/car.mesh" && limits.texture == "images/car.png");
    assert(limits.world == "maps/main.wmb" && limits.animation == "donus" && limits.percentage == 37.5f);
    assert(limits.percentage_supplied);
    assert(limits.audio == "sounds/start.wav" && limits.audio_loop);
    assert(limits.diagnostics_json == "inspection.json");
    const auto animation = parse({"--animation", "kosma", "--mesh", "archive.rc4::car.mdl"}).settings;
    assert(animation.animation == "kosma" && animation.percentage == 0.0f);
    assert(!animation.percentage_supplied);
    assert(parse({"--mesh", "car.mdl", "--animation", "donus", "--percentage", "0"})
               .settings.percentage_supplied);
    for (const char* value : {"0", "0.0", "100", "100.0", "12.25"})
        assert(parse({"--mesh", "car.mdl", "--animation", "donus", "--percentage", value})
                   .settings.percentage >= 0.0f);
    assert(parse({"--percentage", "100", "--animation", "donus", "--mesh", "car.mdl"})
               .settings.percentage == 100.0f);
    assert(parse({"--world", "archive.rc4::world.wmb"}).settings.world == "archive.rc4::world.wmb");
    assert(parse({"--diagnostics-json", "inspection.json"}).settings.diagnostics_json == "inspection.json");
    const auto audio = parse({"--audio-loop", "--audio", "archive.rc4::start.wav", "--frames", "1"}).settings;
    assert(audio.audio_loop && audio.audio == "archive.rc4::start.wav" && audio.frames == 1);
    assert(!parse({"--frames", "2", "--audio", "start.wav"}).settings.audio_loop);
    const auto inspected_audio = parse({"--audio-loop", "--audio-seconds", "0.5",
                                        "--inspect-audio", "/original/start.wav"}).settings;
    assert(inspected_audio.inspect_audio == "/original/start.wav");
    assert(inspected_audio.audio_loop && inspected_audio.audio_seconds == 0.5);
    assert(inspected_audio.game_dir.empty() && inspected_audio.frames == 0);
    assert(parse({"--inspect-audio", "archive.rc4::start.wav"}).settings.audio_seconds == 1.0);
    assert(parse({"--inspect-audio", "start.wav", "--audio-seconds", "0.1"}).settings.audio_seconds == 0.1);
    assert(parse({"--inspect-audio", "start.wav", "--audio-seconds", "60"}).settings.audio_seconds == 60.0);
    const auto upper = parse({"--width", "7680", "--height", "4320", "--frame-limit", "1000",
                              "--fullscreen", "--windowed", "--vsync", "on"}).settings;
    assert(upper.width == 7680 && upper.height == 4320 && upper.frame_limit == 1000);
    assert(!upper.fullscreen && upper.vsync);
    assert(parse({"--renderer", "vulkan"}).settings.rt_effects == 0);
    assert(parse({"--rt-reflections", "on", "--renderer", "vulkan"}).settings.rt_effects == 1);
    assert(parse({"--renderer", "vulkan", "--rt-shadows", "on"}).settings.rt_effects == 2);
    assert(parse({"--renderer", "vulkan", "--rt-gi", "on"}).settings.rt_effects == 4);
    assert(parse({"--renderer", "vulkan", "--rt-reflections", "on", "--rt-shadows", "on",
                  "--rt-gi", "on", "--rt-shadows", "off"}).settings.rt_effects == 5);
    assert(parse({"--rt-reflections", "on", "--rt-reflections", "off"}).settings.rt_effects == 0);
    for (const char* option : {"--rt-reflections", "--rt-shadows", "--rt-gi"}) {
        rejects([&] { parse({option, "on"}); });
        rejects([&] { parse({"--renderer", "vulkan", option, "true"}); });
        rejects([&] { parse({"--renderer", "vulkan", option}); });
    }
    rejects([] { parse({"--renderer", "vulkan", "--rt-gi", "on", "--renderer", "opengl"}); });
    rejects([] { parse({"--diagnostics", "--diagnostics-json", "inspection.json"}); });
    for (const char* value : {"319", "7681", "0", "-1", "+320", "320x", "", " 320",
                              "9999999999999999999999999999999"})
        rejects([&] { parse({"--width", value}); });
    for (const char* value : {"239", "4321"}) rejects([&] { parse({"--height", value}); });
    for (const char* value : {"-1", "1001"}) rejects([&] { parse({"--frame-limit", value}); });
    for (const char* value : {"0", "-1", "+1", "1x", "18446744073709551616"})
        rejects([&] { parse({"--frames", value}); });
    rejects([] { parse({"--renderer", "vulkan-rt"}); });
    rejects([] { parse({"--vsync", "true"}); });
    rejects([] { parse({"--unknown"}); });
    rejects([] { parse({"--width"}); });
    rejects([] { parse({"--width", "--height", "480"}); });
    rejects([] { parse({"--game-dir", ""}); });
    rejects([] { parse({"--capture", "frame.ppm"}); });
    rejects([] { parse({"--mesh", ""}); });
    rejects([] { parse({"--texture"}); });
    rejects([] { parse({"--animation", "donus"}); });
    rejects([] { parse({"--percentage", "0"}); });
    rejects([] { parse({"--mesh", "car.mdl", "--percentage", "0"}); });
    rejects([] { parse({"--audio-loop"}); });
    rejects([] { parse({"--audio", "start.wav"}); });
    rejects([] { parse({"--audio", "start.wav", "--frames", "0"}); });
    for (const char* option : {"--world", "--audio", "--animation", "--diagnostics-json", "--percentage",
                               "--inspect-audio", "--audio-seconds"}) {
        rejects([&] { parse({option}); });
        rejects([&] { parse({option, ""}); });
    }
    for (const char* value : {"-0.01", "100.01", "100.000001", "nan", "NaN", "NAN",
                              "inf", "INF", "-inf", "1e999", "12.5x", " 12.5", "12.5 ",
                              "+12.5", "0x1p2", "."})
        rejects([&] { parse({"--mesh", "car.mdl", "--animation", "donus", "--percentage", value}); });
    rejects([] { parse({"--audio-seconds", "1"}); });
    for (const char* value : {"0", "-1", "0.099999", "60.000001", "nan", "NAN", "inf",
                              "INF", "-inf", "1e999", "1x", " 1", "1 ", "+1", "0x1p0"})
        rejects([&] { parse({"--inspect-audio", "start.wav", "--audio-seconds", value}); });
    for (const char* option : {"--audio", "--world", "--mesh", "--texture", "--animation",
                               "--frames", "--capture", "--diagnostics-json"})
        rejects([&] { parse({"--inspect-audio", "start.wav", option, "1"}); });

    for (const auto& transient :
         {parse({"--inspect"}).settings, parse({"--graphics-capabilities"}).settings,
          parse({"--input-script", "drive.json", "--frames", "12"}).settings,
          parse({"--source-frames", "32", "--frames", "500", "--capture", "source.ppm"}).settings}) {
        c4::save_settings(path, transient);
        const auto restored = c4::load_settings(path);
        assert(!restored.inspection_requested && !restored.graphics_capabilities && restored.input_script.empty());
        assert(restored.source_frames == 0);
        const auto inherited = parse({}).settings;
        assert(!inherited.inspection_requested && !inherited.graphics_capabilities && inherited.input_script.empty());
        assert(inherited.source_frames == 0);
        std::ifstream config(path);
        const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
        for (const char* key : {"inspection_requested", "graphics_capabilities", "input_script", "source_frames"})
            assert(text.find(key) == std::string::npos);
    }

    auto saved = limits;
    saved.game_dir = "a directory/with \\\"quotes\\\"\nand newline";
    saved.inspect_audio = "another original.wav";
    saved.audio_seconds = 12.5;
    c4::save_settings(path, saved);
    const auto loaded = c4::load_settings(path);
    assert(loaded.game_dir == saved.game_dir && loaded.width == saved.width);
    assert(loaded.height == saved.height && loaded.fullscreen == saved.fullscreen);
    assert(loaded.vsync == saved.vsync && loaded.frame_limit == saved.frame_limit);
    assert(loaded.frames == 0 && loaded.capture.empty() && !loaded.diagnostics);
    assert(loaded.mesh.empty() && loaded.texture.empty());
    assert(loaded.world.empty() && loaded.audio.empty() && loaded.diagnostics_json.empty());
    assert(loaded.animation.empty() && loaded.percentage == 0.0f && !loaded.audio_loop);
    assert(!loaded.percentage_supplied);
    assert(loaded.inspect_audio.empty() && loaded.audio_seconds == 1.0);
    assert(!loaded.inspection_requested && !loaded.graphics_capabilities && loaded.input_script.empty());
    assert(parse({"--width", "640"}).settings.width == 640);
    assert(parse({"--width", "640"}).settings.height == saved.height);
    struct stat metadata{};
    assert(::stat(path.c_str(), &metadata) == 0 && (metadata.st_mode & 0777) == 0600);
    saved.width = 640;
    c4::save_settings(path, saved);
    assert(c4::load_settings(path).width == 640);
    for (const auto& entry : std::filesystem::directory_iterator(path.parent_path()))
        assert(entry.path().filename() == "runtime.conf");
    const auto launcher = path.parent_path() / "launcher.conf";
    {
        std::ofstream unrelated(launcher);
        unrelated << "leave launcher settings unchanged\n";
    }
    c4::save_settings(path, saved);
    {
        std::ifstream unrelated(launcher);
        std::string line;
        std::getline(unrelated, line);
        assert(line == "leave launcher settings unchanged");
    }
    {
        auto graphics_saved = saved;
        graphics_saved.graphics = graphics;
        c4::save_settings(path, graphics_saved);
        assert_same_graphics(c4::load_settings(path).graphics, graphics);
        assert_same_graphics(parse({}).settings.graphics, graphics);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            for (const char* line : {"quality ultra\n", "msaa 8\n", "post_aa fxaa\n", "ssao on\n",
                                     "shadows high\n", "pbr on\n", "internal_hdr on\n", "bloom on\n",
                                     "exposure_ev -2.5\n", "tone_map aces\n", "texture_filter anisotropic\n",
                                     "denoising high\n"})
                assert(text.find(line) != std::string::npos);
        }
        graphics_saved.graphics = repeated_graphics;
        c4::save_settings(path, graphics_saved);
        assert_same_graphics(c4::load_settings(path).graphics, repeated_graphics);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            for (const char* line : {"quality enhanced\n", "msaa 2\n", "post_aa off\n", "ssao off\n",
                                     "shadows low\n", "pbr off\n", "internal_hdr off\n", "bloom off\n",
                                     "exposure_ev 0\n", "tone_map reinhard\n", "texture_filter original\n",
                                     "denoising off\n"})
                assert(text.find(line) != std::string::npos);
        }
        graphics_saved.graphics.texture_filtering = quality::TextureFiltering::Trilinear;
        graphics_saved.graphics.denoising = quality::Denoising::Standard;
        c4::save_settings(path, graphics_saved);
        assert_same_graphics(c4::load_settings(path).graphics, graphics_saved.graphics);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            assert(text.find("texture_filter trilinear\n") != std::string::npos);
            assert(text.find("denoising standard\n") != std::string::npos);
        }
        graphics_saved.graphics = graphics;
        graphics_saved.graphics.preset = quality::Preset::Custom;
        c4::save_settings(path, graphics_saved);
        assert_same_graphics(parse({}).settings.graphics, graphics_saved.graphics);
        const auto inherited_override = parse({"--msaa", "4"}).settings.graphics;
        auto expected_inherited = graphics_saved.graphics;
        expected_inherited.samples = 4;
        assert_same_graphics(inherited_override, expected_inherited);
        for (const char* preset : {"original", "enhanced", "ultra", "custom"})
            assert_no_graphics_overrides(parse({"--quality", preset}).settings.graphics);
        quality::GraphicSettings expected_reset;
        expected_reset.preset = quality::Preset::Enhanced;
        expected_reset.samples = 4;
        assert_same_graphics(parse({"--msaa", "4", "--quality", "enhanced"}).settings.graphics,
                             expected_reset);
        assert_same_graphics(parse({"--quality", "enhanced", "--msaa", "4"}).settings.graphics,
                             expected_reset);
        assert_same_graphics(parse({"--msaa", "4", "--quality", "original",
                                    "--quality", "enhanced"}).settings.graphics, expected_reset);
        const auto reset_before =
            parse({"--msaa", "2", "--post-aa", "off", "--ssao", "off", "--shadows", "low",
                   "--pbr", "off", "--internal-hdr", "off", "--bloom", "off",
                   "--exposure-ev", "0", "--tone-map", "reinhard", "--texture-filter", "original",
                   "--denoising", "off", "--quality", "enhanced"}).settings;
        const auto reset_after =
            parse({"--quality", "enhanced", "--msaa", "2", "--post-aa", "off", "--ssao", "off",
                   "--shadows", "low", "--pbr", "off", "--internal-hdr", "off", "--bloom", "off",
                   "--exposure-ev", "0", "--tone-map", "reinhard", "--texture-filter", "original",
                   "--denoising", "off"}).settings;
        assert_same_graphics(reset_before.graphics, repeated_graphics);
        assert_same_graphics(reset_after.graphics, repeated_graphics);
        assert(reset_before.width == saved.width && reset_before.height == saved.height);
        assert(reset_before.game_dir == saved.game_dir && reset_before.renderer == "vulkan");
        assert(reset_before.rt_effects == 0 && reset_after.renderer == "vulkan" && reset_after.rt_effects == 0);
        for (const auto& [name, preset] :
             {std::pair{"original", quality::Preset::Original},
              std::pair{"enhanced", quality::Preset::Enhanced},
              std::pair{"ultra", quality::Preset::Ultra},
              std::pair{"custom", quality::Preset::Custom}}) {
            graphics_saved.graphics = {};
            graphics_saved.graphics.preset = preset;
            c4::save_settings(path, graphics_saved);
            const auto restored = c4::load_settings(path).graphics;
            assert(restored.preset == preset);
            assert_no_graphics_overrides(restored);
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            assert(text.find(std::string("quality ") + name + "\n") != std::string::npos);
            for (const char* key : {"msaa ", "post_aa ", "ssao ", "shadows ", "pbr ", "internal_hdr ",
                                    "bloom ", "exposure_ev ", "tone_map ", "texture_filter ", "denoising "})
                assert(text.find(key) == std::string::npos);
            assert(text.find("backend_override ") == std::string::npos);
        }
        graphics_saved.renderer = "vulkan";
        graphics_saved.rt_effects = 7;
        graphics_saved.graphics = graphics;
        graphics_saved.graphics.preset = quality::Preset::Custom;
        graphics_saved.graphics.backend_override = true;
        c4::save_settings(path, graphics_saved);
        assert_same_graphics(c4::load_settings(path).graphics, graphics_saved.graphics);
        assert(parse({}).settings.graphics.backend_override);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            assert(text.find("backend_override on\n") != std::string::npos);
        }
        const auto inherited_original = parse({"--quality", "original"}).settings;
        assert(inherited_original.renderer == "opengl" && inherited_original.rt_effects == 0);
        assert(inherited_original.graphics.preset == quality::Preset::Original);
        assert_no_graphics_overrides(inherited_original.graphics);
        const auto inherited_enhanced = parse({"--quality", "enhanced"}).settings;
        assert(inherited_enhanced.renderer == "vulkan" && inherited_enhanced.rt_effects == 0);
        assert(inherited_enhanced.graphics.preset == quality::Preset::Enhanced);
        assert_no_graphics_overrides(inherited_enhanced.graphics);
        const auto inherited_ultra = parse({"--quality", "ultra"}).settings;
        assert(inherited_ultra.renderer == "vulkan" && inherited_ultra.rt_effects == 7);
        assert(inherited_ultra.graphics.preset == quality::Preset::Ultra);
        assert_no_graphics_overrides(inherited_ultra.graphics);
        const auto inherited_custom = parse({"--quality", "custom"}).settings;
        assert(inherited_custom.renderer == "vulkan" && inherited_custom.rt_effects == 7);
        assert(inherited_custom.graphics.preset == quality::Preset::Custom);
        assert_no_graphics_overrides(inherited_custom.graphics);
        const auto custom_after_bundle = parse({"--quality", "original", "--quality", "custom"}).settings;
        assert(custom_after_bundle.renderer == "vulkan" && custom_after_bundle.rt_effects == 7);
        for (const auto& explicit_backend :
             {parse({"--renderer", "vulkan", "--quality", "enhanced"}).settings,
              parse({"--quality", "enhanced", "--renderer", "vulkan"}).settings,
              parse({"--rt-shadows", "off", "--quality", "original"}).settings,
              parse({"--quality", "original", "--rt-shadows", "off"}).settings}) {
            assert(explicit_backend.graphics.backend_override);
        }
        {
            std::ofstream explicit_false(path, std::ios::trunc);
            explicit_false << "version 1\nbackend_override off\n";
        }
        const auto false_marker = c4::load_settings(path);
        assert(!false_marker.graphics.backend_override);
        c4::save_settings(path, false_marker);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            assert(text.find("backend_override ") == std::string::npos);
        }
        c4::save_settings(path, saved);
    }
    {
        auto source_saved = saved;
        source_saved.source_profile = maximum_source;
        c4::save_settings(path, source_saved);
        assert(c4::load_settings(path).source_profile == maximum_source);
        assert(parse({}).settings.source_profile == maximum_source);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            for (const auto& control : source_controls)
                assert(text.find(std::string(control.key) + " " + std::to_string(control.maximum) + "\n") !=
                       std::string::npos);
        }
        for (const auto& control : source_controls) {
            auto expected = maximum_source;
            expected.*control.member = 0;
            const auto explicit_zero = parse({control.option, "0"}).settings;
            assert(explicit_zero.source_profile == expected);
            c4::save_settings(path, explicit_zero);
            assert(c4::load_settings(path).source_profile == expected);
            {
                std::ifstream config(path);
                const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
                const auto field = text.find(std::string(control.key) + " ");
                if (inferred_selector(control.member)) {
                    assert(field != std::string::npos);
                    assert(c4::source_selector_is_explicit(c4::load_settings(path), control.member));
                } else {
                    assert(field == std::string::npos);
                }
            }
            c4::save_settings(path, source_saved);
            auto invalid = source_saved;
            invalid.source_profile.*control.member = static_cast<std::uint8_t>(control.maximum + 1);
            rejects([&] { c4::save_settings(path, invalid); });
            assert(c4::load_settings(path).source_profile == maximum_source);
        }
        for (const char* preset : {"original", "enhanced", "ultra", "custom"})
            assert(parse({"--quality", preset}).settings.source_profile == maximum_source);
        assert(parse({"--renderer", "vulkan", "--rt-reflections", "on"}).settings.source_profile == maximum_source);
        assert(parse({"--bloom", "off"}).settings.source_profile == maximum_source);
        source_saved.source_profile = c4::assets::original_source_profile;
        c4::save_settings(path, source_saved);
        assert(c4::load_settings(path).source_profile == c4::assets::original_source_profile);
        {
            std::ifstream config(path);
            const std::string text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};
            for (const auto& control : source_controls)
                assert(text.find(std::string(control.key) + " ") == std::string::npos);
        }
        {
            std::ofstream explicit_zero(path, std::ios::trunc);
            explicit_zero << "version 1\n";
            for (const auto& control : source_controls) explicit_zero << control.key << " 0\n";
        }
        assert(c4::load_settings(path).source_profile == c4::assets::original_source_profile);
        c4::save_settings(path, saved);
    }
    saved.renderer = "vulkan";
    saved.rt_effects = 7;
    c4::save_settings(path, saved);
    assert(c4::load_settings(path).renderer == "vulkan" && c4::load_settings(path).rt_effects == 7);
    assert(parse({"--rt-shadows", "off"}).settings.rt_effects == 5);
    rejects([] { parse({"--renderer", "opengl"}); });
    assert(parse({"--renderer", "opengl", "--rt-reflections", "off", "--rt-shadows", "off", "--rt-gi", "off"})
               .settings.rt_effects == 0);
    saved.renderer = "opengl";
    rejects([&] { c4::save_settings(path, saved); });
    saved.renderer = "vulkan-rt";
    rejects([&] { c4::save_settings(path, saved); });
    assert(c4::load_settings(path).renderer == "vulkan");
    {
        std::ofstream old_config(path, std::ios::trunc);
        old_config << "version 1\nrenderer \"vulkan\"\n";
    }
    assert(parse({}).settings.rt_effects == 0);
    const auto old_graphics = c4::load_settings(path).graphics;
    assert(old_graphics.preset == quality::Preset::Original);
    assert_no_graphics_overrides(old_graphics);
    assert_no_graphics_overrides(parse({}).settings.graphics);
    assert(c4::load_settings(path).source_profile == c4::assets::original_source_profile);
    assert(parse({}).settings.source_profile == c4::assets::original_source_profile);
    {
        std::ofstream inconsistent_config(path, std::ios::trunc);
        inconsistent_config << "version 1\nrenderer \"opengl\"\nrt_effects 1\n";
    }
    rejects([] { parse({}); });
    assert(parse({"--renderer", "vulkan"}).settings.rt_effects == 1);

    for (const char* text : {"", "version 0\n", "version 1\nunknown 3\n",
                             "version 1\nwidth 320\nwidth 640\n", "width 640\n",
                             "version 1\nwidth 319\n", "version 1\nheight 4321\n",
                             "version 1\nframe_limit 1001\n", "version 1\nwidth +640\n",
                             "version 1\nwidth 640x\n", "version 1\nfullscreen true\n",
                             "version 1\nvsync maybe\n", "version 1\nrenderer \"vulkan-rt\"\n",
                             "version 1\ngame_dir unquoted\n", "version 1\ngame_dir \"unfinished",
                             "version 1\nframes 20\n", "version 1\nversion 1\n",
                             "version 1\nworld \"main.wmb\"\n", "version 1\naudio \"start.wav\"\n",
                             "version 1\ndiagnostics_json \"inspection.json\"\n",
                             "version 1\nanimation \"donus\"\n", "version 1\npercentage 25\n",
                             "version 1\naudio_loop on\n", "version 1\ninspect_audio \"start.wav\"\n",
                             "version 1\naudio_seconds 2\n", "version 1\nrt_effects 8\n",
                             "version 1\nrt_effects -1\n", "version 1\nrt_effects +1\n",
                             "version 1\nrt_effects 1x\n", "version 1\nrt_effects 0\nrt_effects 1\n"})
        corrupt(path, text);
    for (const char* field : {"inspection_requested on", "graphics_capabilities on",
                              "input_script \"drive.json\"", "inspect on", "source_frames 32"})
        corrupt(path, std::string("version 1\n") + field + "\n");
    for (const char* field : {"quality original", "msaa 2", "post_aa off", "ssao off",
                              "shadows low", "pbr off", "internal_hdr off", "bloom off",
                              "exposure_ev 0", "tone_map reinhard"})
        corrupt(path, std::string("version 1\n") + field + "\n" + field + "\n");
    for (const char* field : {"quality unknown", "quality Original", "quality \"ultra\"",
                              "msaa 0", "msaa 3", "msaa 16", "msaa +2", "msaa 2x",
                              "msaa 999999999999999999999999", "post_aa on", "post_aa FXAA",
                              "post_aa \"off\"", "ssao true", "ssao 1", "shadows medium",
                              "shadows HIGH", "shadows \"low\"", "pbr false", "internal_hdr ON",
                              "bloom 0", "exposure_ev -10.000001", "exposure_ev 10.000001",
                              "exposure_ev nan", "exposure_ev NaN", "exposure_ev inf",
                              "exposure_ev -inf", "exposure_ev 1e999", "exposure_ev 2.5x",
                              "exposure_ev +2.5", "exposure_ev 0x1p2", "exposure_ev .",
                              "exposure_ev \"0\"", "tone_map linear", "tone_map ACES",
                              "tone_map \"aces\""})
        corrupt(path, std::string("version 1\n") + field + "\n");
    corrupt(path, "version 1\nbackend_override on\nbackend_override off\n");
    for (const char* value : {"true", "false", "1", "0", "ON", "Off", "maybe", "\"on\""})
        corrupt(path, std::string("version 1\nbackend_override ") + value + "\n");
    corrupt(path, "version 1\nbackend_override\n");
    corrupt(path, "version 1\ntexture_filter original\ntexture_filter anisotropic\n");
    for (const char* value : {"linear", "on", "Original", "TRILINEAR", "\"original\""})
        corrupt(path, std::string("version 1\ntexture_filter ") + value + "\n");
    corrupt(path, "version 1\ntexture_filter\n");
    corrupt(path, "version 1\ndenoising off\ndenoising high\n");
    for (const char* value : {"on", "low", "medium", "HIGH", "Standard", "\"off\""})
        corrupt(path, std::string("version 1\ndenoising ") + value + "\n");
    corrupt(path, "version 1\ndenoising\n");
    for (const char* key : {"quality", "msaa", "post_aa", "ssao", "shadows", "pbr",
                            "internal_hdr", "bloom", "exposure_ev", "tone_map"})
        corrupt(path, std::string("version 1\n") + key + "\n");
    for (const auto& control : source_controls) {
        corrupt(path, std::string("version 1\n") + control.key + " 0\n" + control.key + " 1\n");
        corrupt(path, std::string("version 1\n") + control.key + " " +
                      std::to_string(control.maximum + 1) + "\n");
        corrupt(path, std::string("version 1\n") + control.key + "\n");
        for (const char* value : {"-1", "+1", "1.0", "1x", "\"1\"", "nan", "0x1",
                                  "9999999999999999999999999999999"})
            corrupt(path, std::string("version 1\n") + control.key + " " + value + "\n");
    }
    assert(parse({"--help"}).help);
    assert(parse({"--percentage", "nan", "--audio-loop", "--help"}).help);
    assert(parse({"--quality", "unknown", "--msaa", "3", "--exposure-ev", "nan", "--help"}).help);
    assert(parse({"--graphics-capabilities", "--input-script", "", "--inspect", "--help"}).help);
    assert(parse({"--diagnostics", "--graphics-capabilities", "--help"}).help);
    assert(parse({"--graphics-capabilities", "--diagnostics", "--help"}).help);
    assert(parse({"--diagnostics", "--input-script", "drive.json", "--help"}).help);
    assert(parse({"--input-script", "drive.json", "--diagnostics", "--help"}).help);
    assert(parse({"--source-atq", "nan", "--source-ano", "2", "--help"}).help);
    assert(parse({"--source-frames", "0", "--inspect", "--help"}).help);
    {
        // Validation/developer modes: combinations and persistence boundary.
        c4::save_settings(path, {});
        assert(!defaults.headless && defaults.self_test.empty() && defaults.record.empty());
        assert(defaults.replay.empty() && defaults.asset_tool.empty() && defaults.asset_tool_path.empty());
        const auto headless = parse({"--game-dir", "/g", "--headless", "--source-frames", "64"}).settings;
        assert(headless.headless && headless.source_frames == 64);
        rejects([] { parse({"--game-dir", "/g", "--headless"}); });
        rejects([] { parse({"--headless", "--source-frames", "8", "--frames", "8"}); });
        rejects([] { parse({"--headless", "--source-frames", "8", "--capture", "x.ppm"}); });
        rejects([] { parse({"--headless", "--inspect", "--source-frames", "8"}); });
        rejects([] { parse({"--headless", "--record", "r.input", "--source-frames", "8"}); });
        const auto self_test = parse({"--self-test", "report.json"}).settings;
        assert(self_test.headless && self_test.self_test == "report.json");
        rejects([] { parse({"--self-test", "r.json", "--source-frames", "8"}); });
        rejects([] { parse({"--self-test", "r.json", "--input-script", "a.input"}); });
        rejects([] { parse({"--self-test"}); });
        const auto soak = parse({"--soak", "soak.json", "--soak-restarts", "3", "--soak-menu-cycles", "0"}).settings;
        assert(soak.headless && soak.soak == "soak.json" && soak.soak_restarts == 3 && soak.soak_menu_cycles == 0);
        const auto soak_defaults = parse({"--soak", "soak.json"}).settings;
        assert(soak_defaults.soak_restarts == 50 && soak_defaults.soak_menu_cycles == 20);
        rejects([] { parse({"--soak-restarts", "3"}); });
        rejects([] { parse({"--soak", "s.json", "--soak-restarts", "-1"}); });
        rejects([] { parse({"--soak", "s.json", "--self-test", "r.json"}); });
        rejects([] { parse({"--soak", "s.json", "--source-frames", "8"}); });
        rejects([] { parse({"--soak", "s.json", "--input-script", "a.input"}); });
        for (const char* mode : {"validate-physics", "validate-animation", "validate-renderer", "benchmark"}) {
            const std::string flag = std::string("--") + mode;
            const auto parsed = parse({"--game-dir", "/g", flag.c_str()}).settings;
            assert(parsed.validation == mode && !parsed.headless);
            assert(c4::help_text().find(flag) != std::string_view::npos);
        }
        assert(parse({"--game-dir", "/g", "--validate-renderer", "--renderer", "vulkan"}).settings.renderer == "vulkan");
        rejects([] { parse({"--game-dir", "/g", "--validate-physics", "--validate-animation"}); });
        rejects([] { parse({"--game-dir", "/g", "--benchmark", "--source-frames", "8"}); });
        rejects([] { parse({"--game-dir", "/g", "--validate-renderer", "--frames", "8"}); });
        rejects([] { parse({"--game-dir", "/g", "--validate-physics", "--self-test", "r.json"}); });
        rejects([] { parse({"--game-dir", "/g", "--validate-animation", "--input-script", "a.input"}); });
        rejects([] { parse({"--game-dir", "/g", "--benchmark", "--capture", "x.ppm"}); });
        assert(parse({"--headless", "--replay", "a.input"}).settings.replay == "a.input");
        rejects([] { parse({"--replay", "a.input", "--input-script", "b.input"}); });
        rejects([] { parse({"--record", "a.input", "--replay", "b.input"}); });
        rejects([] { parse({"--record", "a.input", "--inspect"}); });
        assert(parse({"--record", "a.input"}).settings.record == "a.input");
        const auto listing = parse({"--game-dir", "/g", "--list-assets"}).settings;
        assert(listing.asset_tool == "list-assets" && listing.asset_tool_path.empty());
        const auto skeleton = parse({"--game-dir", "/g", "--dump-skeleton", "a.rc4::b.mdl"}).settings;
        assert(skeleton.asset_tool == "dump-skeleton" && skeleton.asset_tool_path == "a.rc4::b.mdl");
        rejects([] { parse({"--game-dir", "/g", "--list-assets", "--validate-assets"}); });
        rejects([] { parse({"--game-dir", "/g", "--inspect-asset"}); });
        rejects([] { parse({"--game-dir", "/g", "--validate-assets", "--headless"}); });
        rejects([] { parse({"--game-dir", "/g", "--dump-scene", "--source-frames", "4"}); });
        rejects([] { parse({"--validate-assets"}); });
        assert(c4::help_text().find("--self-test FILE.json") != std::string_view::npos);
        assert(c4::help_text().find("--validate-assets") != std::string_view::npos);
        Directory persisted;
        const auto saved = persisted.path / "runtime.conf";
        c4::save_settings(saved, parse({"--game-dir", "/g", "--headless", "--source-frames", "8"}).settings);
        const auto loaded = c4::load_settings(saved);
        assert(!loaded.headless && loaded.self_test.empty() && loaded.asset_tool.empty());
    }
    {
        Environment invalid("XDG_CONFIG_HOME", "relative");
        rejects([] { c4::config_path(); });
        assert(parse({"--help"}).help);
    }
    {
        Environment home("HOME", directory.path.c_str());
        ::unsetenv("XDG_CONFIG_HOME");
        assert(c4::config_path() == directory.path / ".config/citroen-c4-robot/runtime.conf");
        Environment empty("XDG_CONFIG_HOME", "");
        assert(c4::config_path() == directory.path / ".config/citroen-c4-robot/runtime.conf");
    }
}
