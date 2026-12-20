#include "GraphicsPanelRows.hpp"

#include <cstdlib>

namespace c4::ui::panel_rows {

// Texture packs rows of the EFFECTS tab. See GraphicsPanelRows.hpp for the helper.
void textures(std::vector<Row>& rows) {
    Row pack;
    pack.label = {"Enhanced world textures", "Gelişmiş dünya dokuları"};
    pack.help = {"AI-restored car, robot, road, building and sign textures bundled with the game. "
                 "Auto is off for the Original preset. Applies after restart.",
                 "Oyunla gelen, yapay zekâyla onarılmış araç, robot, yol, bina ve tabela dokuları. "
                 "Otomatik, Orijinal ayarında kapalıdır. Yeniden başlatınca uygulanır."};
    pack.disabled = {"The Enhanced world texture pack files are missing from this installation.",
                     "Gelişmiş dünya doku paketi dosyaları bu kurulumda eksik."};
    pack.value = [](const Context& c) {
        const auto state = c.on_off(selected_world_texture_pack(c.draft).has_value());
        switch (c.draft.world_texture_pack_enabled) {
        case PackMode::Auto: return std::string(c.t({"Auto (", "Otomatik ("})) + state + ")";
        case PackMode::Off: return c.on_off(false);
        case PackMode::On: return c.on_off(true);
        }
        return state;
    };
    pack.applied = [](const Context& c) {
        const auto selected = selected_world_texture_pack(c.active);
        if (!selected) return c.on_off(false);
        return selected == bundled_pack_directory(current_executable(), "world") ? std::string(c.t({"Bundled", "Oyunla gelen"}))
                                                                                : selected->filename().string();
    };
    pack.enabled = [](const Context& c) {
        const char* environment = std::getenv("C4_WORLD_TEXTURE_PACK");
        return !c.draft.world_texture_pack.empty() || (environment && *environment) ||
               bundled_pack_directory(current_executable(), "world").has_value();
    };
    pack.change = [](c4::Settings& draft, const Context&, int direction) {
        const int next = (static_cast<int>(draft.world_texture_pack_enabled) + direction + 3) % 3;
        draft.world_texture_pack_enabled = static_cast<PackMode>(next);
    };
    pack.live = true; // copy_live_settings field: saved at once, used by the next world load.
    rows.push_back(std::move(pack));
}

} // namespace c4::ui::panel_rows
