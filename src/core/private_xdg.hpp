#pragma once

#include <array>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace c4 {

// Points XDG_DATA_HOME/XDG_CONFIG_HOME at a private temporary root for the
// whole validation run, then restores the caller's values and deletes the root.
class PrivateXdg {
public:
    explicit PrivateXdg(std::string_view prefix = "citroen-self-test") {
        std::string pattern = (std::filesystem::temp_directory_path() / (std::string(prefix) + "-XXXXXX")).string();
        if (!mkdtemp(pattern.data()))
            throw std::system_error(errno, std::generic_category(), "cannot create private validation directory");
        root_ = pattern;
        for (auto& [name, previous] : saved_) {
            if (const char* value = std::getenv(name)) previous = value;
            const auto path = root_ / (std::string_view(name) == "XDG_DATA_HOME" ? "data" : "config");
            std::filesystem::create_directories(path);
            if (setenv(name, path.c_str(), 1) != 0)
                throw std::system_error(errno, std::generic_category(), "cannot set private XDG directory");
        }
    }
    ~PrivateXdg() {
        for (const auto& [name, previous] : saved_) {
            if (previous) setenv(name, previous->c_str(), 1);
            else unsetenv(name);
        }
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }
    PrivateXdg(const PrivateXdg&) = delete;
    PrivateXdg& operator=(const PrivateXdg&) = delete;
    const std::filesystem::path& root() const { return root_; }
    std::filesystem::path data() const { return root_ / "data"; }

private:
    std::filesystem::path root_;
    std::array<std::pair<const char*, std::optional<std::string>>, 2> saved_{{{"XDG_DATA_HOME", {}}, {"XDG_CONFIG_HOME", {}}}};
};

} // namespace c4
