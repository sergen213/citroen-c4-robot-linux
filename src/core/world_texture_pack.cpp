#include "world_texture_pack.hpp"

#include "core/settings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace c4::rendering {
namespace {
std::uint8_t store(float value) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0l, 255l));
}

// Next level: alpha-weighted mean of each 2x2 block (edge rows/columns of odd
// sizes repeat), so color never bleeds out of transparent texels.
void append_mip(std::vector<std::uint8_t>& texels, std::size_t offset, std::uint32_t width,
                std::uint32_t height, std::uint32_t out_width, std::uint32_t out_height) {
    const auto base = texels.size();
    texels.resize(base + std::size_t(out_width) * out_height * 4);
    const auto* in = texels.data() + offset;
    auto* out = texels.data() + base;
    for (std::uint32_t y = 0; y < out_height; ++y)
        for (std::uint32_t x = 0; x < out_width; ++x) {
            float acc[8]{};
            for (std::uint32_t dy = 0; dy < 2; ++dy)
                for (std::uint32_t dx = 0; dx < 2; ++dx) {
                    const auto sx = std::min(width - 1, x * 2 + dx), sy = std::min(height - 1, y * 2 + dy);
                    const auto* p = in + (std::size_t(sy) * width + sx) * 4;
                    const float a = p[3];
                    for (int c = 0; c < 3; ++c) { acc[c] += a * p[c]; acc[4 + c] += p[c]; }
                    acc[3] += a;
                }
            auto* q = out + (std::size_t(y) * out_width + x) * 4;
            for (int c = 0; c < 3; ++c) q[c] = store(acc[3] > 0 ? acc[c] / acc[3] : acc[4 + c] / 4);
            q[3] = store(acc[3] / 4);
        }
}

void write_tga(const std::filesystem::path& path, const assets::Image& image) {
    std::ofstream out(path, std::ios::binary);
    std::array<std::uint8_t, 18> header{};
    header[2] = 2;
    header[12] = static_cast<std::uint8_t>(image.width); header[13] = static_cast<std::uint8_t>(image.width >> 8);
    header[14] = static_cast<std::uint8_t>(image.height); header[15] = static_cast<std::uint8_t>(image.height >> 8);
    header[16] = 32; header[17] = 0x28; // top-left origin, 8 alpha bits
    out.write(reinterpret_cast<const char*>(header.data()), header.size());
    const std::size_t bytes = std::size_t(image.width) * image.height * 4; // Face 0, level 0.
    std::vector<std::uint8_t> bgra(bytes);
    for (std::size_t i = 0; i < bytes; i += 4) {
        bgra[i] = image.rgba[i + 2]; bgra[i + 1] = image.rgba[i + 1];
        bgra[i + 2] = image.rgba[i]; bgra[i + 3] = image.rgba[i + 3];
    }
    out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
    if (!out) throw std::runtime_error("cannot write " + path.string());
}

std::string json_string(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out + '"';
}

const char* format_name(assets::GpuImageFormat format) {
    switch (format) {
    case assets::GpuImageFormat::Rgba8Unorm: return "rgba8";
    case assets::GpuImageFormat::Rgb565Unorm: return "rgb565";
    case assets::GpuImageFormat::Argb1555Unorm: return "argb1555";
    case assets::GpuImageFormat::Bc1Unorm: return "bc1";
    case assets::GpuImageFormat::Bc2Unorm: return "bc2";
    case assets::GpuImageFormat::Bc3Unorm: return "bc3";
    }
    return "unknown";
}

// Environment cubemap strips are later split into faces from this record; a
// restoration would change that derivation, so they are never substituted.
bool substitutable(const assets::GpuImage& gpu) {
    return gpu.face_count == 1 && gpu.width && gpu.height && gpu.width != 6 * gpu.height;
}
} // namespace

std::string world_texture_key(std::string_view source) {
    const auto suffix_at = std::min(source.find('#'), source.size());
    const auto path = source.substr(0, suffix_at);
    const auto member_at = path.find("::");
    const auto file = path.substr(0, member_at);
    const auto slash = file.find_last_of("/\\");
    std::string key(slash == std::string_view::npos ? file : file.substr(slash + 1));
    if (member_at != std::string_view::npos) key += path.substr(member_at);
    key += source.substr(suffix_at);
    return key;
}

assets::GpuImage restored_world_texture(const assets::Image& restored, const assets::GpuImage& original,
                                        std::uint32_t maximum_dimension) {
    const float scale = static_cast<float>(restored.width) / static_cast<float>(original.width);
    auto out = ui::enhanced_gpu_image(restored, original.width, original.height, scale, maximum_dimension);
    // Keep the original UV domain (source/nominal) and alpha/key interpretation.
    if (original.runtime) {
        const auto written_width = out.width, written_height = out.height;
        out.runtime = original.runtime;
        out.runtime->written_width = written_width;
        out.runtime->written_height = written_height;
    } else {
        out.runtime->source_width = out.runtime->nominal_width = original.width;
        out.runtime->source_height = out.runtime->nominal_height = original.height;
    }
    out.runtime->original_padding_known = false;
    out.source_format = original.source_format;
    out.source_bits_per_pixel = original.source_bits_per_pixel;
    out.source_alpha_known = original.source_alpha_known;
    out.source_alpha_flag = original.source_alpha_flag;
    out.color_key_applied = original.color_key_applied;
    out.implementation_precision_fallback = true;
    // Full chain: magnified restorations need minification at every distance.
    std::uint32_t width = out.width, height = out.height;
    std::size_t offset = 0;
    while (width > 1 || height > 1) {
        const auto next_width = std::max(1u, width / 2), next_height = std::max(1u, height / 2);
        append_mip(out.texels, offset, width, height, next_width, next_height);
        offset += std::size_t(width) * height * 4;
        width = next_width; height = next_height;
        const std::size_t bytes = std::size_t(width) * height * 4;
        out.levels.push_back({width, height, offset, bytes, std::size_t(width) * 4, bytes});
    }
    out.runtime->authored_mip_levels = 1;
    out.runtime->preserved_mip_levels = 1;
    out.runtime->generated_mip_levels = static_cast<std::uint32_t>(out.levels.size() - 1);
    assets::validate_gpu_image(out);
    return out;
}

std::shared_ptr<WorldTextures> WorldTextures::create(const Settings& settings) {
    std::optional<std::filesystem::path> dump;
    if (const char* value = std::getenv("C4_WORLD_TEXTURE_DUMP"); value && *value) dump = value;
    auto pack = selected_world_texture_pack(settings);
    if (!pack && !dump) return nullptr;
    return std::make_shared<WorldTextures>(std::move(pack), std::move(dump));
}

WorldTextures::WorldTextures(std::optional<std::filesystem::path> pack, std::optional<std::filesystem::path> dump)
    : dump_(std::move(dump)) {
    if (pack) {
        try {
            pack_.emplace(*pack);
            std::clog << "C4 world texture pack " << pack->string() << ": " << pack_->size() << " entries\n";
        } catch (const std::exception& error) {
            std::clog << "C4 world texture pack rejected, original textures kept: " << error.what() << '\n';
        }
    }
    if (dump_) std::filesystem::create_directories(*dump_ / "textures");
}

void WorldTextures::process(assets::GpuImage& gpu, const std::string& source, std::uint32_t maximum_dimension) {
    const auto key = world_texture_key(source);
    if (dump_) dump(gpu, key, source);
    if (!pack_) return;
    const auto* entry = pack_->find(key);
    if (!entry) return;
    try {
        if (!substitutable(gpu)) throw std::runtime_error("cubemap or strip textures are not replaceable");
        if (entry->original_width != gpu.width || entry->original_height != gpu.height)
            throw std::runtime_error("manifest original_size does not match the loaded texture");
        // Verify the texels actually loaded, never a name match alone.
        if (ui::sha256_hex(gpu.texels) != entry->original_sha256) {
            std::clog << "C4 world texture pack: " << key << " original texels differ from the manifest; original kept\n";
            return;
        }
        const auto restored = assets::load_image(entry->restored);
        if (restored.face_count != 1 || restored.width != gpu.width * entry->scale ||
            restored.height != gpu.height * entry->scale)
            throw std::runtime_error("restored image is not exactly scale x original size");
        gpu = restored_world_texture(restored, gpu, maximum_dimension);
        ++substitutions_;
        std::clog << "C4 world texture pack: " << key << " restored at " << gpu.width << 'x' << gpu.height << '\n';
    } catch (const std::exception& error) {
        std::clog << "C4 world texture pack: " << key << " rejected, original kept: " << error.what() << '\n';
    }
}

void WorldTextures::dump(const assets::GpuImage& gpu, const std::string& key, const std::string& source) {
    const auto sha = ui::sha256_hex(gpu.texels);
    const auto file = *dump_ / "textures" / (sha + ".tga");
    try {
        if (substitutable(gpu) && !std::filesystem::exists(file)) write_tga(file, assets::decode_gpu_image(gpu));
    } catch (const std::exception& error) {
        std::clog << "C4 world texture dump: " << key << ": " << error.what() << '\n';
        return;
    }
    std::ofstream out(*dump_ / "inventory.jsonl", std::ios::app);
    out << "{\"name\":" << json_string(key) << ",\"source\":" << json_string(source)
        << ",\"sha256\":\"" << sha << "\",\"size\":[" << gpu.width << ',' << gpu.height << "],\"faces\":"
        << gpu.face_count << ",\"levels\":" << gpu.levels.size() << ",\"format\":\"" << format_name(gpu.format)
        << "\",\"source_bits\":" << unsigned(gpu.source_bits_per_pixel)
        << ",\"alpha\":" << (gpu.source_alpha_flag ? "true" : "false")
        << ",\"color_key\":" << (gpu.color_key_applied ? "true" : "false")
        << ",\"substitutable\":" << (substitutable(gpu) ? "true" : "false");
    if (gpu.runtime)
        out << ",\"runtime_source\":[" << gpu.runtime->source_width << ',' << gpu.runtime->source_height
            << "],\"runtime_nominal\":[" << gpu.runtime->nominal_width << ',' << gpu.runtime->nominal_height << ']';
    out << "}\n";
}

} // namespace c4::rendering
