#include "settings.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <cerrno>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace c4 {
namespace {

using namespace rendering::quality;
using assets::SourceProfile;

constexpr auto graphics_options = std::to_array<std::pair<std::string_view, std::string_view>>({
    {"--msaa", "msaa"}, {"--post-aa", "post_aa"}, {"--ssao", "ssao"},
    {"--shadows", "shadows"}, {"--pbr", "pbr"}, {"--internal-hdr", "internal_hdr"},
    {"--bloom", "bloom"}, {"--exposure-ev", "exposure_ev"}, {"--tone-map", "tone_map"},
    {"--texture-filter", "texture_filter"}, {"--denoising", "denoising"},
    {"--soft-particles", "soft_particles"}, {"--particle-glow", "particle_glow"},
    {"--particle-smoothing", "particle_smoothing"},
    {"--sharpen", "sharpen"}, {"--dof", "dof"},
    {"--taa", "taa"}, {"--render-scale", "render_scale"}, {"--motion-blur", "motion_blur"},
    {"--vehicle-shadows", "vehicle_shadows"}, {"--soft-shadows", "soft_shadows"},
    {"--enhanced-water", "enhanced_water"}, {"--atmosphere", "atmosphere"}, {"--hdr-sky", "hdr_sky"},
    {"--rt-resolution-scale", "rt_resolution_scale"}, {"--rt-ray-budget", "rt_ray_budget"},
    {"--fresnel-reflections", "fresnel_reflections"}, {"--specular-aa", "specular_aa"},
    {"--environment-reflections", "environment_reflections"}
});

struct SourceOption {
    std::string_view flag, key;
    std::uint8_t SourceProfile::* member;
    unsigned maximum;
};
constexpr std::array<SourceOption, 7> source_options{{
    {"--source-atq", "source_atq", &assets::SourceProfile::atq, 2},
    {"--source-mtq", "source_mtq", &assets::SourceProfile::mtq, 2},
    {"--source-stq", "source_stq", &assets::SourceProfile::stq, 3},
    {"--source-cgm", "source_cgm", &assets::SourceProfile::cgm, 3},
    {"--source-shq", "source_shq", &assets::SourceProfile::shq, 2},
    {"--source-ano", "source_ano", &assets::SourceProfile::ano, 1},
    {"--source-bloom", "source_bloom", &assets::SourceProfile::bloom, 1}
}};

constexpr std::array<std::string_view, input_action_count> binding_keys{
    "bind_accelerate", "bind_brake", "bind_left", "bind_right",
    "bind_transform", "bind_jump", "bind_handbrake", "bind_camera"};

[[noreturn]] void invalid(std::string_view field, std::string_view reason) {
    throw std::runtime_error(std::string(field) + ": " + std::string(reason));
}

template<class T>
T checked_range(T value, T minimum, T maximum, std::string_view field) {
    if (value < minimum || value > maximum)
        invalid(field, "expected an integer in " + std::to_string(minimum) + ".." + std::to_string(maximum));
    return value;
}

template<class T>
T number(std::string_view value, T minimum, T maximum, std::string_view field) {
    if (value.empty()) invalid(field, "expected a nonempty integer");
    T result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        invalid(field, "expected an integer in " + std::to_string(minimum) + ".." + std::to_string(maximum));
    return checked_range(result, minimum, maximum, field);
}

void source_option(Settings& settings, std::string_view key, std::string_view value) {
    for (const auto& option : source_options) {
        if (key != option.key) continue;
        settings.source_profile.*option.member =
            static_cast<std::uint8_t>(number<unsigned>(value, 0, option.maximum, key));
        if (auto* flag = source_selector_explicit(settings, option.member)) *flag = true;
        return;
    }
    invalid(key, "unknown original source selector");
}

double decimal(std::string_view value, double minimum, double maximum, std::string_view field) {
    if (value.empty()) invalid(field, "expected a nonempty decimal");
    double result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result,
                                        std::chars_format::general);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()
        || !std::isfinite(result) || result < minimum || result > maximum)
        invalid(field, "expected a finite decimal in " + std::to_string(minimum) + ".." + std::to_string(maximum));
    return result;
}

void material_name(std::string_view name) {
    if (name.empty()) invalid("material_override", "expected a nonempty exact material name");
    for (const unsigned char byte : name)
        if (byte < 32 || byte == 127 || byte == '=')
            invalid("material_override", "material name contains a control byte or '=' delimiter");
}

void material_override(GraphicSettings& graphics, std::string_view value, bool replace) {
    const auto separator = value.find('=');
    if (separator == std::string_view::npos)
        invalid("material_override", "expected NAME=metallic,roughness[,reflectivity]");
    const auto name = value.substr(0, separator);
    material_name(name);
    value.remove_prefix(separator + 1);
    const auto comma = value.find(',');
    if (comma == std::string_view::npos)
        invalid("material_override", "expected metallic,roughness[,reflectivity]");
    ModernMaterialOverride material;
    material.material_name = name;
    material.metallic = static_cast<float>(decimal(value.substr(0, comma), 0, 1, "material_override"));
    value.remove_prefix(comma + 1);
    const auto reflectivity = value.find(',');
    material.roughness = static_cast<float>(decimal(value.substr(0, reflectivity), 0, 1, "material_override"));
    if (reflectivity != std::string_view::npos)
        material.reflectivity = static_cast<float>(decimal(value.substr(reflectivity + 1), 0, 1, "material_override"));
    for (auto& existing : graphics.material_overrides) {
        if (existing.material_name != material.material_name) continue;
        if (!replace) invalid("material_override", "duplicate exact material name");
        existing = std::move(material);
        return;
    }
    graphics.material_overrides.push_back(std::move(material));
}

void material_scalar(float value) {
    if (!std::isfinite(value) || value < 0 || value > 1)
        invalid("material_override", "expected a finite decimal in 0..1");
}

bool toggle(std::string_view value, std::string_view field) {
    if (value == "on") return true;
    if (value == "off") return false;
    invalid(field, "expected on or off");
}

FrameInterpolation frame_interpolation(std::string_view value, std::string_view field) {
    if (value == "auto") return FrameInterpolation::Auto;
    if (value == "off") return FrameInterpolation::Off;
    if (value == "on") return FrameInterpolation::On;
    invalid(field, "expected auto, off or on");
}

std::string_view frame_interpolation_name(FrameInterpolation mode) {
    return mode == FrameInterpolation::On ? "on" : mode == FrameInterpolation::Off ? "off" : "auto";
}

HudLayout hud_layout(std::string_view value, std::string_view field) {
    if (value == "auto") return HudLayout::Auto;
    if (value == "centered") return HudLayout::Centered;
    if (value == "edges") return HudLayout::Edges;
    invalid(field, "expected auto, centered or edges");
}

PackMode pack_mode(std::string_view value, std::string_view field) {
    if (value == "auto") return PackMode::Auto;
    if (value == "off") return PackMode::Off;
    if (value == "on") return PackMode::On;
    invalid(field, "expected auto, off or on");
}

std::string_view pack_mode_name(PackMode mode) {
    return mode == PackMode::On ? "on" : mode == PackMode::Off ? "off" : "auto";
}

void renderer(std::string_view value) {
    if (value != "opengl" && value != "vulkan") invalid("renderer", "expected opengl or vulkan");
}

Preset preset(std::string_view value, std::string_view field) {
    if (value == "original") return Preset::Original;
    if (value == "enhanced") return Preset::Enhanced;
    if (value == "ultra") return Preset::Ultra;
    if (value == "custom") return Preset::Custom;
    invalid(field, "expected original, enhanced, ultra or custom");
}

void graphic_option(GraphicSettings& graphics, std::string_view key, std::string_view value) {
    if (key == "quality") graphics.preset = preset(value, key);
    else if (key == "msaa") {
        const auto samples = number<unsigned>(value, 1, 8, key);
        if (samples != 1 && samples != 2 && samples != 4 && samples != 8)
            invalid(key, "expected 1, 2, 4 or 8");
        graphics.samples = samples;
    } else if (key == "post_aa") {
        if (value == "off") graphics.post_aa = PostAA::Off;
        else if (value == "fxaa") graphics.post_aa = PostAA::Fxaa;
        else invalid(key, "expected off or fxaa");
    } else if (key == "ssao") graphics.ssao = toggle(value, key);
    else if (key == "shadows") {
        if (value == "off") graphics.shadows = ShadowQuality::Off;
        else if (value == "low") graphics.shadows = ShadowQuality::Low;
        else if (value == "high") graphics.shadows = ShadowQuality::High;
        else invalid(key, "expected off, low or high");
    } else if (key == "pbr") graphics.pbr = toggle(value, key);
    else if (key == "internal_hdr") graphics.internal_hdr = toggle(value, key);
    else if (key == "bloom") graphics.bloom = toggle(value, key);
    else if (key == "soft_particles") graphics.soft_particles = toggle(value, key);
    else if (key == "particle_glow") graphics.particle_glow = toggle(value, key);
    else if (key == "particle_smoothing") graphics.particle_smoothing = toggle(value, key);
    else if (key == "vehicle_shadows") graphics.vehicle_shadows = toggle(value, key);
    else if (key == "soft_shadows") graphics.soft_shadows = toggle(value, key);
    else if (key == "enhanced_water") graphics.enhanced_water = toggle(value, key);
    else if (key == "atmosphere") graphics.atmosphere = toggle(value, key);
    else if (key == "hdr_sky") graphics.hdr_sky = toggle(value, key);
    else if (key == "sharpen") graphics.sharpen = number<unsigned>(value, 0, 100, key);
    else if (key == "rt_resolution_scale") {
        graphics.rt_resolution_scale = number<unsigned>(value, 50, 100, key);
        if (!rendering::quality::valid_rt_resolution_scale(*graphics.rt_resolution_scale)) invalid(key, "expected 50, 75 or 100 percent");
    }
    else if (key == "rt_ray_budget") graphics.rt_ray_budget = number<unsigned>(value, 1, 8, key);
    else if (key == "fresnel_reflections") graphics.fresnel_reflections = toggle(value, key);
    else if (key == "environment_reflections") graphics.environment_reflections = toggle(value, key);
    else if (key == "specular_aa") graphics.specular_aa = toggle(value, key);
    else if (key == "dof") graphics.depth_of_field = toggle(value, key);
    else if (key == "taa") graphics.taa = toggle(value, key);
    else if (key == "motion_blur") graphics.motion_blur = toggle(value, key);
    else if (key == "render_scale") graphics.render_scale = number<unsigned>(value, 50, 100, key);
    else if (key == "exposure_ev") graphics.exposure_ev = static_cast<float>(decimal(value, -10.0, 10.0, key));
    else if (key == "tone_map") {
        if (value == "reinhard") graphics.tone_mapping = ToneMapping::Reinhard;
        else if (value == "aces") graphics.tone_mapping = ToneMapping::Aces;
        else if (value == "neutral") graphics.tone_mapping = ToneMapping::Neutral;
        else invalid(key, "expected reinhard, aces or neutral");
    } else if (key == "texture_filter") {
        if (value == "original") graphics.texture_filtering = TextureFiltering::Original;
        else if (value == "trilinear") graphics.texture_filtering = TextureFiltering::Trilinear;
        else if (value == "anisotropic") graphics.texture_filtering = TextureFiltering::Anisotropic;
        else invalid(key, "expected original, trilinear or anisotropic");
    } else if (key == "denoising") {
        if (value == "off") graphics.denoising = Denoising::Off;
        else if (value == "standard") graphics.denoising = Denoising::Standard;
        else if (value == "high") graphics.denoising = Denoising::High;
        else invalid(key, "expected off, standard or high");
    } else invalid(key, "unknown graphics field");
}

void validate_graphics(const GraphicSettings& graphics) {
    if (static_cast<unsigned>(graphics.preset) > static_cast<unsigned>(Preset::Custom))
        invalid("quality", "invalid preset");
    if (graphics.samples && *graphics.samples != 1 && *graphics.samples != 2
        && *graphics.samples != 4 && *graphics.samples != 8)
        invalid("msaa", "expected 1, 2, 4 or 8");
    if (graphics.post_aa && static_cast<unsigned>(*graphics.post_aa) > static_cast<unsigned>(PostAA::Fxaa))
        invalid("post_aa", "invalid post antialiasing");
    if (graphics.shadows && static_cast<unsigned>(*graphics.shadows) > static_cast<unsigned>(ShadowQuality::High))
        invalid("shadows", "invalid shadow quality");
    if (graphics.tone_mapping && static_cast<unsigned>(*graphics.tone_mapping) > static_cast<unsigned>(ToneMapping::Neutral))
        invalid("tone_map", "invalid tone mapping");
    if (graphics.texture_filtering
        && static_cast<unsigned>(*graphics.texture_filtering) > static_cast<unsigned>(TextureFiltering::Anisotropic))
        invalid("texture_filter", "invalid texture filtering");
    if (graphics.denoising && static_cast<unsigned>(*graphics.denoising) > static_cast<unsigned>(Denoising::High))
        invalid("denoising", "invalid denoising quality");
    if (graphics.sharpen && *graphics.sharpen > 100)
        invalid("sharpen", "expected 0..100 percent");
    if (graphics.render_scale && (*graphics.render_scale < 50 || *graphics.render_scale > 100))
        invalid("render_scale", "expected 50..100 percent");
    if (graphics.rt_resolution_scale && !rendering::quality::valid_rt_resolution_scale(*graphics.rt_resolution_scale))
        invalid("rt_resolution_scale", "expected 50, 75 or 100 percent");
    if (graphics.rt_ray_budget && (*graphics.rt_ray_budget < 1 || *graphics.rt_ray_budget > 8))
        invalid("rt_ray_budget", "expected 1..8 rays per pixel");
    if (graphics.exposure_ev && (!std::isfinite(*graphics.exposure_ev)
        || *graphics.exposure_ev < -10.0f || *graphics.exposure_ev > 10.0f))
        invalid("exposure_ev", "expected a finite decimal in -10..10");
    for (std::size_t i = 0; i < graphics.material_overrides.size(); ++i) {
        const auto& material = graphics.material_overrides[i];
        material_name(material.material_name);
        material_scalar(material.metallic);
        material_scalar(material.roughness);
        if (material.reflectivity) material_scalar(*material.reflectivity);
        for (std::size_t previous = 0; previous < i; ++previous)
            if (graphics.material_overrides[previous].material_name == material.material_name)
                invalid("material_override", "duplicate exact material name");
    }
}

void path_string(std::string_view value, std::string_view field) {
    if (value.find('\0') != std::string_view::npos) invalid(field, "path contains a NUL byte");
}

std::string quoted_value(std::istream& input, std::string_view field) {
    input >> std::ws;
    if (input.peek() != '"') invalid(field, "expected a quoted string");
    std::string value;
    if (!(input >> std::quoted(value))) invalid(field, "unterminated quoted string");
    const auto next = input.peek();
    if (next != std::char_traits<char>::eof() && !std::isspace(static_cast<unsigned char>(next)))
        invalid(field, "expected whitespace after quoted string");
    return value;
}

void language(std::string_view value) {
    if (value != "en" && value != "tr") invalid("language", "expected en or tr");
}

void validate_persistent(const Settings& settings) {
    renderer(settings.renderer);
    language(settings.language);
    if (static_cast<unsigned>(settings.fullscreen_mode) > static_cast<unsigned>(FullscreenMode::Exclusive))
        invalid("fullscreen_mode", "expected borderless or exclusive");
    checked_range(settings.refresh_rate, 0, 1000, "refresh_rate");
    checked_range(settings.music_volume, 0, 100, "music_volume");
    checked_range(settings.effects_volume, 0, 100, "effects_volume");
    checked_range(settings.gamepad_deadzone, 5, 90, "gamepad_deadzone");
    if (const auto error = key_bindings_error(settings.key_bindings); !error.empty())
        invalid("key bindings", error);
    path_string(settings.ui_pack.native(), "ui_pack");
    path_string(settings.world_texture_pack.native(), "world_texture_pack");
    if (static_cast<unsigned>(settings.world_texture_pack_enabled) > static_cast<unsigned>(PackMode::On))
        invalid("world_texture_pack_enabled", "expected auto, off or on");
    if (static_cast<unsigned>(settings.ui_pack_mode) > static_cast<unsigned>(PackMode::On))
        invalid("ui_pack_mode", "expected auto, off or on");
    if (static_cast<unsigned>(settings.hud_layout) > static_cast<unsigned>(HudLayout::Edges))
        invalid("hud_layout", "expected auto, centered or edges");
    checked_range(settings.rt_effects, std::uint32_t{0}, std::uint32_t{7}, "rt_effects");
    if (settings.rt_effects && settings.renderer != "vulkan")
        invalid("rt_effects", "ray-tracing effects require renderer vulkan");
    checked_range(settings.width, 320, 7680, "width");
    checked_range(settings.height, 240, 4320, "height");
    checked_range(settings.frame_limit, 0, 1000, "frame_limit");
    path_string(settings.game_dir.native(), "game_dir");
    validate_graphics(settings.graphics);
    if (!assets::valid_source_profile(settings.source_profile))
        invalid("source_profile", "original source selectors exceed recovered bounds");
}

[[noreturn]] void file_error(std::string_view operation, const std::filesystem::path& path, int error) {
    throw std::system_error(error, std::generic_category(), std::string(operation) + " " + path.string());
}

struct TemporaryFile {
    std::string name;
    int descriptor = -1;

    explicit TemporaryFile(const std::filesystem::path& destination)
        : name(destination.string() + ".tmp.XXXXXX") {
        descriptor = ::mkstemp(name.data());
        if (descriptor < 0) file_error("create temporary config for", destination, errno);
    }
    ~TemporaryFile() {
        if (descriptor >= 0) ::close(descriptor);
        if (!name.empty()) ::unlink(name.c_str());
    }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;
};

} // namespace

assets::SourceProfile effective_source_profile(const Settings& settings) {
    auto profile = settings.source_profile;
    if (settings.graphics.preset == rendering::quality::Preset::Enhanced ||
        settings.graphics.preset == rendering::quality::Preset::Ultra) {
        // The game's own 4x texture tiers. MTQ2 also doubles the original particle budget
        // and so changes effect randomness (C4.wdl:304-305), never vehicle state.
        if (!settings.source_atq_explicit) profile.atq = 2;
        if (!settings.source_mtq_explicit) profile.mtq = 2;
        if (!settings.source_cgm_explicit) profile.cgm = 3;
        if (!settings.source_stq_explicit)
            profile.stq = settings.graphics.preset == rendering::quality::Preset::Ultra ? 3 : 2;
    }
    return profile;
}

bool* source_selector_explicit(Settings& settings, std::uint8_t assets::SourceProfile::* member) noexcept {
    if (member == &SourceProfile::atq) return &settings.source_atq_explicit;
    if (member == &SourceProfile::mtq) return &settings.source_mtq_explicit;
    if (member == &SourceProfile::stq) return &settings.source_stq_explicit;
    if (member == &SourceProfile::cgm) return &settings.source_cgm_explicit;
    return nullptr;
}

bool source_selector_is_explicit(const Settings& settings, std::uint8_t assets::SourceProfile::* member) noexcept {
    const auto* flag = source_selector_explicit(const_cast<Settings&>(settings), member);
    return flag && *flag;
}

bool source_profile_requires_restart(const Settings& active, const Settings& requested,
                                     const assets::SourceProfile& loaded) {
    // Modern preset changes apply to rendering now, and source defaults on the next world load.
    const bool changed = requested.source_profile != active.source_profile ||
                         requested.source_cgm_explicit != active.source_cgm_explicit ||
                         requested.source_stq_explicit != active.source_stq_explicit ||
                         requested.source_atq_explicit != active.source_atq_explicit ||
                         requested.source_mtq_explicit != active.source_mtq_explicit;
    return changed && effective_source_profile(requested) != loaded;
}

bool frame_interpolation_enabled(const Settings& settings) noexcept {
    if (settings.frame_interpolation != FrameInterpolation::Auto)
        return settings.frame_interpolation == FrameInterpolation::On;
    // The quality base, not the Custom label a renderer pick or single override produces.
    return settings.graphics.preset != Preset::Original;
}

bool hud_edges_enabled(const Settings& settings) noexcept {
    if (settings.hud_layout != HudLayout::Auto) return settings.hud_layout == HudLayout::Edges;
    return settings.graphics.preset != Preset::Original;
}

std::string_view hud_layout_name(HudLayout layout) noexcept {
    return layout == HudLayout::Edges ? "edges" : layout == HudLayout::Centered ? "centered" : "auto";
}

void copy_live_settings(Settings& to, const Settings& from) {
    to.language = from.language;
    to.music_volume = from.music_volume;
    to.effects_volume = from.effects_volume;
    to.key_bindings = from.key_bindings;
    to.gamepad = from.gamepad;
    to.gamepad_deadzone = from.gamepad_deadzone;
    to.vibration = from.vibration;
    to.frame_interpolation = from.frame_interpolation;
    to.hud_layout = from.hud_layout;
    to.ui_pack = from.ui_pack;
    to.ui_pack_mode = from.ui_pack_mode;
    to.world_texture_pack = from.world_texture_pack;
    to.world_texture_pack_enabled = from.world_texture_pack_enabled;
}

void copy_display_settings(Settings& to, const Settings& from) {
    to.width = from.width;
    to.height = from.height;
    to.fullscreen = from.fullscreen;
    to.fullscreen_mode = from.fullscreen_mode;
    to.refresh_rate = from.refresh_rate;
}

bool display_settings_differ(const Settings& a, const Settings& b) noexcept {
    return a.width != b.width || a.height != b.height || a.fullscreen != b.fullscreen ||
           a.fullscreen_mode != b.fullscreen_mode || a.refresh_rate != b.refresh_rate;
}

std::string_view key_bindings_error(const KeyBindings& bindings) noexcept {
    for (std::size_t action = 0; action < bindings.size(); ++action) {
        const auto key = bindings[action];
        // HID keyboard page: 4 (A) .. 231 (Right GUI); Enter/Escape/Tab/F1 are menu and help keys.
        if (key < 4 || key > 231) return "binding is not a keyboard key";
        if (key == 40 || key == 41 || key == 43 || key == 58 || key == 88)
            return "Enter, Escape, Tab and F1 are reserved";
        // Arrow keys always drive (79 Right, 80 Left, 81 Down, 82 Up); only their own action may name them.
        if (key >= 79 && key <= 82 && original_key_bindings[action] != key)
            return "arrow keys always keep their original driving action";
        for (std::size_t other = 0; other < action; ++other)
            if (bindings[other] == key) return "a key may control only one action";
    }
    return {};
}

bool pack_enabled(PackMode mode, const Settings& settings) noexcept {
    return mode == PackMode::Auto ? settings.graphics.preset != Preset::Original : mode == PackMode::On;
}

std::filesystem::path current_executable() {
    std::error_code error;
    auto path = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::filesystem::path{} : path;
}

std::optional<std::filesystem::path> bundled_pack_directory(const std::filesystem::path& executable,
                                                            std::string_view kind) {
    if (executable.empty()) return std::nullopt;
    const auto prefix = executable.parent_path().parent_path();
    std::error_code error;
    auto installed = prefix / "share/citroen-c4-robot/enhanced" / kind;
    if (std::filesystem::is_regular_file(installed / "manifest.json", error)) return installed;
    // c4-updater keeps versions/V byte-exact to the signed payload; its packs live in ROOT/enhanced/V. Every
    // component must be the real directory c4-updater verified: a symlink there is never followed.
    if (prefix.parent_path().filename() == "versions") {
        const auto enhanced = prefix.parent_path().parent_path() / "enhanced";
        auto managed = enhanced / prefix.filename() / kind;
        const auto is = [&error](const std::filesystem::path& path, std::filesystem::file_type type) {
            return std::filesystem::symlink_status(path, error).type() == type;
        };
        using std::filesystem::file_type;
        if (is(enhanced, file_type::directory) && is(managed.parent_path(), file_type::directory) &&
            is(managed, file_type::directory) && is(managed / "manifest.json", file_type::regular))
            return managed;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> selected_ui_pack(const Settings& settings) {
    if (const char* environment = std::getenv("C4_UI_PACK"); environment && *environment)
        return std::filesystem::path(environment);
    if (!pack_enabled(settings.ui_pack_mode, settings)) return std::nullopt;
    if (!settings.ui_pack.empty()) return settings.ui_pack;
    return bundled_pack_directory(current_executable(), "ui");
}

std::optional<std::filesystem::path> selected_world_texture_pack(const Settings& settings) {
    if (!pack_enabled(settings.world_texture_pack_enabled, settings)) return std::nullopt;
    if (const char* environment = std::getenv("C4_WORLD_TEXTURE_PACK"); environment && *environment)
        return std::filesystem::path(environment);
    if (!settings.world_texture_pack.empty()) return settings.world_texture_pack;
    return bundled_pack_directory(current_executable(), "world");
}

Settings load_settings(const std::filesystem::path& path) {
    path_string(path.native(), "config path");
    errno = 0;
    std::ifstream input(path);
    if (!input.is_open()) {
        const int error = errno;
        if (error == ENOENT) return {};
        file_error("open config", path, error ? error : EIO);
    }
    Settings settings;
    // Keys from index version2_first (version3_first) on exist only in version 2 (3) files; older files
    // upgrade to defaults.
    constexpr std::size_t version2_first = 29;
    constexpr auto keys = std::to_array<std::string_view>({
        "version", "game_dir", "renderer", "width", "height", "fullscreen", "vsync", "frame_limit", "rt_effects",
        "quality", "msaa", "post_aa", "ssao", "shadows", "pbr", "internal_hdr", "bloom", "exposure_ev", "tone_map",
        "backend_override", "texture_filter", "denoising",
        "source_atq", "source_mtq", "source_stq", "source_cgm", "source_shq", "source_ano", "source_bloom",
        "fullscreen_mode", "refresh_rate", "language", "music_volume", "effects_volume",
        "gamepad", "gamepad_deadzone", "vibration", "ui_pack", "ui_pack_enabled", "bind_accelerate",
        "bind_brake", "bind_left", "bind_right", "bind_transform", "bind_jump", "bind_handbrake", "bind_camera",
        "frame_interpolation", "soft_particles", "particle_glow", "particle_smoothing",
        "world_texture_pack", "world_texture_pack_enabled", "sharpen", "dof", "hud_layout",
        "vehicle_shadows", "soft_shadows", "enhanced_water", "atmosphere", "hdr_sky",
        "rt_resolution_scale", "rt_ray_budget", "fresnel_reflections", "specular_aa",
        "taa", "render_scale", "motion_blur", "environment_reflections",
        "ui_pack_mode"
    });
    constexpr std::size_t version3_first = keys.size() - 1;
    std::optional<bool> ui_pack_enabled; // Schema 2 gate of ui_pack, folded into ui_pack_mode below.
    std::bitset<keys.size()> seen;
    int version = 0;
    std::string key;
    // Unknown fields are fatal in a file of this or an older schema. A newer schema only adds fields
    // (runtime_conf.hpp), so its unknown fields are skipped and kept verbatim: key to end of line.
    std::vector<std::string> future_keys;
    try {
        while (input >> key) {
            if (key == "material_override") {
                material_override(settings.graphics, quoted_value(input, key), false);
                continue;
            }
            std::size_t index = 0;
            while (index < keys.size() && keys[index] != key) ++index;
            if (index == keys.size()) {
                const auto field_char = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; };
                if ((seen.test(0) && version <= settings_version) || key[0] < 'a' || key[0] > 'z' ||
                    !std::all_of(key.begin(), key.end(), field_char))
                    invalid(key, "unknown config field");
                if (std::find(future_keys.begin(), future_keys.end(), key) != future_keys.end())
                    invalid(key, "duplicate config field");
                std::string rest;
                std::getline(input, rest);
                if (rest.find_first_not_of(" \t\r") == std::string::npos) invalid(key, "missing config value");
                future_keys.push_back(key);
                settings.future_fields.append(key).append(rest) += '\n';
                continue;
            }
            if (seen.test(index)) invalid(key, "duplicate config field");
            seen.set(index);
            if (key == "game_dir" || key == "ui_pack" || key == "world_texture_pack") {
                const auto value = quoted_value(input, key);
                path_string(value, key);
                (key == "game_dir" ? settings.game_dir : key == "ui_pack" ? settings.ui_pack
                                                                          : settings.world_texture_pack) = value;
            } else if (key == "renderer") {
                const auto value = quoted_value(input, key);
                renderer(value);
                settings.renderer = value;
            } else {
                std::string value;
                if (!(input >> value)) invalid(key, "missing config value");
                if (key == "version") version = number<int>(value, 1, 999, key);
                else if (key == "width") settings.width = number<int>(value, 320, 7680, key);
                else if (key == "fullscreen_mode") {
                    if (value == "borderless") settings.fullscreen_mode = FullscreenMode::Borderless;
                    else if (value == "exclusive") settings.fullscreen_mode = FullscreenMode::Exclusive;
                    else invalid(key, "expected borderless or exclusive");
                } else if (key == "refresh_rate") settings.refresh_rate = number<int>(value, 0, 1000, key);
                else if (key == "language") { language(value); settings.language = value; }
                else if (key == "music_volume") settings.music_volume = number<int>(value, 0, 100, key);
                else if (key == "effects_volume") settings.effects_volume = number<int>(value, 0, 100, key);
                else if (key == "gamepad") settings.gamepad = toggle(value, key);
                else if (key == "gamepad_deadzone") settings.gamepad_deadzone = number<int>(value, 5, 90, key);
                else if (key == "vibration") settings.vibration = toggle(value, key);
                else if (key == "frame_interpolation") settings.frame_interpolation = frame_interpolation(value, key);
                else if (key == "hud_layout") settings.hud_layout = hud_layout(value, key);
                else if (key == "ui_pack_enabled") ui_pack_enabled = toggle(value, key);
                else if (key == "ui_pack_mode") settings.ui_pack_mode = pack_mode(value, key);
                else if (key == "world_texture_pack_enabled")
                    settings.world_texture_pack_enabled = pack_mode(value, key);
                else if (key.starts_with("bind_")) {
                    const auto action = static_cast<std::size_t>(
                        std::find(binding_keys.begin(), binding_keys.end(), key) - binding_keys.begin());
                    settings.key_bindings.at(action) = number<std::uint16_t>(value, 4, 231, key);
                }
                else if (key == "height") settings.height = number<int>(value, 240, 4320, key);
                else if (key == "fullscreen") settings.fullscreen = toggle(value, key);
                else if (key == "vsync") settings.vsync = toggle(value, key);
                else if (key == "frame_limit") settings.frame_limit = number<int>(value, 0, 1000, key);
                else if (key == "rt_effects") settings.rt_effects = number<std::uint32_t>(value, 0, 7, key);
                else if (key == "backend_override") settings.graphics.backend_override = toggle(value, key);
                else if (key.starts_with("source_")) source_option(settings, key, value);
                else graphic_option(settings.graphics, key, value);
            }
        }
        if (input.bad() || !input.eof()) invalid("config", "read failure");
        if (!seen.test(0)) invalid("version", "missing config version");
        if (version <= settings_version && !future_keys.empty()) invalid(future_keys.front(), "unknown config field");
        if (version > settings_version) settings.future_version = version;
        if (version == 1 && (seen >> version2_first).any())
            invalid("version", "version 1 config contains version 2 fields");
        if (version <= 2 && (seen >> version3_first).any())
            invalid("version", "version 2 config contains version 3 fields");
        // save_settings keeps the schema 2 gate in step with ui_pack_mode (ui_pack_enabled off exactly when Off).
        // When they disagree, or ui_pack_mode is missing, 0.1.5 edited the gate last (it keeps ui_pack_mode verbatim
        // as a newer-schema field) and its choice wins: off stays off, an enabled configured pack applies in every
        // preset as it did there, and anything else follows the preset.
        const bool gate = ui_pack_enabled.value_or(true);
        if (!seen.test(version3_first) || gate == (settings.ui_pack_mode == PackMode::Off)) {
            settings.ui_pack_mode = !gate ? PackMode::Off : !settings.ui_pack.empty() ? PackMode::On : PackMode::Auto;
        }
        if (const auto error = key_bindings_error(settings.key_bindings); !error.empty())
            invalid("key bindings", error);
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(path.string() + ": " + error.what());
    }
    return settings;
}

void save_settings(const std::filesystem::path& path, const Settings& settings) {
    validate_persistent(settings);
    path_string(path.native(), "config path");
    std::ostringstream output;
    const int version = std::max(settings_version, settings.future_version);
    output << "version " << version << '\n'
           << "game_dir " << std::quoted(settings.game_dir.string()) << '\n'
           << "renderer " << std::quoted(settings.renderer) << '\n'
           << "width " << settings.width << '\n'
           << "height " << settings.height << '\n'
           << "fullscreen " << (settings.fullscreen ? "on" : "off") << '\n'
           << "vsync " << (settings.vsync ? "on" : "off") << '\n'
           << "frame_limit " << settings.frame_limit << '\n'
           << "rt_effects " << settings.rt_effects << '\n';
    const auto& graphics = settings.graphics;
    output << "quality " << preset_name(graphics.preset) << '\n';
    if (graphics.backend_override) output << "backend_override on\n";
    if (graphics.samples) output << "msaa " << *graphics.samples << '\n';
    if (graphics.post_aa) output << "post_aa " << post_aa_name(*graphics.post_aa) << '\n';
    if (graphics.ssao) output << "ssao " << (*graphics.ssao ? "on" : "off") << '\n';
    if (graphics.shadows) output << "shadows " << shadow_quality_name(*graphics.shadows) << '\n';
    if (graphics.pbr) output << "pbr " << (*graphics.pbr ? "on" : "off") << '\n';
    if (graphics.internal_hdr) output << "internal_hdr " << (*graphics.internal_hdr ? "on" : "off") << '\n';
    if (graphics.bloom) output << "bloom " << (*graphics.bloom ? "on" : "off") << '\n';
    if (graphics.soft_particles) output << "soft_particles " << (*graphics.soft_particles ? "on" : "off") << '\n';
    if (graphics.particle_glow) output << "particle_glow " << (*graphics.particle_glow ? "on" : "off") << '\n';
    if (graphics.particle_smoothing)
        output << "particle_smoothing " << (*graphics.particle_smoothing ? "on" : "off") << '\n';
    if (graphics.vehicle_shadows)
        output << "vehicle_shadows " << (*graphics.vehicle_shadows ? "on" : "off") << '\n';
    if (graphics.soft_shadows) output << "soft_shadows " << (*graphics.soft_shadows ? "on" : "off") << '\n';
    if (graphics.enhanced_water)
        output << "enhanced_water " << (*graphics.enhanced_water ? "on" : "off") << '\n';
    if (graphics.atmosphere) output << "atmosphere " << (*graphics.atmosphere ? "on" : "off") << '\n';
    if (graphics.hdr_sky) output << "hdr_sky " << (*graphics.hdr_sky ? "on" : "off") << '\n';
    if (graphics.sharpen) output << "sharpen " << *graphics.sharpen << '\n';
    if (graphics.rt_resolution_scale) output << "rt_resolution_scale " << *graphics.rt_resolution_scale << '\n';
    if (graphics.rt_ray_budget) output << "rt_ray_budget " << *graphics.rt_ray_budget << '\n';
    if (graphics.fresnel_reflections)
        output << "fresnel_reflections " << (*graphics.fresnel_reflections ? "on" : "off") << '\n';
    if (graphics.specular_aa) output << "specular_aa " << (*graphics.specular_aa ? "on" : "off") << '\n';
    if (graphics.environment_reflections)
        output << "environment_reflections " << (*graphics.environment_reflections ? "on" : "off") << '\n';
    if (graphics.depth_of_field) output << "dof " << (*graphics.depth_of_field ? "on" : "off") << '\n';
    if (graphics.taa) output << "taa " << (*graphics.taa ? "on" : "off") << '\n';
    if (graphics.render_scale) output << "render_scale " << *graphics.render_scale << '\n';
    if (graphics.motion_blur) output << "motion_blur " << (*graphics.motion_blur ? "on" : "off") << '\n';
    if (graphics.exposure_ev)
        output << "exposure_ev " << std::setprecision(std::numeric_limits<float>::max_digits10) << *graphics.exposure_ev << '\n';
    if (graphics.tone_mapping) output << "tone_map " << tone_mapping_name(*graphics.tone_mapping) << '\n';
    if (graphics.texture_filtering) output << "texture_filter " << texture_filtering_name(*graphics.texture_filtering) << '\n';
    if (graphics.denoising) output << "denoising " << denoising_name(*graphics.denoising) << '\n';
    for (const auto& material : graphics.material_overrides) {
        std::ostringstream record;
        record << material.material_name << '=' << std::setprecision(std::numeric_limits<float>::max_digits10)
               << material.metallic << ',' << material.roughness;
        if (material.reflectivity) record << ',' << *material.reflectivity;
        output << "material_override " << std::quoted(std::move(record).str()) << '\n';
    }
    // Version 2 native fields: written only when they differ from the defaults.
    const Settings defaults;
    if (settings.fullscreen_mode == FullscreenMode::Exclusive) output << "fullscreen_mode exclusive\n";
    if (settings.refresh_rate) output << "refresh_rate " << settings.refresh_rate << '\n';
    if (settings.language != defaults.language) output << "language " << settings.language << '\n';
    if (settings.music_volume != 100) output << "music_volume " << settings.music_volume << '\n';
    if (settings.effects_volume != 100) output << "effects_volume " << settings.effects_volume << '\n';
    if (!settings.gamepad) output << "gamepad off\n";
    if (settings.gamepad_deadzone != defaults.gamepad_deadzone)
        output << "gamepad_deadzone " << settings.gamepad_deadzone << '\n';
    if (settings.vibration) output << "vibration on\n";
    if (settings.frame_interpolation != FrameInterpolation::Auto)
        output << "frame_interpolation " << frame_interpolation_name(settings.frame_interpolation) << '\n';
    if (settings.hud_layout != HudLayout::Auto)
        output << "hud_layout " << hud_layout_name(settings.hud_layout) << '\n';
    if (!settings.ui_pack.empty()) output << "ui_pack " << std::quoted(settings.ui_pack.string()) << '\n';
    // ui_pack_enabled keeps the schema 2 meaning for releases that skip ui_pack_mode.
    if (settings.ui_pack_mode == PackMode::Off) output << "ui_pack_enabled off\n";
    if (!settings.world_texture_pack.empty())
        output << "world_texture_pack " << std::quoted(settings.world_texture_pack.string()) << '\n';
    if (settings.world_texture_pack_enabled != PackMode::Auto)
        output << "world_texture_pack_enabled " << pack_mode_name(settings.world_texture_pack_enabled) << '\n';
    for (std::size_t action = 0; action < input_action_count; ++action)
        if (settings.key_bindings[action] != original_key_bindings[action])
            output << binding_keys[action] << ' ' << settings.key_bindings[action] << '\n';
    for (const auto& option : source_options) {
        const auto value = settings.source_profile.*option.member;
        if (value != assets::original_source_profile.*option.member ||
            source_selector_is_explicit(settings, option.member))
            output << option.key << ' ' << static_cast<unsigned>(value) << '\n';
    }
    // Version 3: written whenever the schema 2 reading of ui_pack/ui_pack_enabled would differ.
    if (settings.ui_pack_mode != PackMode::Auto || !settings.ui_pack.empty())
        output << "ui_pack_mode " << pack_mode_name(settings.ui_pack_mode) << '\n';
    output << settings.future_fields;
    const std::string contents = std::move(output).str();
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    // Releases reading only the replaced file's older schema get it back from its snapshot on rollback.
    snapshot_older_runtime_conf(path, version);
    TemporaryFile temporary(path);
    if (::fchmod(temporary.descriptor, 0600) != 0) file_error("set config permissions for", path, errno);
    std::size_t written = 0;
    while (written < contents.size()) {
        const auto count = ::write(temporary.descriptor, contents.data() + written, contents.size() - written);
        if (count < 0) {
            if (errno == EINTR) continue;
            file_error("write config", path, errno);
        }
        if (count == 0) file_error("write config", path, EIO);
        written += static_cast<std::size_t>(count);
    }
    if (::fsync(temporary.descriptor) != 0) file_error("sync config", path, errno);
    const int descriptor = temporary.descriptor;
    temporary.descriptor = -1;
    if (::close(descriptor) != 0) file_error("close config", path, errno);
    if (::rename(temporary.name.c_str(), path.c_str()) != 0) file_error("replace config", path, errno);
    temporary.name.clear();
}

Arguments parse_arguments(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--help") return {{}, true};
    }
    Arguments arguments{load_settings(config_path()), false};
    Settings& settings = arguments.settings;
    int quality_argument = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) != "--quality") continue;
        if (i + 1 >= argc || argv[i + 1][0] == '\0' || std::string_view(argv[i + 1]).starts_with("--"))
            invalid("--quality", "missing nonempty value");
        quality_argument = ++i;
    }
    if (quality_argument) {
        settings.graphics = {};
        settings.graphics.preset = preset(argv[quality_argument], "--quality");
        if (const auto defaults = profile_defaults(settings.graphics.preset)) {
            settings.renderer = defaults->backend == RendererBackend::OpenGL ? "opengl" : "vulkan";
            settings.rt_effects = defaults->rt_effects;
        }
    }
    bool frames_supplied = false;
    bool audio_seconds_supplied = false;
    bool soak_counts_supplied = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option(argv[i]);
        const auto value = [&]() -> std::string_view {
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || std::string_view(argv[i + 1]).starts_with("--"))
                invalid(option, "missing nonempty value");
            return argv[++i];
        };
        if (option == "--diagnostics") settings.diagnostics = true;
        else if (option == "--inspect") settings.inspection_requested = true;
        else if (option == "--graphics-capabilities") {
            settings.graphics_capabilities = true;
            settings.inspection_requested = true;
        } else if (option == "--input-script") settings.input_script = value();
        else if (option == "--fullscreen") settings.fullscreen = true;
        else if (option == "--windowed") settings.fullscreen = false;
        else if (option == "--game-dir") settings.game_dir = value();
        else if (option == "--renderer") {
            const auto name = value();
            renderer(name);
            settings.renderer = name;
            settings.graphics.backend_override = true;
        } else if (option == "--width") settings.width = number<int>(value(), 320, 7680, option);
        else if (option == "--height") settings.height = number<int>(value(), 240, 4320, option);
        else if (option == "--vsync") settings.vsync = toggle(value(), option);
        else if (option == "--quality") settings.graphics.preset = preset(value(), option);
        else if (option == "--material-override") material_override(settings.graphics, value(), true);
        else if (option == "--rt-reflections" || option == "--rt-shadows" || option == "--rt-gi") {
            const std::uint32_t bit = option == "--rt-reflections" ? 1u : option == "--rt-shadows" ? 2u : 4u;
            if (toggle(value(), option)) settings.rt_effects |= bit;
            else settings.rt_effects &= ~bit;
            settings.graphics.backend_override = true;
        } else if (option == "--frame-limit") settings.frame_limit = number<int>(value(), 0, 1000, option);
        else if (option == "--frame-interpolation") settings.frame_interpolation = frame_interpolation(value(), option);
        else if (option == "--hud-layout") settings.hud_layout = hud_layout(value(), option);
        else if (option == "--world-texture-pack") {
            settings.world_texture_pack = value();
            path_string(settings.world_texture_pack.native(), option);
        } else if (option == "--world-texture-pack-enabled")
            settings.world_texture_pack_enabled = pack_mode(value(), option);
        else if (option == "--ui-pack") {
            settings.ui_pack = value();
            path_string(settings.ui_pack.native(), option);
        } else if (option == "--ui-pack-mode") settings.ui_pack_mode = pack_mode(value(), option);
        else if (option == "--frames") {
            settings.frames = number<std::uint64_t>(value(), 1, std::numeric_limits<std::uint64_t>::max(), option);
            frames_supplied = true;
        } else if (option == "--source-frames") {
            settings.source_frames = number<std::uint64_t>(value(), 1, 10000000, option);
        } else if (option == "--capture") settings.capture = value();
        else if (option == "--mesh") settings.mesh = value();
        else if (option == "--texture") settings.texture = value();
        else if (option == "--world") settings.world = value();
        else if (option == "--animation") settings.animation = value();
        else if (option == "--percentage") {
            settings.percentage = static_cast<float>(decimal(value(), 0.0, 100.0, option));
            settings.percentage_supplied = true;
        } else if (option == "--audio") settings.audio = value();
        else if (option == "--inspect-audio") settings.inspect_audio = value();
        else if (option == "--audio-seconds") {
            settings.audio_seconds = decimal(value(), 0.1, 60.0, option);
            audio_seconds_supplied = true;
        } else if (option == "--audio-loop") settings.audio_loop = true;
        else if (option == "--diagnostics-json") settings.diagnostics_json = value();
        else if (option == "--headless") settings.headless = true;
        else if (option == "--self-test") {
            settings.self_test = value();
            settings.headless = true;
        } else if (option == "--soak") {
            settings.soak = value();
            settings.headless = true;
        } else if (option == "--soak-restarts") {
            settings.soak_restarts = number<int>(value(), 0, 100000, option);
            soak_counts_supplied = true;
        } else if (option == "--soak-menu-cycles") {
            settings.soak_menu_cycles = number<int>(value(), 0, 100000, option);
            soak_counts_supplied = true;
        } else if (option == "--validate-physics" || option == "--validate-animation"
                   || option == "--validate-renderer" || option == "--benchmark") {
            const auto mode = option.substr(2);
            if (!settings.validation.empty() && settings.validation != mode)
                invalid(option, "only one validation mode may run per invocation");
            settings.validation = mode;
        } else if (option == "--record") settings.record = value();
        else if (option == "--replay") settings.replay = value();
        else if (option == "--list-assets" || option == "--validate-assets" || option == "--dump-scene"
                 || option == "--dump-materials" || option == "--inspect-asset"
                 || option == "--dump-skeleton" || option == "--dump-animations") {
            const auto tool = option.substr(2);
            if (!settings.asset_tool.empty() && settings.asset_tool != tool)
                invalid(option, "only one asset tool may run per invocation");
            settings.asset_tool = tool;
            if (asset_tool_takes_path(tool)) settings.asset_tool_path = value();
        } else {
            bool known = false;
            for (const auto& [flag, key] : graphics_options) {
                if (option != flag) continue;
                graphic_option(settings.graphics, key, value());
                known = true;
                break;
            }
            if (!known) {
                for (const auto& source : source_options) {
                    if (option != source.flag) continue;
                    source_option(settings, source.key, value());
                    known = true;
                    break;
                }
            }
            if (!known) invalid(option, "unknown option (see --help)");
        }
    }
    const bool selected_inspection_asset = !settings.mesh.empty() || !settings.texture.empty()
        || !settings.world.empty() || !settings.animation.empty() || !settings.inspect_audio.empty()
        || !settings.audio.empty();
    settings.inspection_requested = settings.inspection_requested || selected_inspection_asset;
    if (settings.source_frames && (settings.inspection_requested || settings.diagnostics))
        invalid("--source-frames", "requires native gameplay, not inspection, diagnostics or graphics-capabilities");
    if (settings.graphics_capabilities
        && (selected_inspection_asset || frames_supplied || !settings.capture.empty()
            || !settings.diagnostics_json.empty() || !settings.input_script.empty()))
        invalid("--graphics-capabilities", "cannot combine with asset/audio selection, frames, capture, diagnostics-json or input-script");
    if (!settings.input_script.empty() && settings.inspection_requested)
        invalid("--input-script", "requires native gameplay, not inspection or graphics-capabilities");
    if (!settings.capture.empty() && !frames_supplied && !settings.source_frames)
        invalid("--capture", "requires --frames or --source-frames");
    if (!settings.animation.empty() && settings.mesh.empty()) invalid("--animation", "requires --mesh");
    if (settings.percentage_supplied && settings.animation.empty()) invalid("--percentage", "requires --animation");
    if (settings.audio_loop && settings.audio.empty() && settings.inspect_audio.empty())
        invalid("--audio-loop", "requires --audio or --inspect-audio");
    if (!settings.audio.empty() && !frames_supplied) invalid("--audio", "requires --frames for finite inspection");
    if (audio_seconds_supplied && settings.inspect_audio.empty()) invalid("--audio-seconds", "requires --inspect-audio");
    if (!settings.inspect_audio.empty()
        && (!settings.audio.empty() || !settings.world.empty() || !settings.mesh.empty()
            || !settings.texture.empty() || !settings.animation.empty() || frames_supplied
            || !settings.capture.empty() || !settings.diagnostics_json.empty()))
        invalid("--inspect-audio", "cannot combine with --audio or rendering/asset selection options");
    if (settings.diagnostics && !settings.diagnostics_json.empty())
        invalid("--diagnostics-json", "cannot combine with headless --diagnostics");
    if (settings.diagnostics && settings.graphics_capabilities)
        invalid("--graphics-capabilities", "cannot combine with headless --diagnostics");
    if (settings.diagnostics && !settings.input_script.empty())
        invalid("--input-script", "cannot combine with headless --diagnostics");
    if (!settings.asset_tool.empty()) {
        const std::string flag = "--" + settings.asset_tool;
        if (settings.inspection_requested || settings.diagnostics || settings.headless
            || frames_supplied || settings.source_frames || !settings.capture.empty()
            || !settings.diagnostics_json.empty() || !settings.input_script.empty()
            || !settings.record.empty() || !settings.replay.empty())
            invalid(flag, "asset tools run alone; no gameplay, inspection, capture or diagnostics options");
        if (settings.game_dir.empty()) invalid(flag, "requires --game-dir (or a saved game directory)");
    }
    if (settings.headless) {
        if (settings.inspection_requested || settings.diagnostics)
            invalid("--headless", "requires native gameplay, not inspection, diagnostics or graphics-capabilities");
        if (frames_supplied || !settings.capture.empty())
            invalid("--headless", "has no presentation; --frames and --capture need a window");
        if (!settings.record.empty()) invalid("--record", "records live input and needs a window, not --headless");
        if (settings.self_test.empty() && settings.soak.empty() && settings.replay.empty() && !settings.source_frames)
            invalid("--headless", "requires --source-frames, --replay, --self-test or --soak to stop");
    }
    if (!settings.validation.empty()) {
        const std::string flag = "--" + settings.validation;
        if (settings.inspection_requested || settings.diagnostics || settings.headless
            || !settings.asset_tool.empty() || !settings.self_test.empty() || !settings.soak.empty()
            || frames_supplied || settings.source_frames || !settings.capture.empty()
            || !settings.diagnostics_json.empty() || !settings.input_script.empty()
            || !settings.record.empty() || !settings.replay.empty())
            invalid(flag, "runs its own measured scenario; no inspection, headless, self-test, soak, asset tool, "
                          "frames, capture, diagnostics-json, input-script, record or replay");
        if (settings.game_dir.empty()) invalid(flag, "requires --game-dir (or a saved game directory)");
    }
    if (soak_counts_supplied && settings.soak.empty())
        invalid("--soak-restarts", "--soak-restarts and --soak-menu-cycles require --soak");
    if (!settings.soak.empty()
        && (!settings.self_test.empty() || !settings.input_script.empty() || !settings.replay.empty()
            || settings.source_frames || !settings.diagnostics_json.empty()))
        invalid("--soak", "drives its own restart cycles; no self-test, input-script, replay, source-frames or diagnostics-json");
    if (!settings.self_test.empty()
        && (!settings.input_script.empty() || !settings.replay.empty() || settings.source_frames
            || !settings.diagnostics_json.empty()))
        invalid("--self-test", "runs its own scripted scenarios; no input-script, replay, source-frames or diagnostics-json");
    if (!settings.record.empty()
        && (settings.inspection_requested || settings.diagnostics || !settings.input_script.empty()
            || !settings.replay.empty()))
        invalid("--record", "records live native gameplay input; no inspection, diagnostics, input-script or replay");
    if (!settings.replay.empty()
        && (settings.inspection_requested || settings.diagnostics || !settings.input_script.empty()))
        invalid("--replay", "requires native gameplay without --input-script");
    validate_persistent(settings);
    return arguments;
}

bool asset_tool_takes_path(std::string_view tool) {
    return tool == "inspect-asset" || tool == "dump-skeleton" || tool == "dump-animations";
}

std::string_view help_text() {
    return R"(Citroen C4 Robot native runtime
Usage: citroen-c4-robot [options]
  --help                 Show this help without loading configuration
  --diagnostics          Inspect installed files and exit without opening a window
  --inspect              Explicit windowed asset inspection, not gameplay
  --graphics-capabilities Query actual backend capabilities without loading game assets
  --input-script PATH    Read a native gameplay input scenario; not valid in inspection
  --game-dir PATH        Installed game directory (native gameplay requires original assets)
  --renderer opengl|vulkan Select raster renderer (default opengl)
  --rt-reflections on|off Request Vulkan RT reflections (default off)
  --rt-shadows on|off     Request Vulkan RT shadows (default off)
  --rt-gi on|off          Request Vulkan RT global illumination (default off)
  --quality original|enhanced|ultra|custom Select requested graphics preset (default original)
  --msaa 1|2|4|8         Override multisample antialiasing
  --post-aa off|fxaa     Override postprocess antialiasing
  --ssao on|off          Override screen-space ambient occlusion
  --shadows off|low|high Override raster shadow quality
  --pbr on|off           Override enhanced material shading
  --material-override NAME=metallic,roughness[,reflectivity] Native override by exact material name
                          Scalars must be finite 0..1; omitted reflectivity preserves its source-derived value
  --internal-hdr on|off  Override internal HDR rendering (not HDR display output)
  --bloom on|off         Override bloom
  --soft-particles on|off Override depth-faded particle edges
  --particle-glow on|off Override HDR glow of sparks and nitro flames (needs internal HDR)
  --particle-smoothing on|off Override particle motion smoothing with frame interpolation
  --vehicle-shadows on|off Override real sun shadows cast by the car and robot (authored world shadows stay)
  --soft-shadows on|off  Override soft sun shadow edges that widen with distance from the caster
  --enhanced-water on|off Override Bosphorus water fresnel sky reflection, ripples and sun glint
  --atmosphere on|off    Override distance haze toward the authored sky horizon colour
  --hdr-sky on|off       Override bright authored sky highlights in internal HDR (needs internal HDR)
  --fresnel-reflections on|off Override clear-coat Fresnel reflections on car paint, glass and
                         mirrors (raster and RT; needs PBR); omitted Enhanced/Ultra=on
  --specular-aa on|off   Override specular anti-aliasing of sun highlights (no sparkle on
                         normal-mapped roads/paint; needs PBR); omitted Enhanced/Ultra=on
  --environment-reflections on|off Override sky reflections on metals and glossy surfaces
                         without their own reflection map (cables, rails; needs PBR);
                         omitted Enhanced/Ultra=on
  --exposure-ev EV       Override exposure, finite decimal -10..10
  --tone-map reinhard|aces|neutral Override tone mapping; neutral (Enhanced/Ultra default)
                         keeps the original colours and only rolls off highlights
  --texture-filter original|trilinear|anisotropic Override texture sampling quality
  --denoising off|standard|high Override ray-tracing denoising quality
  --rt-resolution-scale 50|75|100 Trace rays at this percent of the output resolution, then
                         edge-aware upsample into the denoiser (default 100)
  --rt-ray-budget N      Rays per pixel across enabled RT effects, 1..8 (each enabled effect
                         gets at least one); omitted: Ultra with all three effects=8, else 1 per effect
  --sharpen N            Contrast-adaptive sharpening percent, 0..100 (0 off);
                         omitted Enhanced/Ultra=40, Original/Custom=0
  --dof on|off           Far-field depth of field focused on the car (default off)
  --taa on|off           Temporal anti-aliasing with motion vectors (Vulkan); omitted
                         Enhanced/Ultra=on, replacing MSAA/FXAA unless those are set
  --render-scale N       Render at N percent of the output size, 50..100 (default 100);
                         below 100 TAA upsamples to the output (Vulkan)
  --motion-blur on|off   Per-object motion blur from the motion vectors (Vulkan, default off)
  --source-atq N         Original texture tier, 0..2; omitted Enhanced/Ultra=2 (the game's
                         own high-resolution textures), Original/Custom=0
  --source-mtq N         Original world texture tier, 0..2; omitted Enhanced/Ultra=2, Original/
                         Custom=0; 2 also doubles the original particle budget (effect
                         randomness changes, driving does not)
  --source-stq N         Original shadow textures, 0..3; omitted Enhanced=2, Ultra=3, Original/Custom=0
                         Explicit 0 preserves the supplemental native-shadow path
  --source-cgm N         Original visibility selector, 0..3; explicit 0 preserves Minimum
  --source-shq N         Original shadow selector, 0..2 (default 0)
  --source-ano N         Original source selector, 0..1 (default 0)
  --source-bloom N       Original bloom selector, 0..1 (default 0)
  --width N              Window width, 320..7680 (default 1280)
  --height N             Window height, 240..4320 (default 720)
  --fullscreen           Start fullscreen
  --windowed             Start windowed
  --vsync on|off         Enable or disable vertical synchronization
  --frame-limit N        Frame limit, 0..1000; 0 is uncapped (default 60)
  --frame-interpolation auto|off|on
                         Blend presented frames between 32 Hz game ticks; auto is off
                         for the Original preset and on otherwise (default auto)
  --hud-layout auto|centered|edges
                         Race HUD on wide screens: centered keeps the original 4:3
                         placement, edges anchors side panels to the screen edges;
                         auto is centered for Original and edges otherwise (default auto)
  --ui-pack DIR          Custom enhanced UI pack instead of the bundled one
                         (C4_UI_PACK overrides)
  --ui-pack-mode auto|off|on
                         Use the enhanced UI pack; auto is off for the Original
                         preset and on otherwise (default auto)
  --world-texture-pack DIR
                         Custom enhanced world texture pack instead of the bundled one
                         (C4_WORLD_TEXTURE_PACK overrides)
  --world-texture-pack-enabled auto|off|on
                         Use the world texture pack; auto is off for the Original
                         preset and on otherwise (default auto)
  --frames N             Exit after N presents; positive optional safety bound for --source-frames
  --source-frames N      Stop native gameplay after N completed 32 Hz source ticks, 1..10000000
  --capture PATH         Write a frame capture; requires --frames or --source-frames
  --mesh PATH            Inspect a recovered mesh (file or archive::member)
  --texture PATH         Inspect a recovered image (file or archive::member)
  --world PATH           Inspect a recovered original world (file or archive::member)
  --animation CLIP       Inspect a real original clip; requires --mesh
  --percentage P         Freeze original pose at decimal 0..100; requires --animation
  --audio PATH           Play original audio during inspection; requires finite --frames
  --inspect-audio PATH   Inspect/play original audio without a window; no rendering options
  --audio-seconds S      Finite audio inspection duration, decimal 0.1..60 (default 1)
  --audio-loop           Loop selected audio until exit; requires --audio or --inspect-audio
  --diagnostics-json FILE Write observed render diagnostics to a new file outside game-dir
Validation and developer tools (never saved to runtime.conf):
  --headless             Run native gameplay without window, GPU or audio device; needs
                         --source-frames, --replay, --self-test or --soak
  --self-test FILE.json  Run scripted gameplay checks headlessly and write a measured JSON report
  --soak FILE.json       Headless restart soak: per-cycle memory, descriptors, threads and object
                         counts over Pause->Restart and Pause->Menu->Play cycles, JSON report
  --soak-restarts N      Race restarts for --soak, 0..100000 (default 50)
  --soak-menu-cycles N   Menu->Play round trips for --soak, 0..100000 (default 20)
  --validate-physics     Headless physics checks on the real world (gravity landing, wall stop,
                         determinism, finite route); JSON report on stdout, exit 0 on pass
  --validate-animation   Headless animation checks: every world model clip samples finite,
                         in-range, monotonic poses; robot conversion/reverse clip sequence
  --validate-renderer    Open the selected --renderer on the current display, render the real
                         race scene, check backend errors, Vulkan validation counts
                         (C4_VULKAN_VALIDATION=1) and a non-uniform framebuffer
  --benchmark            Windowed 640-source-frame standard script, vsync off, no frame limit,
                         at the configured resolution: avg FPS, median/p99 frame time,
                         1%/0.1% lows (preset/backend matrices: tools/benchmark_native.py)
  --record FILE          Record live gameplay input per 32 Hz source frame (input-script format)
  --replay FILE          Replay a --record file and compare the final source state it stored
  --list-assets          List every original archive member and loose file as JSON
  --validate-assets      Decode every original asset; report loaded/unsupported/malformed/missing
  --inspect-asset PATH   Describe one asset (file or archive::member) as JSON
  --dump-scene           Dump the original world scene (entities/models) as JSON
  --dump-materials       Dump the original world materials as JSON
  --dump-skeleton PATH   Dump a model's bone/vertex-animation structure as JSON
  --dump-animations PATH Dump a model's animation clips as JSON
Nonzero RT effects require Vulkan; unsupported RT uses an explicitly reported raster fallback.
Graphics overrides take precedence over presets regardless of CLI argument order.
Original selects OpenGL/RT off; Enhanced Vulkan/RT off; Ultra Vulkan/all RT requests.
Custom preserves the selected backend/RT. Explicit backend or RT flags make the result Custom.
--quality clears saved graphics overrides; explicit options are saved, not preset defaults.
Material override names are nonempty, case-sensitive and untrimmed; no control bytes or '='.
Repeat --material-override for distinct names; the last exact-name override wins.
Material overrides are native approximations, not recovered original physical metadata.
At world load, unset --source-cgm uses 3 and unset --source-atq/--source-mtq use 2 for
Enhanced/Ultra, 0 for Original/Custom.
Explicit source selectors override presets, including 0; other selectors default to zero.
Graphics Apply preserves the loaded source world; inferred preset changes take effect next launch.
--source-bloom controls the original source selector; --bloom controls modern bloom.
Asset file/archive paths may be relative to game-dir or absolute.
World, frozen animation poses and audio are asset inspection, not recovered simulation.
Without --percentage, donus plays its recovered original one-shot clock.
Other clips require --percentage until their original timing is recovered.
Inspection does not substitute recovered native gameplay or camera behavior.
Window controls: Escape quit, F5 restart, F11 fullscreen, V vsync.
runtime.conf saves game directory, renderer, graphics/RT/source selections, display, audio, controls,
language, UI pack and frame interpolation; validation/developer options are never saved.
)";
}

} // namespace c4
