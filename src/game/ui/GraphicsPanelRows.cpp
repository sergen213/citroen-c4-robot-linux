#include "GraphicsPanelRows.hpp"

#include <array>
#include <cctype>
#include <utility>

namespace c4::ui::panel_rows {

std::string display_name(std::string_view english, bool turkish) {
    if (!turkish) {
        std::string out(english);
        if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
        if (out == "Fxaa" || out == "Aces") for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (out == "Opengl") out = "OpenGL";
        return out;
    }
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 18> names{{
        {"original", "Orijinal"}, {"enhanced", "Gelişmiş"}, {"ultra", "Ultra"}, {"custom", "Özel"},
        {"trilinear", "Üç doğrusal"}, {"anisotropic", "Anizotropik"}, {"off", "Kapalı"}, {"on", "Açık"},
        {"fxaa", "FXAA"}, {"low", "Düşük"}, {"high", "Yüksek"}, {"standard", "Standart"},
        {"reinhard", "Reinhard"}, {"aces", "ACES"}, {"neutral", "Nötr"}, {"opengl", "OpenGL"}, {"vulkan", "Vulkan"},
        {"unknown", "Bilinmiyor"}}};
    for (const auto& [en, tr] : names) if (en == english) return std::string(tr);
    return std::string(english);
}

Row toggle(Text label, Text help,
           std::optional<bool> rendering::quality::GraphicSettings::* setting,
           bool rendering::quality::ResolvedGraphics::* resolved,
           std::function<bool(const Context&)> available, Text unavailable) {
    Row row;
    row.label = label;
    row.help = help;
    row.disabled = unavailable;
    row.value = [setting, resolved](const Context& c) {
        const auto& value = c.draft.graphics.*setting;
        return value ? c.on_off(*value) : c.inherited(c.on_off(c.preset.*resolved));
    };
    row.applied = [resolved](const Context& c) { return c.on_off(c.effective.*resolved); };
    if (available) row.enabled = [available](const Context& c) { return c.changing_backend || available(c); };
    row.change = [setting, available](c4::Settings& draft, const Context& c, int direction) {
        const bool on_allowed = !available || c.changing_backend || available(c);
        cycle(draft.graphics.*setting, 2, direction, [on_allowed](bool value) { return !value || on_allowed; });
    };
    return row;
}

} // namespace c4::ui::panel_rows
