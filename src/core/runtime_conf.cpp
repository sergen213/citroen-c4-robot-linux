#include "core/runtime_conf.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace c4 {
namespace {

[[noreturn]] void fail(std::string_view action, const std::filesystem::path& path, int error) {
    throw std::runtime_error(std::string(action) + ' ' + path.string() + ": " + std::strerror(error));
}

// False when PATH does not exist.
bool read_file(const std::filesystem::path& path, std::string& contents) {
    const int descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) {
        if (errno == ENOENT) return false;
        fail("open config", path, errno);
    }
    contents.clear();
    std::array<char, 4096> buffer{};
    for (;;) {
        const auto count = ::read(descriptor, buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) {
            const int error = errno;
            ::close(descriptor);
            fail("read config", path, error);
        }
        if (count == 0) break;
        contents.append(buffer.data(), static_cast<std::size_t>(count));
    }
    ::close(descriptor);
    return true;
}

bool positive_decimal(std::string_view text, int& value) {
    if (text.empty() || text.front() == '0') return false;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size();
}

int schema_of(std::string_view contents) {
    constexpr std::string_view blank = " \t\r";
    while (!contents.empty()) {
        const auto newline = contents.find('\n');
        std::string_view line = contents.substr(0, newline);
        contents = newline == std::string_view::npos ? std::string_view() : contents.substr(newline + 1);
        const auto key_begin = line.find_first_not_of(blank);
        if (key_begin == std::string_view::npos) continue;
        line.remove_prefix(key_begin);
        const auto key_end = line.find_first_of(blank);
        if (line.substr(0, key_end) != "version") continue;
        if (key_end == std::string_view::npos) return 0;
        line.remove_prefix(key_end);
        line.remove_prefix(std::min(line.size(), line.find_first_not_of(blank)));
        line = line.substr(0, line.find_first_of(blank));
        int schema = 0;
        return positive_decimal(line, schema) ? schema : 0;
    }
    return 0;
}

void sync_directory(const std::filesystem::path& path) {
    const auto directory = path.parent_path().empty() ? std::filesystem::path(".") : path.parent_path();
    const int descriptor = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (descriptor < 0) fail("open config directory", directory, errno);
    const int result = ::fsync(descriptor);
    const int error = errno;
    ::close(descriptor);
    if (result != 0) fail("sync config directory", directory, error);
}

void write_atomically(const std::filesystem::path& path, std::string_view contents) {
    std::string temporary = path.string() + ".tmp-XXXXXX";
    const int descriptor = ::mkstemp(temporary.data());
    if (descriptor < 0) fail("create config snapshot", path, errno);
    const auto abandon = [&](std::string_view action, int error) {
        ::close(descriptor);
        ::unlink(temporary.c_str());
        fail(action, path, error);
    };
    if (::fchmod(descriptor, 0600) != 0) abandon("set config snapshot permissions for", errno);
    std::size_t written = 0;
    while (written < contents.size()) {
        const auto count = ::write(descriptor, contents.data() + written, contents.size() - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) abandon("write config snapshot", count < 0 ? errno : EIO);
        written += static_cast<std::size_t>(count);
    }
    if (::fsync(descriptor) != 0) abandon("sync config snapshot", errno);
    if (::close(descriptor) != 0) {
        const int error = errno;
        ::unlink(temporary.c_str());
        fail("close config snapshot", path, error);
    }
    if (::rename(temporary.c_str(), path.c_str()) != 0) {
        const int error = errno;
        ::unlink(temporary.c_str());
        fail("replace config snapshot", path, error);
    }
    sync_directory(path);
}

void move_file(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (::rename(from.c_str(), to.c_str()) != 0) fail("move config to " + to.string() + " from", from, errno);
}

bool regular_file(const std::filesystem::path& path) {
    struct stat status{};
    if (::lstat(path.c_str(), &status) == 0) return S_ISREG(status.st_mode);
    if (errno != ENOENT) fail("inspect config", path, errno);
    return false;
}

// Highest schema >= 2 with a regular runtime.conf.v<schema>.bak beside PATH; 0 when none.
int newest_snapshot(const std::filesystem::path& path) {
    const auto prefix = path.filename().string() + ".v";
    constexpr std::string_view suffix = ".bak";
    const auto directory = path.parent_path().empty() ? std::filesystem::path(".") : path.parent_path();
    int newest = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if (name.size() <= prefix.size() + suffix.size() || !name.starts_with(prefix) || !name.ends_with(suffix)) continue;
        int schema = 0;
        if (!positive_decimal(std::string_view(name).substr(prefix.size(), name.size() - prefix.size() - suffix.size()), schema))
            continue;
        if (schema >= 2 && schema > newest && regular_file(entry.path())) newest = schema;
    }
    return newest;
}

} // namespace

std::filesystem::path config_path() {
    std::filesystem::path base;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        base = xdg;
        if (!base.is_absolute()) throw std::runtime_error("XDG_CONFIG_HOME: must be an absolute path");
    } else {
        const char* home = std::getenv("HOME");
        if (!home || !std::filesystem::path(home).is_absolute())
            throw std::runtime_error("HOME: must be an absolute path when XDG_CONFIG_HOME is unset or empty");
        base = std::filesystem::path(home) / ".config";
    }
    return base / "citroen-c4-robot" / "runtime.conf";
}

int runtime_conf_schema(const std::filesystem::path& path) {
    std::string contents;
    return read_file(path, contents) ? schema_of(contents) : 0;
}

std::filesystem::path runtime_conf_snapshot(const std::filesystem::path& path, int schema) {
    auto snapshot = path;
    snapshot += ".v" + std::to_string(schema) + ".bak";
    return snapshot;
}

void snapshot_older_runtime_conf(const std::filesystem::path& path, int written_schema) {
    std::string contents;
    if (!read_file(path, contents)) return;
    if (const int schema = schema_of(contents); schema >= 1 && schema < written_schema)
        write_atomically(runtime_conf_snapshot(path, schema), contents);
}

bool legacy_runtime_conf_reader(std::string_view release_version) {
    std::array<unsigned, 3> parts{};
    const char* cursor = release_version.data();
    const char* const end = cursor + release_version.size();
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const auto [next, error] = std::from_chars(cursor, end, parts[index]);
        const bool last = index + 1 == parts.size();
        if (error != std::errc() || next == cursor ||
            (last ? next != end && *next != '-' : next == end || *next != '.'))
            throw std::runtime_error("invalid release version: " + std::string(release_version));
        cursor = last ? next : next + 1;
    }
    return parts < std::array<unsigned, 3>{0, 1, 5};
}

RuntimeConfSwitch select_runtime_conf(const std::filesystem::path& path, bool legacy_reader) {
    RuntimeConfSwitch result;
    const int schema = runtime_conf_schema(path);
    if (legacy_reader) {
        if (schema <= 1) return result;
        result.kept = runtime_conf_snapshot(path, schema);
        result.kept_schema = schema;
        move_file(path, result.kept);
        if (const auto old = runtime_conf_snapshot(path, 1); regular_file(old)) {
            move_file(old, path);
            result.action = RuntimeConfSwitch::Action::Restored;
            result.restored_schema = 1;
        } else {
            result.action = RuntimeConfSwitch::Action::Reset;
        }
    } else {
        if (schema != 1) return result;
        const int newest = newest_snapshot(path);
        if (newest == 0) return result;
        result.kept = runtime_conf_snapshot(path, 1);
        result.kept_schema = 1;
        move_file(path, result.kept);
        move_file(runtime_conf_snapshot(path, newest), path);
        result.action = RuntimeConfSwitch::Action::Restored;
        result.restored_schema = newest;
    }
    sync_directory(path);
    return result;
}

} // namespace c4
