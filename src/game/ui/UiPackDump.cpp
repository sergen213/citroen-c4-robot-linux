// Enhanced UI pack source dump: every image the native UI registers at the four
// authored tiers, with its resolved original resource, sha256 and two TGAs:
// <name>.cpu.tga (decoded original pixels) and <name>.gpu.tga (the canonical
// GPU upload as the original shows it, including overlay/upper-left keying).
// Writes original art: OUT_DIR must be outside tracked/published paths.
#include "GraphicsPanel.hpp"
#include "HudMeshes.hpp"
#include "MenuPanel.hpp"
#include "NativeHud.hpp"
#include "UiPack.hpp"
#include "UiResources.hpp"
#include "assets/Resources.hpp"
#include "assets/World.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {
void write_tga(const std::filesystem::path& path, const c4::assets::Image& image) {
    std::ofstream out(path, std::ios::binary);
    std::array<std::uint8_t, 18> header{};
    header[2] = 2;
    header[12] = static_cast<std::uint8_t>(image.width); header[13] = static_cast<std::uint8_t>(image.width >> 8);
    header[14] = static_cast<std::uint8_t>(image.height); header[15] = static_cast<std::uint8_t>(image.height >> 8);
    header[16] = 32; header[17] = 0x28; // top-left origin, 8 alpha bits
    out.write(reinterpret_cast<const char*>(header.data()), header.size());
    std::vector<std::uint8_t> bgra(image.rgba.size());
    for (std::size_t i = 0; i < bgra.size(); i += 4) {
        bgra[i] = image.rgba[i + 2]; bgra[i + 1] = image.rgba[i + 1];
        bgra[i + 2] = image.rgba[i]; bgra[i + 3] = image.rgba[i + 3];
    }
    out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
    if (!out) throw std::runtime_error("cannot write " + path.string());
}
const char* format_name(c4::assets::GpuImageFormat format) {
    using F = c4::assets::GpuImageFormat;
    switch (format) {
    case F::Rgba8Unorm: return "rgba8"; case F::Rgb565Unorm: return "rgb565";
    case F::Argb1555Unorm: return "argb1555"; case F::Bc1Unorm: return "bc1";
    case F::Bc2Unorm: return "bc2"; case F::Bc3Unorm: return "bc3";
    }
    return "unknown";
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: c4_ui_pack_dump ORIGINAL_ASSET_ROOT OUT_DIR\n";
        return 2;
    }
    try {
        const std::filesystem::path root = argv[1], out = argv[2];
        std::filesystem::create_directories(out / "original");
        constexpr std::array<int, 4> widths{640, 800, 1024, 1280}, heights{480, 600, 768, 1024};
        std::map<std::string, std::set<int>> tiers;
        std::map<std::string, std::pair<c4::assets::Image, c4::assets::GpuImage>> loaded;
        for (int tier = 0; tier < 4; ++tier) {
            c4::ui::Resources resources(root, std::nullopt, widths[tier], heights[tier], std::nullopt);
            c4::ui::MenuPanel menu(resources);
            c4::ui::NativeHud hud(resources);
            c4::ui::HudMeshes meshes(resources);
            c4::ui::GraphicsPanel graphics(resources);
            resources.add(std::array{"arrow_640.tga", "arrow_800.tga", "arrow_1024.tga", "arrow_1280.tga"}[tier]);
            resources.load();
            for (std::uint32_t i = 0; i < resources.images.size(); ++i) {
                const auto& name = resources.name(i);
                if (name.empty() || !resources.gpu_images[i]) continue;
                tiers[name].insert(tier);
                if (!loaded.contains(name))
                    loaded.emplace(name, std::pair{resources.images[i], *resources.gpu_images[i]});
            }
        }
        std::vector<std::string_view> names;
        for (const auto& [name, unused] : loaded) names.push_back(name);
        const auto paths = c4::assets::resolve_resources(root / "C4.wrs", names);
        std::ofstream json(out / "inventory.json");
        json << "{\"format\":\"c4-ui-inventory\",\"version\":1,\"images\":[\n";
        for (std::size_t n = 0; n < names.size(); ++n) {
            const std::string name(names[n]);
            const auto& [cpu, gpu] = loaded.at(name);
            const auto bytes = c4::assets::read_resource(paths[n]);
            auto resource = paths[n].string();
            if (resource.starts_with(root.string() + "/")) resource = resource.substr(root.string().size() + 1);
            write_tga(out / "original" / (name + ".cpu.tga"), cpu);
            write_tga(out / "original" / (name + ".gpu.tga"), c4::assets::decode_gpu_image(gpu));
            json << (n ? ",\n" : "") << "{\"name\":\"" << name << "\",\"resource\":\"" << resource
                 << "\",\"sha256\":\"" << c4::ui::sha256_hex(bytes) << "\",\"bytes\":" << bytes.size()
                 << ",\"size\":[" << cpu.width << ',' << cpu.height << "],\"source_bpp\":"
                 << unsigned(cpu.source_bits_per_pixel) << ",\"source_alpha\":"
                 << (cpu.source_alpha_flag ? "true" : "false") << ",\"gpu_format\":\"" << format_name(gpu.format)
                 << "\",\"color_key_applied\":" << (gpu.color_key_applied ? "true" : "false") << ",\"tiers\":[";
            bool first = true;
            for (const int tier : tiers.at(name)) { json << (first ? "" : ",") << tier; first = false; }
            json << "]}";
        }
        json << "\n]}\n";
        std::cout << "dumped " << names.size() << " UI images to " << out.string() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "c4_ui_pack_dump: " << error.what() << '\n';
        return 1;
    }
}
