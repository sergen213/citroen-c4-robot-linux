#include "GraphicsPanelRows.hpp"

#include <array>

namespace c4::ui::panel_rows {
namespace {
std::string percent(float sharpness) {
    const int value = static_cast<int>(sharpness * 100.f + .5f);
    return value ? std::to_string(value) + "%" : "off";
}
} // namespace

// Post-processing and display rows of the EFFECTS tab. See GraphicsPanelRows.hpp for the helper.
void post_display(std::vector<Row>& rows) {
    using rendering::quality::GraphicSettings;
    using rendering::quality::ResolvedGraphics;

    Row sharpen;
    sharpen.label = {"Sharpening", "Keskinleştirme"};
    sharpen.help = {"Contrast-adaptive sharpening restores fine texture detail softened by anti-aliasing; "
                    "flat areas and strong edges are left alone.",
                    "Kontrasta uyarlanan keskinleştirme, kenar yumuşatmanın bulanıklaştırdığı ince doku "
                    "ayrıntısını geri getirir; düz alanlara ve güçlü kenarlara dokunmaz."};
    sharpen.disabled = {"This renderer cannot run the sharpening pass (see STATUS).",
                        "Bu çizici keskinleştirme geçişini çalıştıramıyor (DURUM sekmesine bakın)."};
    sharpen.value = [](const Context& c) {
        const auto& setting = c.draft.graphics.sharpen;
        return setting ? c.name(percent(static_cast<float>(*setting) / 100.f))
                       : c.inherited(c.name(percent(c.preset.sharpen)));
    };
    sharpen.applied = [](const Context& c) { return c.name(percent(c.effective.sharpen)); };
    sharpen.enabled = [](const Context& c) { return c.changing_backend || c.caps.sharpen; };
    sharpen.change = [](c4::Settings& draft, const Context&, int direction) {
        // Preset -> Off -> 20% ... 100% -> Preset.
        static constexpr std::array<unsigned, 6> steps{0, 20, 40, 60, 80, 100};
        auto& setting = draft.graphics.sharpen;
        int index = 0;
        if (setting)
            for (std::size_t i = 0; i < steps.size(); ++i)
                if (steps[i] <= *setting) index = static_cast<int>(i) + 1;
        const int count = static_cast<int>(steps.size()) + 1;
        index = (index + direction + count) % count;
        if (index) setting = steps[static_cast<std::size_t>(index - 1)];
        else setting.reset();
    };
    rows.push_back(std::move(sharpen));

    rows.push_back(toggle({"Temporal anti-aliasing", "Zamansal kenar yumuşatma"},
        {"Smooths jagged edges and shimmering using the previous frames and each object's motion; "
         "replaces MSAA/FXAA unless you set those yourself.",
         "Önceki kareleri ve her nesnenin hareketini kullanarak tırtıklı kenarları ve titremeyi yumuşatır; "
         "kendiniz ayarlamadıkça MSAA/FXAA'nın yerini alır."},
        &GraphicSettings::taa, &ResolvedGraphics::taa,
        [](const Context& c) { return c.caps.taa; },
        {"Needs motion vectors, which only the Vulkan renderer provides.",
         "Hareket vektörleri gerekir; bunları yalnızca Vulkan çizici sağlar."}));

    Row scale;
    scale.label = {"Render scale", "Çizim ölçeği"};
    scale.help = {"Draws the 3D scene at a lower resolution and lets TAA rebuild full-size detail: "
                  "more FPS at 4K for a little softness. Needs TAA.",
                  "3B sahneyi düşük çözünürlükte çizer, tam boyut ayrıntıyı TAA yeniden kurar: "
                  "4K'da biraz yumuşaklık karşılığında daha yüksek FPS. TAA gerekir."};
    scale.disabled = {"Needs temporal anti-aliasing on the Vulkan renderer.",
                      "Vulkan çizicide zamansal kenar yumuşatma gerekir."};
    scale.value = [](const Context& c) {
        const auto& setting = c.draft.graphics.render_scale;
        return setting ? std::to_string(*setting) + "%" : c.inherited("100%");
    };
    scale.applied = [](const Context& c) {
        return std::to_string(static_cast<int>(c.effective.render_scale * 100.f + .5f)) + "%";
    };
    scale.enabled = [](const Context& c) { return c.changing_backend || c.caps.taa; };
    scale.change = [](c4::Settings& draft, const Context&, int direction) {
        // Preset (100%) -> 100 -> 85 -> 75 -> 67 -> 50 -> Preset.
        static constexpr std::array<unsigned, 5> steps{100, 85, 75, 67, 50};
        auto& setting = draft.graphics.render_scale;
        int index = 0;
        if (setting)
            for (std::size_t i = 0; i < steps.size(); ++i)
                if (steps[i] >= *setting) index = static_cast<int>(i) + 1;
        const int count = static_cast<int>(steps.size()) + 1;
        index = (index + direction + count) % count;
        if (index) setting = steps[static_cast<std::size_t>(index - 1)];
        else setting.reset();
    };
    rows.push_back(std::move(scale));

    rows.push_back(toggle({"Motion blur", "Hareket bulanıklığı"},
        {"Moving scenery and other cars blur along their motion; your own car stays sharp. Off by default.",
         "Hareket eden manzara ve diğer arabalar hareket yönünde bulanıklaşır; kendi arabanız keskin kalır. "
         "Varsayılan olarak kapalı."},
        &GraphicSettings::motion_blur, &ResolvedGraphics::motion_blur,
        [](const Context& c) { return c.caps.motion_blur; },
        {"Needs motion vectors, which only the Vulkan renderer provides.",
         "Hareket vektörleri gerekir; bunları yalnızca Vulkan çizici sağlar."}));

    rows.push_back(toggle({"Depth of field", "Alan derinliği"},
        {"Distant scenery softens while your car and the road ahead stay sharp; off by default.",
         "Uzak manzara yumuşar, arabanız ve öndeki yol keskin kalır; varsayılan olarak kapalı."},
        &GraphicSettings::depth_of_field, &ResolvedGraphics::depth_of_field,
        [](const Context& c) { return c.caps.depth_of_field; },
        {"Needs a readable depth buffer, which this renderer cannot provide (see STATUS).",
         "Okunabilir derinlik arabelleği gerekir; bu çizici sağlayamıyor (DURUM sekmesine bakın)."}));

    Row hud;
    hud.label = {"HUD on wide screens", "Geniş ekranda gösterge"};
    hud.help = {"Centered keeps the original 4:3 HUD placement; Screen edges moves the timers and speedometer "
                "to the window edges. Auto uses edges except in the Original preset.",
                "Ortada, orijinal 4:3 gösterge yerleşimini korur; Ekran kenarları süreleri ve hız göstergesini "
                "pencere kenarlarına taşır. Otomatik, Orijinal hazır ayar dışında kenarları kullanır."};
    const auto layout_name = [](const Context& c, bool edges) {
        return std::string(c.t(edges ? Text{"Screen edges", "Ekran kenarları"} : Text{"Centered", "Ortada"}));
    };
    hud.value = [layout_name](const Context& c) {
        if (c.draft.hud_layout == HudLayout::Auto)
            return std::string(c.t({"Auto: ", "Otomatik: "})) + layout_name(c, hud_edges_enabled(c.draft));
        return layout_name(c, c.draft.hud_layout == HudLayout::Edges);
    };
    hud.applied = [layout_name](const Context& c) { return layout_name(c, hud_edges_enabled(c.active)); };
    hud.change = [](c4::Settings& draft, const Context&, int direction) {
        draft.hud_layout = static_cast<HudLayout>((static_cast<int>(draft.hud_layout) + direction + 3) % 3);
    };
    hud.live = true; // Applies immediately, like motion smoothing; no renderer rebuild.
    rows.push_back(std::move(hud));
}

} // namespace c4::ui::panel_rows
