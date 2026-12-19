#include "GraphicsPanelRows.hpp"

#include <cstdlib>

namespace c4::ui::panel_rows {

// Texture packs rows of the EFFECTS tab. See GraphicsPanelRows.hpp for the helper.
void textures(std::vector<Row>& rows) {
    Row pack;
    pack.label = {"Enhanced world textures", "Gelişmiş dünya dokuları"};
    pack.help = {"AI-restored car, robot, road, building and sign textures from a pack you build from your own game files "
                 "(tools/world_pack). Auto is off for the Original preset. Applies after restart.",
                 "Kendi oyun dosyalarınızdan oluşturduğunuz paketten yapay zekâyla onarılmış araç, robot, yol, bina ve tabela "
                 "dokuları (tools/world_pack). Otomatik, Orijinal ayarında kapalıdır. Yeniden başlatınca uygulanır."};
    pack.disabled = {"No pack configured: set world_texture_pack \"DIR\" in runtime.conf (C4_WORLD_TEXTURE_PACK overrides).",
                     "Paket yok: runtime.conf içinde world_texture_pack \"DİZİN\" ayarlayın (C4_WORLD_TEXTURE_PACK önceliklidir)."};
    pack.value = [](const Context& c) {
        const auto state = c.on_off(selected_world_texture_pack(c.draft).has_value());
        switch (c.draft.world_texture_pack_enabled) {
        case WorldTexturePackMode::Auto: return std::string(c.t({"Auto (", "Otomatik ("})) + state + ")";
        case WorldTexturePackMode::Off: return c.on_off(false);
        case WorldTexturePackMode::On: return c.on_off(true);
        }
        return state;
    };
    pack.applied = [](const Context& c) {
        const auto selected = selected_world_texture_pack(c.active);
        return selected ? selected->filename().string() : c.on_off(false);
    };
    pack.enabled = [](const Context& c) {
        const char* environment = std::getenv("C4_WORLD_TEXTURE_PACK");
        return !c.draft.world_texture_pack.empty() || (environment && *environment);
    };
    pack.change = [](c4::Settings& draft, const Context&, int direction) {
        const int next = (static_cast<int>(draft.world_texture_pack_enabled) + direction + 3) % 3;
        draft.world_texture_pack_enabled = static_cast<WorldTexturePackMode>(next);
    };
    pack.live = true; // copy_live_settings field: saved at once, used by the next world load.
    rows.push_back(std::move(pack));
}

} // namespace c4::ui::panel_rows
