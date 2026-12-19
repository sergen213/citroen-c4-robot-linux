#include "GraphicsPanelRows.hpp"

#include <array>
#include <string>

namespace c4::ui::panel_rows {
namespace {
constexpr Text needs_rays{"Turn on a ray-traced effect (Vulkan renderer) to use this.",
                          "Bunu kullanmak için bir ışın izleme efektini açın (Vulkan çizici)."};

std::string scale_name(const Context& c, unsigned percent) {
    return std::to_string(percent) + (c.turkish ? " %" : "%");
}
std::string budget_name(const Context& c, unsigned rays) {
    if (!rays) return std::string(c.t({"Auto", "Otomatik"}));
    return std::to_string(rays) + std::string(c.t(rays == 1 ? Text{" ray", " ışın"} : Text{" rays", " ışın"}));
}
bool rays_requested(const Context& c) { return c.changing_backend || c.draft.rt_effects != 0; }

// Steps an optional<unsigned> through Preset -> steps... -> Preset.
template<std::size_t N>
void step(std::optional<unsigned>& setting, const std::array<unsigned, N>& steps, int direction) {
    int index = 0;
    if (setting)
        for (std::size_t i = 0; i < steps.size(); ++i)
            if (steps[i] == *setting) index = static_cast<int>(i) + 1;
    const int count = static_cast<int>(steps.size()) + 1;
    index = (index + direction + count) % count;
    if (index) setting = steps[static_cast<std::size_t>(index - 1)];
    else setting.reset();
}
} // namespace

// Ray-tracing cost rows of the EFFECTS tab. See GraphicsPanelRows.hpp for the helper.
void ray_tracing(std::vector<Row>& rows) {
    Row scale;
    scale.label = {"RT resolution", "IT çözünürlüğü"};
    scale.help = {"Traces rays at a lower resolution and upsamples them along edges into the denoiser. "
                  "75% and 50% are much faster; reflections and shadow edges get softer.",
                  "Işınları daha düşük çözünürlükte izler ve kenarlara uyarak gürültü gidericiye büyütür. "
                  "%75 ve %50 çok daha hızlıdır; yansımalar ve gölge kenarları yumuşar."};
    scale.disabled = needs_rays;
    scale.value = [](const Context& c) {
        const auto& setting = c.draft.graphics.rt_resolution_scale;
        return setting ? scale_name(c, *setting) : c.inherited(scale_name(c, c.preset.rt_resolution_scale));
    };
    scale.applied = [](const Context& c) { return scale_name(c, c.effective.rt_resolution_scale); };
    scale.enabled = rays_requested;
    scale.change = [](c4::Settings& draft, const Context&, int direction) {
        step(draft.graphics.rt_resolution_scale, std::array<unsigned, 3>{100, 75, 50}, direction);
    };
    rows.push_back(std::move(scale));

    Row budget;
    budget.label = {"RT rays per pixel", "Piksel başına IT ışını"};
    budget.help = {"Rays shared by the enabled effects (shadows get half, reflections and indirect light a "
                   "quarter each; every enabled effect keeps at least one). Fewer rays are faster and noisier. "
                   "Auto: 8 in Ultra with all three effects, otherwise one per effect.",
                   "Açık efektlerin paylaştığı ışınlar (gölgeler yarısını, yansıma ve dolaylı ışık çeyreğini "
                   "alır; her açık efekt en az bir ışın tutar). Daha az ışın daha hızlı ama daha gürültülüdür. "
                   "Otomatik: üç efektli Ultra'da 8, diğerlerinde efekt başına bir."};
    budget.disabled = needs_rays;
    budget.value = [](const Context& c) {
        const auto& setting = c.draft.graphics.rt_ray_budget;
        return setting ? budget_name(c, *setting) : c.inherited(budget_name(c, c.preset.rt_ray_budget));
    };
    budget.applied = [](const Context& c) { return budget_name(c, c.effective.rt_ray_budget); };
    budget.enabled = rays_requested;
    budget.change = [](c4::Settings& draft, const Context&, int direction) {
        step(draft.graphics.rt_ray_budget, std::array<unsigned, 8>{1, 2, 3, 4, 5, 6, 7, 8}, direction);
    };
    rows.push_back(std::move(budget));
}

} // namespace c4::ui::panel_rows
