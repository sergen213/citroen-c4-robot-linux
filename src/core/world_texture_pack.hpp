#pragma once

#include "assets/GpuImage.hpp"
#include "game/ui/UiPack.hpp"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace c4 {
struct Settings;
}

namespace c4::rendering {

// Optional Enhanced world texture pack (tools/world_pack): AI-restored world,
// vehicle, robot and sign textures built locally from the user's own files.
// The manifest uses the UI pack format; `name` is world_texture_key(source)
// and original_sha256 hashes the original upload texels. A restoration replaces
// a scene texture only when those texels actually loaded match; it keeps the
// original source/nominal runtime rectangle so UVs, sprite sizes and texture
// metadata are unchanged. Nothing here runs unless a pack or dump is selected.
class WorldTextures {
public:
    // Null when no pack is selected (settings) and C4_WORLD_TEXTURE_DUMP is unset.
    // A malformed manifest is reported and ignored: the original textures stay.
    static std::shared_ptr<WorldTextures> create(const Settings& settings);
    WorldTextures(std::optional<std::filesystem::path> pack, std::optional<std::filesystem::path> dump);

    // Called once per new scene texture, after its source metadata is recorded.
    // maximum_dimension is the device texture limit (0: unknown, no reduction).
    void process(assets::GpuImage& gpu, const std::string& source, std::uint32_t maximum_dimension);
    std::size_t substitutions() const noexcept { return substitutions_; }

private:
    std::optional<ui::UiPack> pack_;
    std::optional<std::filesystem::path> dump_;
    std::size_t substitutions_{};
    void dump(const assets::GpuImage& gpu, const std::string& key, const std::string& source);
};

// Install-independent texture name: archive (or file) name, ::member and any
// #group/#skin/#face suffix of the scene texture source.
std::string world_texture_key(std::string_view source);

// RGBA8 replacement with a full alpha-weighted mip chain, sized scale x the
// original physical upload (area-reduced to maximum_dimension when nonzero).
assets::GpuImage restored_world_texture(const assets::Image& restored, const assets::GpuImage& original,
                                        std::uint32_t maximum_dimension);

} // namespace c4::rendering
