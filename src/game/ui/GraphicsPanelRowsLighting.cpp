#include "GraphicsPanelRows.hpp"

namespace c4::ui::panel_rows {

// Lighting and shadows rows of the EFFECTS tab: presentation only, the simulation never reads them.
void lighting(std::vector<Row>& rows) {
    using rendering::quality::GraphicSettings;
    using rendering::quality::ResolvedGraphics;
    rows.push_back(toggle({"Vehicle shadows", "Araç gölgeleri"},
        {"The car and the robot cast a real sun shadow on the road and on themselves; the original shadow textures of the world stay.",
         "Araba ve robot yola ve kendi üzerlerine gerçek güneş gölgesi düşürür; dünyanın orijinal gölge dokuları korunur."},
        &GraphicSettings::vehicle_shadows, &ResolvedGraphics::vehicle_shadows,
        [](const Context& c) { return c.caps.max_shadow_cascades > 0 && c.caps.max_shadow_size >= 1024; },
        {"Needs raster shadow maps, which this renderer cannot run (see STATUS).",
         "Gölge haritası gerekir; bu çizici çalıştıramıyor (DURUM sekmesine bakın)."}));
    rows.push_back(toggle({"Soft shadows", "Yumuşak gölgeler"},
        {"Sun shadow edges stay sharp where an object touches the ground and soften with distance, like real sunlight.",
         "Güneş gölgesi kenarları nesnenin yere değdiği yerde keskin kalır, uzaklaştıkça gerçek güneş ışığı gibi yumuşar."},
        &GraphicSettings::soft_shadows, &ResolvedGraphics::soft_shadows));
}

} // namespace c4::ui::panel_rows
