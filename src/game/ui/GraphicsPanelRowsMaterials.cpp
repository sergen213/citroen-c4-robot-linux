#include "GraphicsPanelRows.hpp"

namespace c4::ui::panel_rows {

namespace {
// Both rows refine the PBR material path; without PBR they resolve off.
bool draft_pbr(const Context& c) { return c.draft.graphics.pbr.value_or(c.preset.pbr); }
constexpr Text needs_pbr{"Turn on PBR materials first.", "Önce PBR malzemeleri açın."};
} // namespace

// Materials (paint, metal, glass, road, building) rows of the EFFECTS tab. See GraphicsPanelRows.hpp for the helper.
void materials(std::vector<Row>& rows) {
    using rendering::quality::GraphicSettings;
    using rendering::quality::ResolvedGraphics;
    auto fresnel = toggle({"Fresnel reflections", "Fresnel yansımaları"},
        {"Car paint, glass and mirrors keep their original reflection head-on and mirror the sky more at "
         "grazing angles, like a clear coat; also used by ray-traced reflections.",
         "Araç boyası, cam ve aynalar karşıdan orijinal yansımasını korur, yatık açılarda gökyüzünü vernik gibi "
         "daha çok yansıtır; ışın izlemeli yansımalar da kullanır."},
        &GraphicSettings::fresnel_reflections, &ResolvedGraphics::fresnel_reflections);
    fresnel.enabled = draft_pbr;
    fresnel.disabled = needs_pbr;
    rows.push_back(std::move(fresnel));
    auto specular = toggle({"Specular anti-aliasing", "Parlama yumuşatma"},
        {"Sun highlights on bumpy roads and car paint stay smooth instead of sparkling white pixels.",
         "Pürüzlü yollarda ve araç boyasında güneş parlamaları beyaz piksel kıvılcımları yerine yumuşak kalır."},
        &GraphicSettings::specular_aa, &ResolvedGraphics::specular_aa);
    specular.enabled = draft_pbr;
    specular.disabled = needs_pbr;
    rows.push_back(std::move(specular));
    auto environment = toggle({"Environment reflections", "Ortam yansımaları"},
        {"Steel cables, rails and other shiny surfaces without their own reflection map reflect the sky "
         "instead of turning dark.",
         "Kendi yansıma haritası olmayan çelik halatlar, korkuluklar ve diğer parlak yüzeyler kararmak yerine "
         "gökyüzünü yansıtır."},
        &GraphicSettings::environment_reflections, &ResolvedGraphics::environment_reflections);
    environment.enabled = draft_pbr;
    environment.disabled = needs_pbr;
    rows.push_back(std::move(environment));
}

} // namespace c4::ui::panel_rows
