#include "ShaderStore.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace c4::rendering::shader_store {
std::vector<std::uint32_t> load(const std::filesystem::path& directory, std::string_view name) {
    constexpr std::uint64_t max_bytes = 32u * 1024u * 1024u;
    const auto path = directory / std::string(name);
    std::error_code error;
    const bool present = std::filesystem::exists(path, error);
    if (error) throw std::runtime_error("Cannot inspect Vulkan shader " + path.string() + ": " + error.message());
    std::vector<std::uint32_t> words;
    if (present) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input) throw std::runtime_error("Cannot load Vulkan shader " + path.string());
        const auto length = input.tellg();
        if (length <= 0 || static_cast<std::uint64_t>(length) % 4 != 0 || static_cast<std::uint64_t>(length) > max_bytes)
            throw std::runtime_error("Invalid SPIR-V shader size: " + path.string());
        words.resize(static_cast<std::size_t>(length) / 4);
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(words.data()), length))
            throw std::runtime_error("Cannot read SPIR-V shader " + path.string());
    } else {
        const auto* end = detail::embedded + detail::embedded_count;
        const auto* found = std::find_if(detail::embedded, end, [&](const detail::Embedded& item) { return name == item.name; });
        if (found == end) throw std::runtime_error("Missing Vulkan shader " + path.string());
        words.resize(found->size / 4);
        std::memcpy(words.data(), found->data, found->size);
    }
    if (words.size() < 5 || words.front() != 0x07230203u) throw std::runtime_error("Invalid SPIR-V shader: " + path.string());
    return words;
}
} // namespace c4::rendering::shader_store
