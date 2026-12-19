#include "GraphicsPanelRows.hpp"

namespace c4::ui::panel_rows {

// Particle rows of the EFFECTS tab: presentation only, the simulation never reads them.
void particles(std::vector<Row>& rows) {
    using rendering::quality::GraphicSettings;
    using rendering::quality::ResolvedGraphics;
    rows.push_back(toggle({"Soft particles", "Yumuşak parçacıklar"},
        {"Dust, smoke and spark sprites fade where they touch the road and walls instead of cutting a hard edge.",
         "Toz, duman ve kıvılcım sprite'ları yola ve duvarlara değdiği yerde sert kenar yerine yumuşakça kaybolur."},
        &GraphicSettings::soft_particles, &ResolvedGraphics::soft_particles));
    rows.push_back(toggle({"Particle glow", "Parçacık parıltısı"},
        {"Sparks and nitro flames burn brighter in HDR and glow with bloom (needs internal HDR).",
         "Kıvılcımlar ve nitro alevleri HDR'de daha parlak yanar, parıltıyla ışıldar (iç HDR gerekir)."},
        &GraphicSettings::particle_glow, &ResolvedGraphics::particle_glow,
        [](const Context& c) { return c.caps.internal_hdr; },
        {"Needs internal HDR, which this renderer cannot run (see STATUS).",
         "İç HDR gerekir; bu çizici çalıştıramıyor (DURUM sekmesine bakın)."}));
    auto smoothing = toggle({"Particle smoothing", "Parçacık yumuşatma"},
        {"Dust, smoke, sparks and flames move smoothly between the 32 Hz game ticks together with motion smoothing.",
         "Toz, duman, kıvılcım ve alevler hareket yumuşatmayla birlikte 32 Hz oyun adımları arasında akıcı hareket eder."},
        &GraphicSettings::particle_smoothing, &ResolvedGraphics::particle_smoothing);
    smoothing.enabled = [](const Context& c) { return frame_interpolation_enabled(c.draft); };
    smoothing.disabled = {"Turn on Motion smoothing (DISPLAY tab) first.", "Önce Hareket yumuşatmayı açın (EKRAN sekmesi)."};
    rows.push_back(std::move(smoothing));
}

} // namespace c4::ui::panel_rows
