#include "GraphicsPanelRows.hpp"

namespace c4::ui::panel_rows {

// Water and sky rows of the EFFECTS tab: presentation only, derived from authored textures.
void water_sky(std::vector<Row>& rows) {
    using rendering::quality::GraphicSettings;
    using rendering::quality::ResolvedGraphics;
    rows.push_back(toggle({"Enhanced water", "Gelişmiş su"},
        {"The Bosphorus reflects the sky more at low angles, ripples from its own wave texture and glints in the sun.",
         "Boğaz alçak açılarda gökyüzünü daha çok yansıtır, kendi dalga dokusuyla dalgalanır ve güneşte parıldar."},
        &GraphicSettings::enhanced_water, &ResolvedGraphics::enhanced_water));
    rows.push_back(toggle({"Atmosphere", "Atmosfer"},
        {"Distant hills, city and bridge fade into the sky's own horizon colour, giving the scene depth.",
         "Uzak tepeler, şehir ve köprü gökyüzünün kendi ufuk rengine karışır; sahneye derinlik katar."},
        &GraphicSettings::atmosphere, &ResolvedGraphics::atmosphere));
    rows.push_back(toggle({"HDR sky", "HDR gökyüzü"},
        {"Bright clouds in the original sky become real highlights for bloom and tone mapping (needs internal HDR).",
         "Orijinal gökyüzündeki parlak bulutlar parıltı ve ton eşleme için gerçek parlaklık olur (iç HDR gerekir)."},
        &GraphicSettings::hdr_sky, &ResolvedGraphics::hdr_sky,
        [](const Context& c) { return c.caps.internal_hdr; },
        {"Needs internal HDR, which this renderer cannot run (see STATUS).",
         "İç HDR gerekir; bu çizici çalıştıramıyor (DURUM sekmesine bakın)."}));
}

} // namespace c4::ui::panel_rows
