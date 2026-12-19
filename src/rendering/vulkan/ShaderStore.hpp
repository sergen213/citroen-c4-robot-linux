#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

namespace c4::rendering::shader_store {
// Shaders added after 0.1.4 are compiled into the executable instead of installed: the 0.1.4 updater
// accepts only the six original shader files, and every release must stay installable by it.
// Reads <directory>/<name> when that file exists, otherwise the embedded copy; both must be SPIR-V.
std::vector<std::uint32_t> load(const std::filesystem::path& directory, std::string_view name);

namespace detail {
struct Embedded { const char* name; const unsigned char* data; std::size_t size; };
extern const Embedded embedded[];
extern const std::size_t embedded_count;
} // namespace detail
} // namespace c4::rendering::shader_store
