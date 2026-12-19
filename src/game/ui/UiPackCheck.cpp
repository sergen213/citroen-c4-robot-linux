// Enhanced UI pack contract on real original images: no pack (or a broken one)
// leaves every CPU and GPU record byte-identical; a manifest whose original
// sha256 does not match the bytes read keeps the original; a matching entry
// replaces only the GPU texture, keeping the original logical size.
#include "UiPack.hpp"
#include "UiResources.hpp"
#include "assets/Resources.hpp"
#include "assets/World.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace {
using c4::ui::Resources;
constexpr std::array<std::string_view, 2> names{"hizpanel_taban.tga", "menu_tabanalt.tga"};

void require(bool condition, const std::string& what) {
    if (!condition) throw std::runtime_error("check failed: " + what);
}
struct Loaded {
    std::unique_ptr<Resources> resources;
    std::array<std::uint32_t, 2> ids{};
};
Loaded load(const std::filesystem::path& root, int width, int height,
            std::optional<std::filesystem::path> pack, bool from_environment = false) {
    Loaded loaded;
    loaded.resources = from_environment ? std::make_unique<Resources>(root, std::nullopt, width, height)
                                        : std::make_unique<Resources>(root, std::nullopt, width, height, pack);
    for (std::size_t i = 0; i < names.size(); ++i) loaded.ids[i] = loaded.resources->add(names[i]);
    loaded.resources->load();
    return loaded;
}
bool same_gpu(const c4::assets::GpuImage& a, const c4::assets::GpuImage& b) {
    return a.width == b.width && a.height == b.height && a.format == b.format &&
           a.color_key_applied == b.color_key_applied && a.texels == b.texels &&
           a.levels.size() == b.levels.size() && a.runtime.has_value() == b.runtime.has_value() &&
           a.implementation_precision_fallback == b.implementation_precision_fallback;
}
bool same_slot(const Loaded& a, const Loaded& b, std::size_t n) {
    const auto& x = a.resources->image(a.ids[n]);
    const auto& y = b.resources->image(b.ids[n]);
    return x.width == y.width && x.height == y.height && x.rgba == y.rgba &&
           same_gpu(*a.resources->gpu_images[a.ids[n]], *b.resources->gpu_images[b.ids[n]]);
}
void write_tga(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
               const std::vector<std::uint8_t>& rgba) {
    std::ofstream out(path, std::ios::binary);
    std::array<std::uint8_t, 18> header{};
    header[2] = 2;
    header[12] = static_cast<std::uint8_t>(width); header[13] = static_cast<std::uint8_t>(width >> 8);
    header[14] = static_cast<std::uint8_t>(height); header[15] = static_cast<std::uint8_t>(height >> 8);
    header[16] = 32; header[17] = 0x28;
    out.write(reinterpret_cast<const char*>(header.data()), header.size());
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        const std::array<char, 4> bgra{static_cast<char>(rgba[i + 2]), static_cast<char>(rgba[i + 1]),
                                       static_cast<char>(rgba[i]), static_cast<char>(rgba[i + 3])};
        out.write(bgra.data(), 4);
    }
    require(static_cast<bool>(out), "write " + path.string());
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: c4_ui_pack_check ORIGINAL_ASSET_ROOT\n";
        return 2;
    }
    try {
        const std::filesystem::path root = argv[1];
        ::unsetenv("C4_UI_PACK");
        const auto plain = load(root, 640, 480, std::nullopt);
        const auto plain_env = load(root, 640, 480, std::nullopt, true);
        for (std::size_t n = 0; n < names.size(); ++n)
            require(same_slot(plain, plain_env, n), "unset C4_UI_PACK is the original path");

        // Pack: HUD base restored at 2x with inverted RGB (a visible marker);
        // the menu entry carries a wrong original sha256.
        const auto dir = std::filesystem::temp_directory_path() /
                         ("c4-ui-pack-check-" + std::to_string(::getpid()));
        std::filesystem::create_directories(dir);
        const auto& base = plain.resources->image(plain.ids[0]);
        const auto& menu = plain.resources->image(plain.ids[1]);
        std::vector<std::uint8_t> restored(std::size_t(base.width) * base.height * 16);
        for (std::uint32_t y = 0; y < base.height * 2; ++y)
            for (std::uint32_t x = 0; x < base.width * 2; ++x) {
                const auto* s = base.rgba.data() + (std::size_t(y / 2) * base.width + x / 2) * 4;
                auto* d = restored.data() + (std::size_t(y) * base.width * 2 + x) * 4;
                d[0] = 255 - s[0]; d[1] = 255 - s[1]; d[2] = 255 - s[2]; d[3] = 255;
            }
        write_tga(dir / "base.tga", base.width * 2, base.height * 2, restored);
        const std::array<std::string_view, 2> lookup{names[0], names[1]};
        const auto paths = c4::assets::resolve_resources(root / "C4.wrs", lookup);
        const auto base_sha = c4::ui::sha256_hex(c4::assets::read_resource(paths[0]));
        auto wrong_sha = c4::ui::sha256_hex(c4::assets::read_resource(paths[1]));
        wrong_sha[0] = wrong_sha[0] == '0' ? '1' : '0';
        {
            std::ofstream manifest(dir / "manifest.json");
            manifest << "{\"format\":\"c4-ui-pack\",\"version\":1,\"entries\":[\n"
                     << "{\"name\":\"" << names[0] << "\",\"original_sha256\":\"" << base_sha
                     << "\",\"original_size\":[" << base.width << ',' << base.height
                     << "],\"scale\":2,\"restored\":\"base.tga\"},\n"
                     << "{\"name\":\"" << names[1] << "\",\"original_sha256\":\"" << wrong_sha
                     << "\",\"original_size\":[" << menu.width << ',' << menu.height
                     << "],\"scale\":2,\"restored\":\"base.tga\"}]}\n";
        }
        const auto packed = load(root, 640, 480, dir);
        require(packed.resources->ui_pack_substitutions() == 1, "exactly one matching entry substituted");
        require(same_slot(plain, packed, 1), "sha256 mismatch keeps the original CPU and GPU records");
        const auto& cpu = packed.resources->image(packed.ids[0]);
        require(cpu.width == base.width && cpu.height == base.height && cpu.rgba == base.rgba,
                "substitution keeps the original CPU image and logical size");
        const auto& gpu = *packed.resources->gpu_images[packed.ids[0]];
        // Tier 0 at 640x480 needs 1x texel density: 2x restoration reduced once.
        require(gpu.width == base.width && gpu.height == base.height &&
                gpu.format == c4::assets::GpuImageFormat::Rgba8Unorm && gpu.runtime &&
                gpu.runtime->source_width == base.width && gpu.runtime->nominal_height == base.height,
                "restored texture is sized for the display with the original UV domain");
        for (std::size_t i = 0; i < base.rgba.size(); i += 4)
            require(gpu.texels[i] == 255 - base.rgba[i] && gpu.texels[i + 3] == 255,
                    "restored texels come from the pack");
        // 4K at tier 3 wants ~2.8x: capped at the restoration's own 2x.
        const auto uhd = load(root, 3840, 2160, dir);
        const auto& large = *uhd.resources->gpu_images[uhd.ids[0]];
        require(large.width == base.width * 2 && large.height == base.height * 2 &&
                uhd.resources->image(uhd.ids[0]).width == base.width, "4K keeps 2x storage, 1x layout");
        ::setenv("C4_UI_PACK", dir.c_str(), 1);
        require(load(root, 640, 480, std::nullopt, true).resources->ui_pack_substitutions() == 1,
                "C4_UI_PACK selects the pack");
        ::unsetenv("C4_UI_PACK");

        // Broken manifest disables the pack: original behavior.
        std::ofstream(dir / "manifest.json") << "{\"format\":\"c4-ui-pack\",\"version\":1,\"entries\":[{]}";
        const auto broken = load(root, 640, 480, dir);
        require(broken.resources->ui_pack_substitutions() == 0, "malformed manifest substitutes nothing");
        for (std::size_t n = 0; n < names.size(); ++n)
            require(same_slot(plain, broken, n), "malformed manifest keeps originals");
        std::filesystem::remove_all(dir);
        std::cout << "c4_ui_pack_check: ok\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "c4_ui_pack_check: " << error.what() << '\n';
        return 1;
    }
}
