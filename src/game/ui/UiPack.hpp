#pragma once

#include "assets/Assets.hpp"
#include "assets/GpuImage.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace c4::ui {

// Optional Enhanced UI pack: higher-resolution restorations of original UI
// bitmaps. A restored image is used only when the original bytes actually read
// hash to the manifest's original_sha256; it keeps the original logical size,
// so layout, hit boxes and the authentic tier logic are unchanged.
struct UiPackEntry {
    std::string original_sha256;
    std::uint32_t original_width{}, original_height{};
    std::uint32_t scale{};
    std::filesystem::path restored; // Absolute; 32-bit TGA at scale x original.
};

class UiPack {
public:
    // Parses <directory>/manifest.json. Throws std::runtime_error when malformed.
    explicit UiPack(std::filesystem::path directory);
    // C4_UI_PACK=<dir>, or nullopt when unset/empty.
    static std::optional<std::filesystem::path> environment_directory();

    const std::filesystem::path& directory() const noexcept { return directory_; }
    std::size_t size() const noexcept { return entries_.size(); }
    // Entry for a registered original UI image name, or null.
    const UiPackEntry* find(std::string_view name) const;

private:
    std::filesystem::path directory_;
    std::map<std::string, UiPackEntry, std::less<>> entries_;
};

std::string sha256_hex(std::span<const std::uint8_t> bytes);

// Restored image -> RGBA8 GPU record sized for the display: area-resampled to
// `factor` x the original logical size (factor clamped to [1, entry scale] and
// to `maximum_dimension` when nonzero). The runtime source/nominal rectangle is
// the original logical size, so UVs and layout match the original bitmap.
assets::GpuImage enhanced_gpu_image(const assets::Image& restored, std::uint32_t logical_width,
                                    std::uint32_t logical_height, float factor,
                                    std::uint32_t maximum_dimension);

} // namespace c4::ui
