#pragma once

#include "core/settings.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Rows of the settings panel's EFFECTS tab that belong to one Enhanced area.
// Each area owns exactly one function below, defined in its own file
// GraphicsPanelRows<Area>.cpp, so areas never edit each other's code:
//
//   void particles(std::vector<Row>& rows) {
//       rows.push_back(toggle({"Soft particles", "Yumuşak parçacıklar"},
//                             {"Help shown for the focused row.", "Odaktaki satırın yardımı."},
//                             &GraphicSettings::soft_particles, &ResolvedGraphics::soft_particles));
//   }
//
// The panel draws the group header, keeps the draft/Apply transaction, scrolls,
// greys disabled rows and shows `disabled` help for them. Rows are rebuilt from
// the descriptors on every panel refresh; descriptors are created once.
namespace c4::ui::panel_rows {

enum class Group : unsigned char { Materials, Lighting, WaterSky, PostDisplay, Particles, Textures, RayTracing };
inline constexpr std::size_t group_count = 7;

struct Text { std::string_view en, tr; };

// English option names shown localized (on/off, preset and enum names).
std::string display_name(std::string_view english, bool turkish);

struct Context {
    const c4::Settings& draft;  // Pending settings: what Apply will request.
    const c4::Settings& active; // Applied settings.
    const rendering::quality::GraphicsCapabilities& caps;   // Active renderer's real capabilities.
    const rendering::quality::ResolvedGraphics& effective;  // What the active renderer runs now.
    const rendering::quality::ResolvedGraphics& preset;     // The draft preset alone (inherited values).
    bool changing_backend{}; // Draft renderer differs: capabilities are unknown until Apply.
    bool turkish{};

    std::string_view t(Text text) const noexcept { return turkish ? text.tr : text.en; }
    std::string name(std::string_view english) const { return display_name(english, turkish); }
    std::string on_off(bool value) const { return name(value ? "on" : "off"); }
    std::string inherited(const std::string& value) const { return std::string(t({"Preset: ", "Hazır: "})) + value; }
};

struct Row {
    Text label, help;
    Text disabled; // Help shown instead when enabled() is false.
    std::function<std::string(const Context&)> value;   // SETTING column (the draft).
    std::function<std::string(const Context&)> applied; // CURRENT column (what runs now).
    std::function<bool(const Context&)> enabled;        // Empty: always enabled.
    std::function<void(c4::Settings& draft, const Context&, int direction)> change; // direction -1 or +1.
    // Live rows edit a copy_live_settings() field: applied and saved at once, no Apply,
    // and editable while a renderer change is pending.
    bool live{};
};

// Steps an optional override through: preset (unset), value 0 .. count-1, skipping
// values `allowed` rejects. Unset always stays reachable.
template<class T, class Allowed>
void cycle(std::optional<T>& value, unsigned count, int direction, Allowed allowed) {
    int index = value ? static_cast<int>(*value) + 1 : 0;
    for (unsigned n = 0; n <= count; ++n) {
        index = (index + direction + static_cast<int>(count) + 1) % (static_cast<int>(count) + 1);
        if (!index) { value.reset(); return; }
        const auto next = static_cast<T>(index - 1);
        if (allowed(next)) { value = next; return; }
    }
}

// On/off row for an optional<bool> GraphicSettings override: Preset -> Off -> On.
// `resolved` is the matching ResolvedGraphics field shown as CURRENT. Without
// `available` (or while the renderer is changing) On is always selectable.
Row toggle(Text label, Text help,
           std::optional<bool> rendering::quality::GraphicSettings::* setting,
           bool rendering::quality::ResolvedGraphics::* resolved,
           std::function<bool(const Context&)> available = {}, Text unavailable = {});

void materials(std::vector<Row>& rows);    // GraphicsPanelRowsMaterials.cpp
void lighting(std::vector<Row>& rows);     // GraphicsPanelRowsLighting.cpp
void water_sky(std::vector<Row>& rows);    // GraphicsPanelRowsWaterSky.cpp
void post_display(std::vector<Row>& rows); // GraphicsPanelRowsPostDisplay.cpp
void particles(std::vector<Row>& rows);    // GraphicsPanelRowsParticles.cpp
void textures(std::vector<Row>& rows);     // GraphicsPanelRowsTextures.cpp
void ray_tracing(std::vector<Row>& rows);  // GraphicsPanelRowsRayTracing.cpp

} // namespace c4::ui::panel_rows
