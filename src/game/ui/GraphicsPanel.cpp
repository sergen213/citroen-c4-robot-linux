#include "GraphicsPanel.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace c4::ui {
namespace {
namespace quality = rendering::quality;
constexpr std::array<int, 11> frame_limits{0, 30, 60, 75, 90, 120, 144, 165, 180, 240, 360};
constexpr std::array<std::array<int, 2>, 14> window_sizes{{
    {640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080},
    {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 1600}, {3840, 2160}, {5120, 1440}, {5120, 2160}}};
constexpr std::array<int,4> font_width{5,7,9,11}, font_height{10,14,19,23};
// Authored 640x480 design units, scaled to the active original canvas tier.
constexpr float panel_x = 16, panel_y = 14, panel_w = 608, panel_h = 452;
constexpr float tab_x = 24, tab_y = 40, tab_w = 84, tab_h = 20;
constexpr float row_top = 80, row_height = 20;
constexpr float label_x = 32, value_x = 236, value_end = 430, applied_x = 444;
constexpr float help_y = 346, notice_y = 384, button_y = 408, button_h = 24;
constexpr std::array<float, 3> button_x{24, 212, 400};
constexpr float button_w = 180;
constexpr float prompt_x = 110, prompt_y = 170, prompt_w = 420, prompt_h = 120;
constexpr std::array<float, 2> prompt_button_x{150, 340};
constexpr float prompt_button_y = 252, prompt_button_w = 150;
constexpr std::array<std::array<int, 2>, 7> source_max{{{2, 1}, {2, 1}, {3, 1}, {3, 1}, {2, 0}, {1, 0}, {1, 0}}};
constexpr std::array<std::uint8_t assets::SourceProfile::*, 7> source_members{
    &assets::SourceProfile::atq, &assets::SourceProfile::mtq, &assets::SourceProfile::stq, &assets::SourceProfile::cgm,
    &assets::SourceProfile::shq, &assets::SourceProfile::ano, &assets::SourceProfile::bloom};

using panel_rows::cycle;
template<class Container, class Value>
int index_of(const Container& values, const Value& value) {
    const auto it = std::find(values.begin(), values.end(), value);
    return it == values.end() ? -1 : static_cast<int>(it - values.begin());
}
int step(int index, int direction, std::size_t count) {
    const int size = static_cast<int>(count);
    return ((index < 0 ? 0 : index) + direction + size) % size;
}
std::string format(const char* pattern, auto... values) {
    std::array<char, 160> buffer{};
    std::snprintf(buffer.data(), buffer.size(), pattern, values...);
    return buffer.data();
}
std::string_view key_name_en(std::uint16_t key) {
    static constexpr std::array<std::string_view, 12> function{"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12"};
    switch (key) {
    case 42: return "Backspace"; case 44: return "Space"; case 45: return "-"; case 46: return "=";
    case 47: return "["; case 48: return "]"; case 49: return "\\"; case 51: return ";"; case 52: return "'";
    case 53: return "`"; case 54: return ","; case 55: return "."; case 56: return "/"; case 57: return "Caps Lock";
    case 73: return "Insert"; case 74: return "Home"; case 75: return "Page Up"; case 76: return "Delete";
    case 77: return "End"; case 78: return "Page Down"; case 79: return "Right"; case 80: return "Left";
    case 81: return "Down"; case 82: return "Up"; case 224: return "Left Ctrl"; case 225: return "Left Shift";
    case 226: return "Left Alt"; case 227: return "Left Super"; case 228: return "Right Ctrl";
    case 229: return "Right Shift"; case 230: return "Right Alt"; case 231: return "Right Super";
    default: break;
    }
    if (key >= 58 && key <= 69) return function[key - 58u];
    return {};
}
std::string key_name(std::uint16_t key, bool turkish) {
    if (key >= 4 && key <= 29) return std::string(1, static_cast<char>('A' + key - 4));
    if (key >= 30 && key <= 38) return std::string(1, static_cast<char>('1' + key - 30));
    if (key == 39) return "0";
    if (turkish) {
        switch (key) {
        case 44: return "Boşluk"; case 79: return "Sağ ok"; case 80: return "Sol ok";
        case 81: return "Aşağı ok"; case 82: return "Yukarı ok"; case 225: return "Sol Shift";
        case 229: return "Sağ Shift"; case 224: return "Sol Ctrl"; case 228: return "Sağ Ctrl";
        case 226: return "Sol Alt"; case 230: return "Sağ Alt"; case 42: return "Geri sil";
        default: break;
        }
    }
    if (key >= 89 && key <= 97) return (turkish ? "Tuş takımı " : "Keypad ") + std::to_string(key - 88);
    if (key == 98) return turkish ? "Tuş takımı 0" : "Keypad 0";
    if (const auto name = key_name_en(key); !name.empty()) return std::string(name);
    return (turkish ? "Tuş " : "Key ") + std::to_string(key);
}
}

GraphicsPanel::GraphicsPanel(Resources& resources)
    : resources_(resources),
      font_(resources.add("time_beyazfont_" + std::to_string(resources.tier()) + ".tga", true, true)),
      white_(resources.add_image(assets::Image{1, 1, {255, 255, 255, 255}})) {
    // Area-owned EFFECTS rows, in panel_rows::Group order.
    constexpr std::array<void (*)(std::vector<panel_rows::Row>&), panel_rows::group_count> groups{
        panel_rows::materials, panel_rows::lighting, panel_rows::water_sky,
        panel_rows::post_display, panel_rows::particles, panel_rows::textures, panel_rows::ray_tracing};
    for (std::size_t group = 0; group < groups.size(); ++group) {
        extra_groups_[group] = extras_.size();
        groups[group](extras_);
    }
    extra_groups_.back() = extras_.size();
}

std::string_view GraphicsPanel::t(Text text) const noexcept {
    return draft_.language == "tr" ? text.tr : text.en;
}

std::string GraphicsPanel::name(std::string_view english) const {
    return panel_rows::display_name(english, draft_.language == "tr");
}
panel_rows::Context GraphicsPanel::row_context(const quality::ResolvedGraphics& preset) const {
    return {draft_, active_, caps_, effective_, preset, draft_.renderer != active_.renderer, draft_.language == "tr"};
}

void GraphicsPanel::configure(const c4::Settings& active,
                              const quality::GraphicsCapabilities& caps,
                              const quality::ResolvedGraphics& effective,
                              std::uint32_t supported_rt_effects, std::uint32_t active_rt_effects,
                              std::string_view backend_name, std::string_view capability_reason,
                              std::string_view apply_error, std::optional<bool> observed_vsync,
                              const DisplayInfo& display) {
    const bool first = !configured_;
    active_ = active;
    // The panel owns immediately applied fields; the runtime echoes them back.
    if (!first) copy_live_settings(active_, draft_);
    if (first) {
        launch_source_ = active.source_profile;
        launch_effective_ = effective_source_profile(active);
        for (std::size_t i = 0; i < source_members.size(); ++i)
            launch_explicit_[i] = source_selector_is_explicit(active, source_members[i]);
    }
    if (first || apply_error.empty()) draft_ = active_;
    caps_ = caps;
    effective_ = effective;
    observed_vsync_ = observed_vsync;
    supported_rt_effects_ = supported_rt_effects;
    active_rt_effects_ = active_rt_effects;
    backend_name_ = backend_name;
    capability_reason_ = capability_reason;
    apply_error_ = apply_error;
    display_ = display;
    configured_ = true;
    if (pending_) {
        pending_ = false;
        if (awaiting_keep_) {
            awaiting_keep_ = false;
            // The countdown starts when the new display is up, not when Apply was pressed.
            if (apply_error.empty()) {
                keep_deadline_ = std::max(now_, Clock::now()) + keep_timeout;
                prompt_focus_ = 1;
                notice_ = {};
            }
        }
        if (reverting_) {
            reverting_ = false;
            notice_ = apply_error.empty() ? Text{"Previous display settings restored.", "Önceki ekran ayarlarına dönüldü."}
                                          : Text{"Restoring the previous display settings failed; see STATUS.",
                                                 "Önceki ekran ayarlarına dönülemedi; DURUM sekmesine bakın."};
        } else if (!keep_deadline_) {
            notice_ = apply_error.empty() ? Text{"Settings applied and saved.", "Ayarlar uygulandı ve kaydedildi."}
                                          : Text{"Apply failed; the previous settings are kept. See STATUS.",
                                                 "Uygulanamadı; önceki ayarlar korunuyor. DURUM sekmesine bakın."};
        }
    }
    refresh_status();
    refresh_rows();
}
void GraphicsPanel::set_gamepad(bool connected, bool rumble) {
    if (gamepad_connected_ == connected && rumble_ == rumble) return;
    gamepad_connected_ = connected;
    rumble_ = rumble;
    if (open_ && tab() == Tab::Controls) refresh_rows();
}
void GraphicsPanel::set_master_volume(int volume) noexcept {
    if (master_volume_ == volume) return;
    master_volume_ = volume;
    if (open_ && tab() == Tab::Audio) refresh_rows();
}
void GraphicsPanel::open() {
    if (!configured_) return;
    draft_ = active_;
    tab_ = status_page_ = scroll_ = 0;
    focus_ = 0;
    pressed_ = capture_ = -1;
    notice_ = {};
    open_ = true;
    refresh_rows();
}
void GraphicsPanel::close() noexcept {
    if (keep_deadline_) return; // The keep prompt must resolve first.
    open_ = false;
    pressed_ = capture_ = -1;
}
void GraphicsPanel::custom() noexcept { draft_.graphics.backend_override = true; }
void GraphicsPanel::set_profile(quality::Preset preset) {
    if (const auto defaults = quality::profile_defaults(preset)) {
        draft_.graphics = {};
        draft_.graphics.preset = preset;
        draft_.renderer = defaults->backend == quality::RendererBackend::OpenGL ? "opengl" : "vulkan";
        draft_.rt_effects = defaults->rt_effects;
    } else custom();
}
void GraphicsPanel::select_tab(unsigned tab) {
    tab_ = tab % tab_count;
    status_page_ = scroll_ = 0;
    capture_ = -1;
    notice_ = {};
    refresh_rows();
}

std::vector<std::array<int, 2>> GraphicsPanel::resolutions() const {
    std::vector<std::array<int, 2>> sizes;
    if (draft_.fullscreen && draft_.fullscreen_mode == FullscreenMode::Exclusive) {
        for (const auto& mode : display_.modes) sizes.push_back({mode.width, mode.height});
    } else {
        for (const auto& size : window_sizes)
            if (!display_.desktop_width || (size[0] <= display_.desktop_width && size[1] <= display_.desktop_height))
                sizes.push_back(size);
        if (display_.desktop_width) sizes.push_back({display_.desktop_width, display_.desktop_height});
    }
    if (sizes.empty() || index_of(sizes, std::array{draft_.width, draft_.height}) < 0)
        sizes.push_back({draft_.width, draft_.height});
    std::sort(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) {
        return a[0] * a[1] != b[0] * b[1] ? a[0] * a[1] < b[0] * b[1] : a[0] < b[0];
    });
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}
std::vector<int> GraphicsPanel::refresh_rates() const {
    std::vector<int> rates{0};
    for (const auto& mode : display_.modes)
        if (mode.width == draft_.width && mode.height == draft_.height && mode.refresh > 0) rates.push_back(mode.refresh);
    if (draft_.refresh_rate) rates.push_back(draft_.refresh_rate);
    std::sort(rates.begin() + 1, rates.end());
    rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
    return rates;
}

void GraphicsPanel::refresh_rows() {
    row_count_ = 0;
    const bool turkish = draft_.language == "tr";
    auto add = [&](Control control, Text label, std::string value, std::string applied,
                   Text help, bool enabled = true, Text disabled = {}) -> Row& {
        if (row_count_ == rows_.size()) rows_.emplace_back();
        auto& row = rows_[row_count_++];
        row = {};
        row.control = control;
        row.label = t(label);
        row.value = std::move(value);
        row.applied = std::move(applied);
        row.enabled = enabled;
        row.help = std::string(!enabled && !disabled.en.empty() ? t(disabled) : t(help));
        return row;
    };
    const auto on_off = [&](bool value) { return name(value ? "on" : "off"); };
    const auto& g = draft_.graphics;
    const auto& e = effective_;
    const bool changing_backend = draft_.renderer != active_.renderer;
    // Inherited rows show the selected preset's own value, so a preset visibly sets every option.
    quality::GraphicSettings preset_only;
    preset_only.preset = g.preset;
    const auto preset = quality::resolve_graphics(preset_only, caps_);
    const auto inherited = [&](std::string value) {
        return std::string(t({"Preset: ", "Hazır: "})) + value;
    };
    const Text unsupported{"Not available with the current renderer and GPU (see STATUS).",
                           "Bu çizici ve ekran kartıyla kullanılamıyor (DURUM sekmesine bakın)."};
    const auto display_text = [&](int width, int height) { return format("%d x %d", width, height); };
    const auto header = [&](Text title) { add(Control::Header, title, "", "", {}, false); };
    switch (tab()) {
    case Tab::Display: {
        const int mode = !draft_.fullscreen ? 0 : draft_.fullscreen_mode == FullscreenMode::Borderless ? 1 : 2;
        const int active_mode = !active_.fullscreen ? 0 : active_.fullscreen_mode == FullscreenMode::Borderless ? 1 : 2;
        const std::array<Text, 3> modes{{{"Windowed", "Pencere"}, {"Borderless fullscreen", "Kenarlıksız tam ekran"},
                                         {"Exclusive fullscreen", "Özel tam ekran"}}};
        add(Control::WindowMode, {"Window mode", "Pencere kipi"}, std::string(t(modes[static_cast<unsigned>(mode)])),
            std::string(t(modes[static_cast<unsigned>(active_mode)])),
            {"Windowed, borderless desktop-sized fullscreen, or an exclusive display mode. Asks to keep after Apply.",
             "Pencere, masaüstü boyutunda kenarlıksız tam ekran ya da özel ekran kipi. Uygula sonrası onay ister."});
        const bool borderless = draft_.fullscreen && draft_.fullscreen_mode == FullscreenMode::Borderless;
        add(Control::Resolution, {"Resolution", "Çözünürlük"},
            borderless && display_.desktop_width ? std::string(t({"Desktop ", "Masaüstü "})) + display_text(display_.desktop_width, display_.desktop_height)
                       : display_text(draft_.width, draft_.height),
            active_.fullscreen && active_.fullscreen_mode == FullscreenMode::Borderless && display_.desktop_width
                ? display_text(display_.desktop_width, display_.desktop_height) : display_text(active_.width, active_.height),
            {"Window size, or the exclusive fullscreen mode (ultrawide and 4K included). The original UI keeps its 4:3 layout.",
             "Pencere boyutu ya da özel tam ekran kipi (ultra geniş ve 4K dahil). Orijinal arayüz 4:3 düzenini korur."},
            !borderless, {"Borderless fullscreen always uses the desktop size.", "Kenarlıksız tam ekran her zaman masaüstü boyutunu kullanır."});
        const bool exclusive = draft_.fullscreen && draft_.fullscreen_mode == FullscreenMode::Exclusive;
        const auto hz = [&](int rate) { return rate ? format("%d Hz", rate) : std::string(t({"Desktop", "Masaüstü"})); };
        add(Control::Refresh, {"Refresh rate", "Yenileme hızı"}, hz(draft_.refresh_rate), hz(active_.refresh_rate),
            {"Display refresh rate for exclusive fullscreen.", "Özel tam ekran için ekran yenileme hızı."},
            exclusive, {"Only exclusive fullscreen selects a refresh rate.", "Yenileme hızını yalnızca özel tam ekran seçer."});
        add(Control::Vsync, {"V-sync", "Dikey eşitleme"}, on_off(draft_.vsync),
            observed_vsync_ ? on_off(*observed_vsync_) : name("unknown"),
            {"Synchronizes presentation with the display. Some Vulkan drivers only offer V-sync on.",
             "Görüntüyü ekranla eşitler. Bazı Vulkan sürücüleri yalnızca açık kipi sunar."});
        const auto limit = [&](int value) { return value ? format("%d FPS", value) : std::string(t({"Unlimited", "Sınırsız"})); };
        add(Control::FrameLimit, {"Frame limit", "Kare sınırı"}, limit(draft_.frame_limit), limit(active_.frame_limit),
            {"Caps rendered frames per second. The game simulation always runs at 32 Hz.",
             "Saniyedeki çizilen kareyi sınırlar. Oyun benzetimi her zaman 32 Hz çalışır."});
        const auto smoothing = [&](const c4::Settings& s) {
            const auto state = on_off(frame_interpolation_enabled(s));
            return s.frame_interpolation == c4::FrameInterpolation::Auto
                ? std::string(t({"Auto (", "Otomatik ("})) + state + ")" : state;
        };
        add(Control::FrameInterpolation, {"Motion smoothing", "Hareket yumuşatma"}, smoothing(draft_), smoothing(active_),
            {"Blends drawn frames between the 32 Hz game ticks so motion looks smooth above 32 FPS. Display only: gameplay is unchanged. Auto is off for the Original preset.",
             "Çizilen kareleri 32 Hz oyun adımları arasında harmanlar; 32 FPS üstünde hareket akıcı görünür. Yalnızca görüntü: oynanış değişmez. Otomatik, Orijinal ayarında kapalıdır."});
        break;
    }
    case Tab::Graphics: {
        add(Control::Profile, {"Preset", "Hazır ayar"}, name(quality::preset_name(quality::requested_profile(g))),
            name(quality::preset_name(e.effective_preset)),
            {"Original is the authentic look. Enhanced and Ultra set every option below; changing one makes Custom.",
             "Orijinal özgün görünümdür. Gelişmiş ve Ultra alttaki her seçeneği ayarlar; birini değiştirmek Özel yapar."});
        add(Control::Backend, {"Renderer", "Çizici"}, name(draft_.renderer), name(backend_name_),
            {"OpenGL or Vulkan. Switching rebuilds the renderer and keeps the current race.",
             "OpenGL ya da Vulkan. Değiştirmek çiziciyi yeniden kurar, yarış korunur."});
        add(Control::Filtering, {"Texture filtering", "Doku süzme"},
            g.texture_filtering ? name(quality::texture_filtering_name(*g.texture_filtering)) : inherited(name(quality::texture_filtering_name(preset.texture_filtering))),
            name(quality::texture_filtering_name(e.texture_filtering)),
            {"Original keeps the authored sampling; trilinear and anisotropic sharpen distant textures.",
             "Orijinal özgün örneklemeyi korur; üç doğrusal ve anizotropik uzak dokuları netleştirir."},
            caps_.trilinear || changing_backend, unsupported);
        add(Control::Samples, {"MSAA samples", "MSAA örnek"},
            g.samples ? format("%ux", *g.samples) : inherited(format("%ux", preset.samples)), format("%ux", e.samples),
            {"Multisample anti-aliasing for geometry edges.", "Geometri kenarları için çoklu örnekli kenar yumuşatma."},
            (caps_.sample_count_mask & 14u) != 0 || changing_backend, unsupported);
        add(Control::PostAA, {"Post anti-aliasing", "Son işlem yumuşatma"},
            g.post_aa ? name(quality::post_aa_name(*g.post_aa)) : inherited(name(quality::post_aa_name(preset.post_aa))),
            name(quality::post_aa_name(e.post_aa)), {"FXAA smooths remaining jagged edges.", "FXAA kalan pürüzlü kenarları yumuşatır."},
            caps_.fxaa || changing_backend, unsupported);
        add(Control::Ssao, {"Ambient occlusion", "Ortam gölgeleme"}, g.ssao ? on_off(*g.ssao) : inherited(on_off(preset.ssao)),
            on_off(e.ssao), {"Soft contact shadows in corners and under objects.", "Köşelerde ve nesnelerin altında yumuşak temas gölgeleri."},
            caps_.ssao || changing_backend, unsupported);
        add(Control::Shadows, {"Raster shadows", "Gölgeler"},
            g.shadows ? name(quality::shadow_quality_name(*g.shadows)) : inherited(name(quality::shadow_quality_name(preset.shadows))),
            name(quality::shadow_quality_name(e.shadows)), {"Native shadow maps; Original uses the authored shadows only.",
                                                            "Yerel gölge haritaları; Orijinal yalnızca özgün gölgeleri kullanır."},
            (caps_.max_shadow_cascades > 0 && caps_.max_shadow_size >= 256) || changing_backend, unsupported);
        add(Control::Pbr, {"PBR materials", "PBR malzemeler"}, g.pbr ? on_off(*g.pbr) : inherited(on_off(preset.pbr)), on_off(e.pbr),
            {"Physically based lighting approximation for native materials.", "Yerel malzemeler için fiziksel tabanlı ışık yaklaşımı."},
            caps_.pbr || changing_backend, unsupported);
        add(Control::InternalHdr, {"Internal HDR", "İç HDR"}, g.internal_hdr ? on_off(*g.internal_hdr) : inherited(on_off(preset.internal_hdr)),
            on_off(e.internal_hdr), {"High dynamic range rendering inside the game; not HDR display output.",
                                     "Oyun içinde yüksek dinamik aralıklı çizim; HDR ekran çıkışı değildir."},
            caps_.internal_hdr || changing_backend, unsupported);
        add(Control::Bloom, {"Bloom", "Parıltı"}, g.bloom ? on_off(*g.bloom) : inherited(on_off(preset.bloom)), on_off(e.bloom),
            {"Native glow around bright areas (needs internal HDR).", "Parlak alanların çevresinde yerel parıltı (iç HDR gerekir)."},
            (caps_.bloom && caps_.internal_hdr) || changing_backend, unsupported);
        add(Control::Exposure, {"Exposure", "Pozlama"},
            g.exposure_ev ? format("%+.2f EV", static_cast<double>(*g.exposure_ev)) : inherited(format("%+.2f EV", static_cast<double>(preset.exposure_ev))),
            format("%+.2f EV", static_cast<double>(e.exposure_ev)),
            {"Brightness of the HDR image. The original menu brightness stays separate.",
             "HDR görüntünün parlaklığı. Orijinal menü parlaklığı ayrı kalır."},
            caps_.internal_hdr || changing_backend, unsupported);
        add(Control::ToneMapping, {"Tone mapping", "Ton eşleme"},
            g.tone_mapping ? name(quality::tone_mapping_name(*g.tone_mapping)) : inherited(name(quality::tone_mapping_name(preset.tone_mapping))),
            name(quality::tone_mapping_name(e.tone_mapping)), {"How HDR colors are mapped to the screen.", "HDR renklerin ekrana nasıl eşlendiği."},
            caps_.internal_hdr || changing_backend, unsupported);
        break;
    }
    case Tab::Effects: {
        const bool vulkan = draft_.renderer == "vulkan";
        const Text needs_vulkan{"Ray effects need the Vulkan renderer and a ray-tracing GPU.",
                                "Işın efektleri Vulkan çizici ve ışın izlemeli ekran kartı gerektirir."};
        const std::array<Text, 3> rt{{{"RT reflections", "IT yansımalar"}, {"RT shadows", "IT gölgeler"},
                                      {"RT global illumination", "IT küresel aydınlatma"}}};
        header({"Ray tracing", "Işın izleme"});
        const std::array<Text, 3> rt_help{{{"Ray-traced reflections on the car and wet surfaces.", "Araç ve ıslak yüzeylerde ışın izlemeli yansımalar."},
                                           {"Ray-traced sun shadows.", "Işın izlemeli güneş gölgeleri."},
                                           {"Ray-traced indirect light bounce.", "Işın izlemeli dolaylı ışık sekmesi."}}};
        for (unsigned bit = 0; bit < 3; ++bit)
            add(static_cast<Control>(static_cast<unsigned>(Control::Reflections) + bit), rt[bit],
                on_off((draft_.rt_effects >> bit) & 1u), on_off((active_rt_effects_ >> bit) & 1u), rt_help[bit],
                vulkan && ((supported_rt_effects_ >> bit & 1u) || changing_backend || (draft_.rt_effects >> bit & 1u)), needs_vulkan);
        add(Control::Denoising, {"RT denoising", "IT gürültü giderme"},
            g.denoising ? name(quality::denoising_name(*g.denoising)) : inherited(name(quality::denoising_name(preset.denoising))),
            name(quality::denoising_name(e.denoising)), {"Cleans ray-traced noise.", "Işın izleme gürültüsünü temizler."},
            draft_.rt_effects != 0 && (caps_.temporal_denoise || changing_backend),
            {"Turn on a ray effect first.", "Önce bir ışın efektini açın."});
        const std::array<Text, 7> labels{{{"Original ATQ textures", "Orijinal ATQ doku"}, {"Original MTQ textures", "Orijinal MTQ doku"},
            {"Original STQ shadow maps", "Orijinal STQ gölge"}, {"Original CGM visibility", "Orijinal CGM görüş"},
            {"Original SHQ shadows", "Orijinal SHQ gölge"}, {"Original ANO selector", "Orijinal ANO seçici"},
            {"Original source bloom", "Orijinal kaynak parıltı"}}};
        header({"Original selectors", "Orijinal seçiciler"});
        bool restart = draft_.source_profile != launch_source_;
        for (std::size_t i = 0; i < source_members.size(); ++i)
            restart = restart || source_selector_is_explicit(draft_, source_members[i]) != launch_explicit_[i];
        const auto draft_effective = effective_source_profile(draft_);
        for (unsigned i = 0; i < source_members.size(); ++i) {
            const auto member = source_members[i];
            // Preset-inferred selectors show the tier the preset actually selects.
            const bool automatic = source_max[i][1] && !source_selector_is_explicit(draft_, member);
            const auto preset_value = std::string(t({"Preset: ", "Hazır: "})) + std::to_string(draft_effective.*member);
            add(static_cast<Control>(static_cast<unsigned>(Control::SourceAtq) + i), labels[i],
                automatic ? preset_value : std::to_string(draft_.source_profile.*member),
                std::to_string(launch_effective_.*member),
                restart ? Text{"Original C4.wdl compile selector. Saved now, applies on next start.",
                               "Orijinal C4.wdl derleme seçicisi. Şimdi kaydedilir, sonraki açılışta uygulanır."}
                : i == 0 ? Text{"Original texture tier: 0 = original release, 2 = the game's own high-resolution textures "
                               "(Enhanced and Ultra pick 2). Applies on next start.",
                               "Orijinal doku düzeyi: 0 = orijinal sürüm, 2 = oyunun kendi yüksek çözünürlüklü dokuları "
                               "(Gelişmiş ve Ultra 2 seçer). Sonraki açılışta uygulanır."}
                : i == 1 ? Text{"Original world texture tier: 2 = the game's own high-resolution textures (Enhanced and Ultra "
                               "pick 2). As in the original, 2 also doubles the particle budget; driving is unchanged.",
                               "Orijinal dünya dokusu düzeyi: 2 = oyunun kendi yüksek çözünürlüklü dokuları (Gelişmiş ve Ultra "
                               "2 seçer). Orijinaldeki gibi 2 parçacık sayısını da ikiye katlar; sürüş değişmez."}
                        : Text{"Original C4.wdl compile selector (0 = original release). Applies on next start.",
                               "Orijinal C4.wdl derleme seçicisi (0 = orijinal sürüm). Sonraki açılışta uygulanır."});
        }
        constexpr std::array<Text, panel_rows::group_count> groups{{{"Materials", "Malzemeler"},
            {"Lighting", "Aydınlatma"}, {"Water & Sky", "Su ve gökyüzü"}, {"Post & Display", "Son işlem ve ekran"},
            {"Particles", "Parçacıklar"}, {"Textures", "Dokular"}, {"Ray tracing", "Işın izleme"}}};
        const auto context = row_context(preset);
        for (std::size_t group = 0; group < groups.size(); ++group) {
            if (extra_groups_[group] == extra_groups_[group + 1]) continue; // No rows yet: no empty title.
            header(groups[group]);
            for (auto index = extra_groups_[group]; index < extra_groups_[group + 1]; ++index) {
                const auto& extra = extras_[index];
                add(Control::Extra, extra.label, extra.value(context), extra.applied(context), extra.help,
                    !extra.enabled || extra.enabled(context), extra.disabled).extra = static_cast<int>(index);
            }
        }
        break;
    }
    case Tab::Audio: {
        const auto percent = [](int value) { return format("%d %%", value); };
        add(Control::MasterVolume, {"Master volume", "Genel ses"}, percent(master_volume_), percent(master_volume_),
            {"The original game's volume (same as the original SETTINGS screen). Applies now.",
             "Orijinal oyunun ses düzeyi (orijinal AYARLAR ekranıyla aynı). Hemen uygulanır."});
        add(Control::MusicVolume, {"Music volume", "Müzik sesi"}, percent(draft_.music_volume), percent(active_.music_volume),
            {"Menu, race and loading music. Applies now.", "Menü, yarış ve yükleme müziği. Hemen uygulanır."});
        add(Control::EffectsVolume, {"Effects volume", "Efekt sesi"}, percent(draft_.effects_volume), percent(active_.effects_volume),
            {"Engine, robot, crash, ambience and button sounds. Applies now.",
             "Motor, robot, çarpma, ortam ve düğme sesleri. Hemen uygulanır."});
        break;
    }
    case Tab::Controls: {
        const auto& keys = draft_.key_bindings;
        const bool original = keys == original_key_bindings, wasd = keys == wasd_key_bindings;
        const std::string layout(original ? t({"Original (arrows, D, S)", "Orijinal (oklar, D, S)"})
                                 : wasd ? t({"WASD (E car/robot, Q jump)", "WASD (E araç/robot, Q zıpla)"})
                                        : t({"Custom", "Özel"}));
        add(Control::Layout, {"Key layout", "Tuş düzeni"}, layout, "",
            {"Original keys or the optional WASD layout. Arrow keys always keep working.",
             "Orijinal tuşlar ya da isteğe bağlı WASD düzeni. Ok tuşları her zaman çalışır."});
        const std::array<Text, input_action_count> actions{{{"Accelerate", "Hızlan"}, {"Brake / reverse", "Fren / geri"},
            {"Steer left", "Sola dön"}, {"Steer right", "Sağa dön"}, {"Car / robot", "Araç / robot"},
            {"Jump / turbo", "Zıpla / turbo"}, {"Hand brake", "El freni"}, {"Camera", "Kamera"}}};
        for (unsigned action = 0; action < input_action_count; ++action) {
            auto& row = add(static_cast<Control>(static_cast<unsigned>(Control::Bind0) + action), actions[action],
                capture_ == static_cast<int>(action) ? std::string(t({"Press a key...", "Bir tuşa basın..."}))
                                                     : key_name(keys[action], turkish),
                key_name(original_key_bindings[action], turkish),
                {"Enter or click, then press the new key (Esc cancels). A key used elsewhere is swapped.",
                 "Enter ya da tıklayın, sonra yeni tuşa basın (Esc vazgeçer). Başka yerde kullanılan tuş takas edilir."});
            if (action < 4 && keys[action] != original_key_bindings[action])
                row.value += std::string(t({" + arrow", " + ok"}));
        }
        add(Control::ResetKeys, {"Restore original keys", "Orijinal tuşlara dön"}, std::string(t({"Reset", "Sıfırla"})), "",
            {"Restores the recovered original keyboard controls (also shown by the original F1 help).",
             "Kurtarılan orijinal klavye kontrollerini geri getirir (orijinal F1 yardımı da bunları gösterir)."});
        add(Control::Gamepad, {"Gamepad", "Oyun kolu"}, on_off(draft_.gamepad),
            std::string(gamepad_connected_ ? t({"Connected", "Bağlı"}) : t({"Not connected", "Bağlı değil"})),
            {"RT/LT drive, stick steers, A jump, B hand brake, X camera, Y car/robot, Start pause/resume, Back help.",
             "RT/LT sür, çubuk döner, A zıpla, B el freni, X kamera, Y araç/robot, Start duraklat/devam, Back yardım."});
        add(Control::Deadzone, {"Stick dead zone", "Çubuk ölü bölge"}, format("%d %%", draft_.gamepad_deadzone),
            format("%d %%", active_.gamepad_deadzone),
            {"Stick and trigger travel ignored before steering or throttle registers.",
             "Dönüş ya da gaz algılanmadan önce yok sayılan çubuk ve tetik hareketi."},
            draft_.gamepad, {"Turn the gamepad on first.", "Önce oyun kolunu açın."});
        add(Control::Vibration, {"Vibration", "Titreşim"}, on_off(draft_.vibration),
            std::string(rumble_ ? t({"Supported", "Destekleniyor"}) : t({"No rumble pad", "Titreşimli kol yok"})),
            {"Rumbles on collisions, scaled by the original impact camera shake.",
             "Çarpışmalarda, orijinal çarpma kamera sarsıntısına göre titrer."},
            draft_.gamepad, {"Turn the gamepad on first.", "Önce oyun kolunu açın."});
        break;
    }
    case Tab::Interface: {
        add(Control::Language, {"Settings language", "Ayar dili"}, draft_.language == "tr" ? "Türkçe" : "English",
            active_.language == "tr" ? "Türkçe" : "English",
            {"Language of this settings menu. The original game menus stay Turkish.",
             "Bu ayar menüsünün dili. Orijinal oyun menüleri Türkçe kalır."});
        const char* environment = std::getenv("C4_UI_PACK");
        const bool has_pack = !draft_.ui_pack.empty() || (environment && *environment) ||
                              bundled_pack_directory(current_executable(), "ui").has_value();
        const auto state = on_off(selected_ui_pack(draft_).has_value());
        const auto applied = selected_ui_pack(active_);
        add(Control::UiPack, {"Enhanced UI", "Gelişmiş arayüz"},
            draft_.ui_pack_mode == PackMode::Auto ? std::string(t({"Auto (", "Otomatik ("})) + state + ")"
                                                  : on_off(draft_.ui_pack_mode == PackMode::On),
            !applied ? on_off(false)
            : applied == bundled_pack_directory(current_executable(), "ui") ? std::string(t({"Bundled", "Oyunla gelen"}))
                                                                           : applied->filename().string(),
            {"AI-restored menu and HUD art bundled with the game. Auto is off for the Original preset. Applies after restart.",
             "Oyunla gelen, yapay zekâyla onarılmış menü ve gösterge çizimleri. Otomatik, Orijinal ayarında kapalıdır. "
             "Yeniden başlatınca uygulanır."},
            has_pack, {"The Enhanced UI pack files are missing from this installation.",
                       "Gelişmiş arayüz paketi dosyaları bu kurulumda eksik."});
        break;
    }
    case Tab::Status: {
        add(Control::StatusPage, {"Status page", "Durum sayfası"}, format("%u / %u", status_page_ + 1, status_pages_),
            std::string(t({"Read-only runtime data", "Salt okunur çalışma bilgisi"})),
            {"Actual renderer, capabilities and the last Apply result.", "Gerçek çizici, yetenekler ve son Uygula sonucu."});
        break;
    }
    }
    focus_ = std::clamp(focus_, 0, focus_count() - 1);
    if (!focusable(focus_)) move_focus(1);
    scroll(0); // Clamp to the new row count.
}

void GraphicsPanel::refresh_status() {
    const bool tr = draft_.language == "tr";
    status_ = std::string(t({"Actual renderer: ", "Gerçek çizici: "})) + name(backend_name_) + '\n';
    status_ += format(tr ? "Uygulanan hazır ayar: %s | İstenen temel: %s\n" : "Applied preset: %s | Requested base: %s\n",
                      name(quality::preset_name(effective_.effective_preset)).c_str(),
                      name(quality::preset_name(active_.graphics.preset)).c_str());
    status_ += format(tr ? "IT desteklenen: %u | IT etkin: %u\n" : "RT supported mask: %u | RT active mask: %u\n",
                      supported_rt_effects_, active_rt_effects_);
    status_ += format("MSAA: %u | FXAA: %s | SSAO: %s | PBR: %s\n", caps_.sample_count_mask,
                      name(caps_.fxaa ? "on" : "off").c_str(), name(caps_.ssao ? "on" : "off").c_str(),
                      name(caps_.pbr ? "on" : "off").c_str());
    status_ += format(tr ? "Gölge katmanı: %u | Gölge boyutu: %u\n" : "Shadow cascades: %u | Shadow size: %u\n",
                      caps_.max_shadow_cascades, caps_.max_shadow_size);
    status_ += format(tr ? "Üç doğrusal: %s | En çok anizotropi: %.2f | Uygulanan: %.2f\n"
                         : "Trilinear: %s | Maximum anisotropy: %.2f | Applied anisotropy: %.2f\n",
                      name(caps_.trilinear ? "on" : "off").c_str(), static_cast<double>(caps_.max_anisotropy),
                      static_cast<double>(effective_.anisotropy));
    status_ += format(tr ? "İç HDR: %s | Parıltı: %s | HDR ekran: %s\n" : "Internal HDR: %s | Bloom: %s | HDR display: %s\n",
                      name(caps_.internal_hdr ? "on" : "off").c_str(), name(caps_.bloom ? "on" : "off").c_str(),
                      name(caps_.hdr_display_output ? "on" : "off").c_str());
    status_ += format(tr ? "Geri dönüş bitleri: 0x%08x\n" : "Fallback bits: 0x%08x\n", effective_.fallbacks);
    status_ += format(tr ? "IT gürültü giderme: %s | Geçiş: %u\n" : "RT denoising: %s | Actual passes: %u\n",
                      name(quality::denoising_name(effective_.denoising)).c_str(), effective_.denoise_passes);
    const std::array<Text, 9> fallback_names{{
        {"MSAA samples unavailable", "MSAA örnekleri yok"}, {"FXAA unavailable", "FXAA yok"}, {"SSAO unavailable", "SSAO yok"},
        {"Raster shadows unavailable", "Gölgeler yok"}, {"PBR unavailable", "PBR yok"},
        {"Internal HDR/exposure/tone mapping unavailable", "İç HDR/pozlama/ton eşleme yok"}, {"Bloom unavailable", "Parıltı yok"},
        {"Texture filtering unavailable", "Doku süzme yok"}, {"RT denoising unavailable", "IT gürültü giderme yok"}}};
    for (unsigned i = 0; i < fallback_names.size(); ++i)
        if (effective_.fallbacks & (1u << i)) { status_.append(t(fallback_names[i])); status_ += '\n'; }
    status_ += t({"Capability reason:\n", "Yetenek nedeni:\n"});
    status_.append(capability_reason_.empty() ? t({"None reported.", "Bildirilmedi."}) : std::string_view(capability_reason_));
    status_ += t({"\nApply error:\n", "\nUygulama hatası:\n"});
    status_.append(apply_error_.empty() ? t({"None reported.", "Bildirilmedi."}) : std::string_view(apply_error_));
    status_ += t({"\nDisplay changes are validated by the native platform during Apply.\n"
                  "Internal HDR is not a promise of HDR display output.\n"
                  "Classic menu brightness remains unchanged.\n",
                  "\nEkran değişiklikleri Uygula sırasında yerel platformca doğrulanır.\n"
                  "İç HDR, HDR ekran çıkışı vaadi değildir.\n"
                  "Klasik menü parlaklığı değişmez.\n"});
    status_lines_.clear();
    const auto columns = static_cast<std::size_t>(560*resources_.scale_x()/.625f/font_width[resources_.tier()]);
    std::size_t begin = 0;
    while (begin < status_.size()) {
        status_lines_.push_back(begin);
        const auto newline = status_.find('\n', begin);
        auto end = std::min(begin + columns, newline == std::string::npos ? status_.size() : newline + 1);
        while (end < status_.size() && end > begin && (static_cast<unsigned char>(status_[end]) & 0xc0u) == 0x80u) --end;
        begin = end;
    }
    status_lines_.push_back(status_.size());
    const auto count = status_lines_.size() - 1;
    status_pages_ = std::max(1u, static_cast<unsigned>((count + status_rows() - 1) / status_rows()));
    status_page_ = std::min(status_page_, status_pages_ - 1);
}

void GraphicsPanel::live_changed() {
    copy_live_settings(active_, draft_);
    live_request_ = draft_;
    refresh_rows();
}

void GraphicsPanel::change(Control control, int direction) {
    auto& g = draft_.graphics;
    const bool changing_backend = draft_.renderer != active_.renderer;
    auto toggle = [&](std::optional<bool>& field, bool available) {
        cycle(field, 2, direction, [available, changing_backend](bool value) { return !value || available || changing_backend; });
    };
    switch (control) {
    case Control::WindowMode: {
        const int current = !draft_.fullscreen ? 0 : draft_.fullscreen_mode == FullscreenMode::Borderless ? 1 : 2;
        const int next = step(current, direction, 3);
        draft_.fullscreen = next != 0;
        draft_.fullscreen_mode = next == 2 ? FullscreenMode::Exclusive : FullscreenMode::Borderless;
        // Exclusive fullscreen only offers real display modes: snap to the desktop mode if needed.
        const auto has_mode = [&](int width, int height) {
            return std::any_of(display_.modes.begin(), display_.modes.end(), [&](const DisplayMode& mode) {
                return mode.width == width && mode.height == height; });
        };
        if (next == 2 && !display_.modes.empty() && !has_mode(draft_.width, draft_.height)) {
            const bool desktop = has_mode(display_.desktop_width, display_.desktop_height);
            draft_.width = desktop ? display_.desktop_width : display_.modes.front().width;
            draft_.height = desktop ? display_.desktop_height : display_.modes.front().height;
        }
        if (next != 2) draft_.refresh_rate = 0;
        break;
    }
    case Control::Resolution: {
        const auto sizes = resolutions();
        const auto index = step(index_of(sizes, std::array{draft_.width, draft_.height}), direction, sizes.size());
        draft_.width = sizes[static_cast<std::size_t>(index)][0];
        draft_.height = sizes[static_cast<std::size_t>(index)][1];
        const auto rates = refresh_rates();
        if (index_of(rates, draft_.refresh_rate) < 0) draft_.refresh_rate = 0;
        break;
    }
    case Control::Refresh: {
        const auto rates = refresh_rates();
        draft_.refresh_rate = rates[static_cast<std::size_t>(step(index_of(rates, draft_.refresh_rate), direction, rates.size()))];
        break;
    }
    case Control::Vsync: draft_.vsync = !draft_.vsync; break;
    case Control::FrameInterpolation:
        draft_.frame_interpolation = static_cast<c4::FrameInterpolation>(
            step(static_cast<int>(draft_.frame_interpolation), direction, 3));
        live_changed(); return;
    case Control::FrameLimit:
        draft_.frame_limit = frame_limits[static_cast<std::size_t>(step(index_of(frame_limits, draft_.frame_limit), direction, frame_limits.size()))];
        break;
    case Control::Profile: {
        const int current = static_cast<int>(quality::requested_profile(g));
        set_profile(static_cast<quality::Preset>((current + direction + 4) % 4));
        break;
    }
    case Control::Backend: draft_.renderer = draft_.renderer == "vulkan" ? "opengl" : "vulkan"; custom(); break;
    case Control::Filtering:
        cycle(g.texture_filtering, 3, direction, [&](quality::TextureFiltering value) {
            return changing_backend || value == quality::TextureFiltering::Original ||
                   (caps_.trilinear && (value != quality::TextureFiltering::Anisotropic || caps_.max_anisotropy > 1.f));
        }); break;
    case Control::Samples: {
        constexpr std::array<unsigned, 5> samples{0, 1, 2, 4, 8};
        int index = index_of(samples, g.samples.value_or(0));
        if (index < 0) index = 0;
        do { index = (index + direction + 5) % 5; } while (index && !changing_backend && !(caps_.sample_count_mask & samples[static_cast<unsigned>(index)]));
        if (index) g.samples = samples[static_cast<unsigned>(index)]; else g.samples.reset();
        break;
    }
    case Control::PostAA: cycle(g.post_aa, 2, direction, [&](quality::PostAA value) { return changing_backend || value == quality::PostAA::Off || caps_.fxaa; }); break;
    case Control::Ssao: toggle(g.ssao, caps_.ssao); break;
    case Control::Shadows:
        cycle(g.shadows, 3, direction, [&](quality::ShadowQuality value) {
            if (changing_backend || value == quality::ShadowQuality::Off) return true;
            return value == quality::ShadowQuality::High ? caps_.max_shadow_cascades >= 4 && caps_.max_shadow_size >= 2048 :
                   caps_.max_shadow_cascades >= 1 && caps_.max_shadow_size >= 256;
        }); break;
    case Control::Pbr: toggle(g.pbr, caps_.pbr); break;
    case Control::InternalHdr: toggle(g.internal_hdr, caps_.internal_hdr); break;
    case Control::Bloom: toggle(g.bloom, caps_.bloom && caps_.internal_hdr); break;
    case Control::Exposure:
        if (changing_backend || caps_.internal_hdr) g.exposure_ev = std::clamp(g.exposure_ev.value_or(0.f) + static_cast<float>(direction) * .25f, -10.f, 10.f);
        break;
    case Control::ToneMapping:
        cycle(g.tone_mapping, 3, direction, [&](quality::ToneMapping) { return changing_backend || caps_.internal_hdr; }); break;
    case Control::Reflections: case Control::RayShadows: case Control::GlobalIllumination: {
        const auto bit = 1u << (static_cast<unsigned>(control) - static_cast<unsigned>(Control::Reflections));
        if ((draft_.rt_effects & bit) || (supported_rt_effects_ & bit) || (changing_backend && draft_.renderer == "vulkan")) {
            draft_.rt_effects ^= bit; custom();
        }
        break;
    }
    case Control::Denoising:
        cycle(g.denoising, 3, direction, [&](quality::Denoising value) {
            return value == quality::Denoising::Off || (draft_.rt_effects != 0 &&
                   (changing_backend || (caps_.temporal_denoise && (value != quality::Denoising::High || caps_.high_quality_denoise))));
        }); break;
    case Control::SourceAtq: case Control::SourceMtq: case Control::SourceStq: case Control::SourceCgm:
    case Control::SourceShq: case Control::SourceAno: case Control::SourceBloom: {
        const auto i = static_cast<unsigned>(control) - static_cast<unsigned>(Control::SourceAtq);
        auto& value = draft_.source_profile.*source_members[i];
        const int maximum = source_max[i][0];
        if (source_max[i][1]) { // Auto (preset default) precedes explicit 0..maximum.
            bool& explicit_value = *source_selector_explicit(draft_, source_members[i]);
            const int index = step(explicit_value ? value + 1 : 0, direction, static_cast<std::size_t>(maximum) + 2);
            explicit_value = index != 0;
            value = static_cast<std::uint8_t>(index ? index - 1 : 0);
        } else value = static_cast<std::uint8_t>(step(value, direction, static_cast<std::size_t>(maximum) + 1));
        break;
    }
    case Control::MasterVolume:
        master_volume_ = std::clamp(master_volume_ + direction * 10, 0, 100);
        master_request_ = master_volume_;
        break;
    case Control::MusicVolume: draft_.music_volume = std::clamp(draft_.music_volume + direction * 10, 0, 100); live_changed(); return;
    case Control::EffectsVolume: draft_.effects_volume = std::clamp(draft_.effects_volume + direction * 10, 0, 100); live_changed(); return;
    case Control::Layout:
        draft_.key_bindings = draft_.key_bindings == original_key_bindings ? wasd_key_bindings : original_key_bindings;
        live_changed(); return;
    case Control::Bind0: case Control::Bind1: case Control::Bind2: case Control::Bind3:
    case Control::Bind4: case Control::Bind5: case Control::Bind6: case Control::Bind7:
        capture_ = static_cast<int>(control) - static_cast<int>(Control::Bind0);
        notice_ = {};
        break;
    case Control::ResetKeys: draft_.key_bindings = original_key_bindings; live_changed(); return;
    case Control::Gamepad: draft_.gamepad = !draft_.gamepad; live_changed(); return;
    case Control::Deadzone: draft_.gamepad_deadzone = std::clamp(draft_.gamepad_deadzone + direction * 5, 5, 90); live_changed(); return;
    case Control::Vibration: draft_.vibration = !draft_.vibration; live_changed(); return;
    case Control::Language:
        draft_.language = draft_.language == "tr" ? "en" : "tr";
        refresh_status();
        live_changed(); return;
    case Control::UiPack:
        draft_.ui_pack_mode = static_cast<PackMode>((static_cast<int>(draft_.ui_pack_mode) + direction + 3) % 3);
        notice_ = {"Saved. The UI pack change applies after restart.", "Kaydedildi. Arayüz paketi değişikliği yeniden başlatınca uygulanır."};
        live_changed(); return;
    case Control::StatusPage:
        status_page_ = static_cast<unsigned>(step(static_cast<int>(status_page_), direction, status_pages_)); break;
    case Control::Header: case Control::Extra: case Control::Count: break;
    }
    refresh_rows();
}

void GraphicsPanel::capture(std::uint16_t key) {
    const auto action = static_cast<std::size_t>(capture_);
    capture_ = -1;
    auto bindings = draft_.key_bindings;
    const auto previous = bindings[action];
    for (auto& binding : bindings) if (binding == key) binding = previous; // Swap a key used elsewhere.
    bindings[action] = key;
    if (!key_bindings_error(bindings).empty()) {
        notice_ = {"That key cannot be used: Enter, Esc, Tab, F1 and other actions' arrow keys are reserved.",
                   "Bu tuş kullanılamaz: Enter, Esc, Tab, F1 ve başka işlemlerin ok tuşları ayrılmıştır."};
        refresh_rows();
        return;
    }
    draft_.key_bindings = bindings;
    notice_ = {"Key saved.", "Tuş kaydedildi."};
    live_changed();
}

void GraphicsPanel::apply() {
    if (pending_ || request_ || keep_deadline_) return;
    // Capabilities belong to the initialized backend, not a prospective restart.
    // Core validates a different backend transaction before committing state.
    if ((draft_.graphics.backend_override && draft_.renderer == active_.renderer &&
         (draft_.rt_effects & ~supported_rt_effects_) != 0) ||
        (draft_.rt_effects && draft_.renderer != "vulkan")) {
        apply_error_ = draft_.rt_effects && draft_.renderer != "vulkan" ? "Ray effects require the Vulkan backend." : "Requested ray effects are not supported by the initialized runtime.";
        if (!capability_reason_.empty()) { apply_error_ += "\n"; apply_error_ += capability_reason_; }
        notice_ = {"Apply refused; see STATUS.", "Uygulanmadı; DURUM sekmesine bakın."};
        refresh_status(); refresh_rows();
        return;
    }
    const bool display = display_settings_differ(draft_, active_);
    if (display) { keep_previous_ = active_; awaiting_keep_ = true; }
    request_ = GraphicsRequest{draft_, display};
    pending_ = true;
    notice_ = {"Applying...", "Uygulanıyor..."};
    refresh_rows();
}
void GraphicsPanel::revert_display() {
    keep_deadline_.reset();
    auto previous = active_;
    copy_display_settings(previous, keep_previous_);
    draft_ = previous;
    request_ = GraphicsRequest{previous, false};
    pending_ = reverting_ = true;
    notice_ = {"Restoring the previous display settings...", "Önceki ekran ayarlarına dönülüyor..."};
    refresh_rows();
}
void GraphicsPanel::keep_display() {
    keep_deadline_.reset();
    kept_ = true;
    notice_ = {"Display settings kept and saved.", "Ekran ayarları korundu ve kaydedildi."};
    refresh_rows();
}
void GraphicsPanel::tick(Clock::time_point now) {
    now_ = now;
    if (keep_deadline_ && now >= *keep_deadline_) revert_display();
}
std::optional<GraphicsRequest> GraphicsPanel::take_request() { return std::exchange(request_, std::nullopt); }
std::optional<c4::Settings> GraphicsPanel::take_live_request() { return std::exchange(live_request_, std::nullopt); }
std::optional<int> GraphicsPanel::take_master_volume() noexcept { return std::exchange(master_request_, std::nullopt); }
bool GraphicsPanel::take_display_kept() noexcept { return std::exchange(kept_, false); }

GraphicsPanel::Hit GraphicsPanel::hit(float x, float y) const noexcept {
    x *= .625f/resources_.scale_x();
    y *= .625f/resources_.scale_y();
    if (keep_deadline_) {
        if (y < prompt_button_y || y >= prompt_button_y + button_h) return {};
        for (int i = 0; i < 2; ++i)
            if (x >= prompt_button_x[static_cast<unsigned>(i)] && x < prompt_button_x[static_cast<unsigned>(i)] + prompt_button_w) return {i, 1};
        return {};
    }
    if (x < tab_x || x >= tab_x + tab_w * tab_count) return {};
    if (y >= tab_y && y < tab_y + tab_h) return {static_cast<int>((x - tab_x) / tab_w), 1};
    const auto shown = std::min(visible_rows, row_count_ - std::min(scroll_, row_count_));
    if (y >= row_top && y < row_top + static_cast<float>(shown) * row_height) {
        const int focus = static_cast<int>(tab_count + scroll_) + static_cast<int>((y - row_top) / row_height);
        return focusable(focus) ? Hit{focus, x < (value_x + value_end) * .5f ? -1 : 1} : Hit{};
    }
    if (y >= button_y && y < button_y + button_h)
        for (unsigned i = 0; i < button_x.size(); ++i)
            if (x >= button_x[i] && x < button_x[i] + button_w) return {first_button() + static_cast<int>(i), 1};
    return {};
}
void GraphicsPanel::activate(int focus, int direction, bool select) {
    if (focus < static_cast<int>(tab_count)) { select_tab(static_cast<unsigned>(focus)); return; }
    const auto index = static_cast<unsigned>(focus) - tab_count;
    if (index < row_count_) {
        const auto& row = rows_[index];
        if (!row.enabled) return;
        const bool bind = row.control >= Control::Bind0 && row.control <= Control::Bind7;
        if (bind && !select) return; // Left/Right never start key capture.
        const bool live = row.control >= Control::MasterVolume && row.control <= Control::UiPack;
        if (row.control == Control::Extra) {
            const auto& extra = extras_[static_cast<std::size_t>(row.extra)];
            if (pending_ && !extra.live) return;
            quality::GraphicSettings preset_only;
            preset_only.preset = draft_.graphics.preset;
            const auto preset = quality::resolve_graphics(preset_only, caps_);
            extra.change(draft_, row_context(preset), direction);
            if (extra.live) live_changed();
            else refresh_rows();
        } else if (!pending_ || live || row.control == Control::StatusPage) change(row.control, direction);
        return;
    }
    switch (index - row_count_) {
    case 0: apply(); break;
    case 1:
        if (!pending_) { draft_ = active_; notice_ = {}; refresh_rows(); }
        break;
    case 2: close(); break;
    default: break;
    }
}
void GraphicsPanel::input(const MenuInput& input) {
    if (!open_) return;
    if (keep_deadline_) {
        if (input.escape_pressed) { revert_display(); return; }
        if (input.left || input.right || input.tab || input.up || input.down) prompt_focus_ ^= 1;
        if (input.enter) { prompt_focus_ ? revert_display() : keep_display(); return; }
        if (input.pointer_pressed) {
            pressed_ = input.pointer_inside ? hit(input.x, input.y).focus : -1;
            if (pressed_ >= 0) prompt_focus_ = pressed_;
        }
        if (input.pointer_released) {
            const int target = input.pointer_inside ? hit(input.x, input.y).focus : -1;
            const int pressed = std::exchange(pressed_, -1);
            if (pressed >= 0 && pressed == target) pressed ? revert_display() : keep_display();
        }
        return;
    }
    if (capture_ >= 0) {
        if (input.escape_pressed || input.key_pressed == 41) { capture_ = -1; refresh_rows(); return; }
        if (input.key_pressed) capture(input.key_pressed);
        return;
    }
    if (input.escape_pressed) { close(); return; }
    if (input.page_left || input.page_right) {
        select_tab((tab_ + (input.page_left ? tab_count - 1 : 1)) % tab_count);
        focus_ = static_cast<int>(tab_);
    }
    if (input.tab) {
        focus_ = (focus_ + (input.shift ? -1 : 1) + focus_count()) % focus_count();
        if (!focusable(focus_)) move_focus(input.shift ? -1 : 1);
        follow_focus();
    }
    if (input.up || input.down) {
        if (focus_ < static_cast<int>(tab_count)) {
            focus_ = input.down ? (row_count_ ? static_cast<int>(tab_count) : first_button()) : focus_count() - 1;
            if (!focusable(focus_)) move_focus(1);
        } else {
            const int direction = input.down ? 1 : -1;
            focus_ += direction;
            while (focus_ >= static_cast<int>(tab_count) && focus_ < focus_count() && !focusable(focus_)) focus_ += direction;
            if (focus_ < static_cast<int>(tab_count) || focus_ >= focus_count()) focus_ = static_cast<int>(tab_);
        }
        follow_focus();
    }
    if (input.wheel) scroll(-input.wheel * 3);
    if (input.left || input.right) {
        const int direction = input.left ? -1 : 1;
        if (focus_ < static_cast<int>(tab_count)) {
            select_tab((tab_ + (direction < 0 ? tab_count - 1 : 1)) % tab_count);
            focus_ = static_cast<int>(tab_);
        } else if (focus_ < first_button()) activate(focus_, direction, false);
        else focus_ = first_button() + (focus_ - first_button() + direction + 3) % 3;
    }
    if (input.enter) activate(focus_, 1, true);
    if (input.pointer_pressed) {
        const auto target = input.pointer_inside ? hit(input.x, input.y) : Hit{};
        pressed_ = target.focus; pressed_direction_ = target.direction;
        if (pressed_ >= 0) focus_ = pressed_;
    }
    if (input.pointer_released) {
        const auto target = input.pointer_inside ? hit(input.x, input.y) : Hit{};
        const int pressed = std::exchange(pressed_, -1);
        if (pressed >= 0 && target.focus == pressed) activate(pressed, pressed_direction_, true);
    }
}

bool GraphicsPanel::focusable(int focus) const noexcept {
    const int row = focus - static_cast<int>(tab_count);
    return focus >= 0 && focus < focus_count() &&
           (row < 0 || row >= static_cast<int>(row_count_) || rows_[static_cast<unsigned>(row)].control != Control::Header);
}
void GraphicsPanel::move_focus(int direction) {
    for (int n = 0; n < focus_count() && !focusable(focus_); ++n)
        focus_ = (focus_ + direction + focus_count()) % focus_count();
}
void GraphicsPanel::scroll(int rows) noexcept {
    const int maximum = std::max(0, static_cast<int>(row_count_) - static_cast<int>(visible_rows));
    scroll_ = static_cast<unsigned>(std::clamp(static_cast<int>(scroll_) + rows, 0, maximum));
}
void GraphicsPanel::follow_focus() noexcept {
    const int row = focus_ - static_cast<int>(tab_count);
    if (row < 0 || row >= static_cast<int>(row_count_)) return;
    // A group title directly above the first focusable row stays visible with it.
    int top = row;
    if (top > 0 && rows_[static_cast<unsigned>(top - 1)].control == Control::Header) --top;
    if (top < static_cast<int>(scroll_)) scroll_ = static_cast<unsigned>(top);
    else if (row >= static_cast<int>(scroll_ + visible_rows)) scroll_ = static_cast<unsigned>(row) - visible_rows + 1;
    scroll(0);
}
unsigned GraphicsPanel::status_rows() const noexcept {
    return static_cast<unsigned>(240*resources_.scale_y()/.625f/font_height[resources_.tier()]);
}
std::vector<std::string> GraphicsPanel::wrap(std::string_view value, float width) const {
    const auto columns = static_cast<std::size_t>(width*resources_.scale_x()/.625f/font_width[resources_.tier()]);
    std::vector<std::string> lines;
    while (!value.empty()) {
        std::size_t end = 0, count = 0, cut = std::string_view::npos;
        while (end < value.size() && count < columns) {
            if (value[end] == ' ') cut = end;
            ++end;
            while (end < value.size() && (static_cast<unsigned char>(value[end]) & 0xc0u) == 0x80u) ++end;
            ++count;
        }
        if (end < value.size() && cut != std::string_view::npos) end = cut;
        lines.emplace_back(value.substr(0, end));
        value.remove_prefix(end);
        while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
    }
    return lines;
}
void GraphicsPanel::text(Painter& painter, std::string_view value, float x, float y, float alpha, bool centered) const {
    painter.bitmap_text(font_,font_width[resources_.tier()],font_height[resources_.tier()],value,
                        x*resources_.scale_x()/.625f,y*resources_.scale_y()/.625f,centered,false,alpha);
}
void GraphicsPanel::draw(Painter& painter) {
    if (!open_) return;
    const auto old_layer = painter.layer;
    painter.set_layer(1000);
    auto solid = [&](float x, float y, float width, float height, std::array<float,4> color) {
        painter.solid(white_,x*resources_.scale_x()/.625f,y*resources_.scale_y()/.625f,
                      width*resources_.scale_x()/.625f,height*resources_.scale_y()/.625f,color);
    };
    const float line = static_cast<float>(font_height[resources_.tier()])*.625f/resources_.scale_y();
    solid(panel_x,panel_y,panel_w,panel_h,{.025f,.035f,.045f,.98f});
    solid(panel_x,panel_y,panel_w,2,{.7f,.82f,.85f,1});
    text(painter, t({"SETTINGS", "AYARLAR"}), 24, 22);
    text(painter, std::string(t({"Preset: ", "Hazır ayar: "})) + name(quality::preset_name(quality::requested_profile(draft_.graphics))) +
                  "  |  " + std::string(t({"Renderer: ", "Çizici: "})) + name(backend_name_), 200, 22);
    const std::array<Text, tab_count> tabs{{{"DISPLAY", "EKRAN"}, {"GRAPHICS", "GRAFİK"}, {"EFFECTS", "EFEKTLER"},
        {"AUDIO", "SES"}, {"CONTROLS", "KONTROLLER"}, {"INTERFACE", "ARAYÜZ"}, {"STATUS", "DURUM"}}};
    for (unsigned i = 0; i < tab_count; ++i) {
        const float x = tab_x + static_cast<float>(i) * tab_w;
        solid(x,tab_y,tab_w-3,tab_h,i == tab_ ? std::array<float,4>{.12f,.25f,.30f,1} : std::array<float,4>{.07f,.09f,.11f,1});
        if (focus_ == static_cast<int>(i)) solid(x,tab_y+tab_h-2,tab_w-3,2,{1,1,1,1});
        text(painter, t(tabs[i]), x + (tab_w - 3) * .5f, tab_y + (tab_h - line) * .5f, 1, true);
    }
    if (tab() != Tab::Status) {
        text(painter, t({"OPTION", "SEÇENEK"}), label_x, 66);
        text(painter, t({"SETTING  < / >", "AYAR  < / >"}), value_x, 66);
        text(painter, tab() == Tab::Controls ? t({"ORIGINAL / STATE", "ORİJİNAL / DURUM"}) : t({"CURRENT", "GEÇERLİ"}), applied_x, 66);
    }
    const unsigned shown = std::min(visible_rows, row_count_ - std::min(scroll_, row_count_));
    for (unsigned i = scroll_; i < scroll_ + shown; ++i) {
        const auto& row = rows_[i];
        const float y = row_top + static_cast<float>(i - scroll_) * row_height;
        const float ty = y + (row_height - 1 - line) * .5f;
        if (row.control == Control::Header) {
            solid(label_x-8,y+row_height-3,panel_w-16,1,{.25f,.45f,.52f,1});
            text(painter, row.label, label_x-4, ty, .85f);
            continue;
        }
        const bool focused = focus_ == static_cast<int>(tab_count + i);
        solid(label_x-8,y,panel_w-16,row_height-1,focused ? std::array<float,4>{.12f,.22f,.27f,1} : std::array<float,4>{.055f,.07f,.085f,1});
        const float alpha = row.enabled ? 1.f : .45f;
        text(painter, row.label, label_x, ty, alpha);
        if (row.enabled && row.control != Control::ResetKeys) { text(painter, "<", value_x, ty, alpha); text(painter, ">", value_end - 6, ty, alpha); }
        text(painter, row.value, value_x + 14, ty, alpha);
        text(painter, row.applied, applied_x, ty, alpha);
    }
    if (row_count_ > visible_rows) { // Scroll indicator: track and thumb along the row area's right edge.
        const float track = static_cast<float>(visible_rows) * row_height - 1, x = panel_x + panel_w - 7;
        const float thumb = std::max(12.f, track * static_cast<float>(visible_rows) / static_cast<float>(row_count_));
        const float offset = (track - thumb) * static_cast<float>(scroll_) / static_cast<float>(row_count_ - visible_rows);
        solid(x,row_top,3,track,{.07f,.09f,.11f,1});
        solid(x,row_top+offset,3,thumb,{.45f,.7f,.8f,1});
    }
    if (tab() == Tab::Status) {
        const auto begin = static_cast<std::size_t>(status_page_) * status_rows();
        const auto end = std::min(begin + status_rows(), status_lines_.size() - 1);
        for (auto index = begin; index < end; ++index) {
            auto value = std::string_view(status_).substr(status_lines_[index], status_lines_[index + 1] - status_lines_[index]);
            if (!value.empty() && value.back() == '\n') value.remove_suffix(1);
            text(painter,value,label_x,row_top+row_height+4+static_cast<float>(index-begin)*line);
        }
    }
    // Help for the focused row; disabled rows explain why.
    const int focused_row = focus_ - static_cast<int>(tab_count);
    std::string help;
    if (focused_row >= 0 && focused_row < static_cast<int>(row_count_)) help = rows_[static_cast<unsigned>(focused_row)].help;
    else if (focus_ >= first_button()) {
        const std::array<Text, 3> button_help{{
            {"Apply display and graphics changes. Audio, controls and interface apply immediately.",
             "Ekran ve grafik değişikliklerini uygular. Ses, kontroller ve arayüz hemen uygulanır."},
            {"Discard display and graphics changes that were not applied.", "Uygulanmamış ekran ve grafik değişikliklerini atar."},
            {"Return to the game menu. Unapplied display and graphics changes are discarded.",
             "Oyun menüsüne döner. Uygulanmamış ekran ve grafik değişiklikleri atılır."}}};
        help = t(button_help[static_cast<unsigned>(focus_ - first_button())]);
    }
    if (tab() != Tab::Status) {
        const auto lines = wrap(help, panel_w - 32);
        for (std::size_t i = 0; i < std::min<std::size_t>(lines.size(), 2); ++i)
            text(painter, lines[i], label_x, help_y + static_cast<float>(i) * (line + 2), .85f);
    }
    std::string notice(capture_ >= 0 ? t({"Press the new key now. Esc cancels.", "Yeni tuşa şimdi basın. Esc vazgeçer."})
                                     : t(notice_));
    if (notice.empty() && pending_) notice = t({"Applying...", "Uygulanıyor..."});
    text(painter, notice, label_x, notice_y);
    const std::array<Text, 3> buttons{{{"APPLY", "UYGULA"}, {"REVERT", "GERİ AL"}, {"BACK", "GERİ"}}};
    for (unsigned i = 0; i < buttons.size(); ++i) {
        const bool focused = focus_ == first_button() + static_cast<int>(i);
        solid(button_x[i],button_y,button_w,button_h,focused ? std::array<float,4>{.18f,.30f,.35f,1} : std::array<float,4>{.12f,.18f,.21f,1});
        if (focused) solid(button_x[i],button_y+button_h-2,button_w,2,{1,1,1,1});
        text(painter, t(buttons[i]), button_x[i] + button_w * .5f, button_y + (button_h - line) * .5f,
             pending_ && i != 2 ? .5f : 1.f, true);
    }
    text(painter, t({"UP/DOWN row | LEFT/RIGHT change | ENTER select | Q/E or LB/RB tab | ESC back",
                     "YUKARI/AŞAĞI satır | SOL/SAĞ değiştir | ENTER seç | Q/E ya da LB/RB sekme | ESC geri"}), label_x, 442, .8f);
    if (keep_deadline_) {
        solid(0,0,640,480,{0,0,0,.55f});
        solid(prompt_x,prompt_y,prompt_w,prompt_h,{.04f,.06f,.08f,1});
        solid(prompt_x,prompt_y,prompt_w,2,{.95f,.75f,.25f,1});
        text(painter, t({"Keep these display settings?", "Bu ekran ayarları kalsın mı?"}), 320, prompt_y + 18, 1, true);
        const auto left = std::chrono::ceil<std::chrono::seconds>(*keep_deadline_ - now_).count();
        text(painter, format(t({"Reverting in %lld s", "%lld sn içinde geri dönülecek"}).data(), static_cast<long long>(std::max<decltype(left)>(0, left))),
             320, prompt_y + 40, 1, true);
        const std::array<Text, 2> choices{{{"KEEP", "KORU"}, {"REVERT", "GERİ DÖN"}}};
        for (unsigned i = 0; i < 2; ++i) {
            const bool focused = prompt_focus_ == static_cast<int>(i);
            solid(prompt_button_x[i],prompt_button_y,prompt_button_w,button_h,focused ? std::array<float,4>{.18f,.30f,.35f,1} : std::array<float,4>{.12f,.18f,.21f,1});
            if (focused) solid(prompt_button_x[i],prompt_button_y+button_h-2,prompt_button_w,2,{1,1,1,1});
            text(painter, t(choices[i]), prompt_button_x[i] + prompt_button_w * .5f, prompt_button_y + (button_h - line) * .5f, 1, true);
        }
    }
    painter.set_layer(old_layer);
}

} // namespace c4::ui
