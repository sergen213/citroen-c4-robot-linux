#include "core/replay.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace c4 {
namespace {
constexpr std::array<std::string_view, 4> compared_dictionaries{
    "source_raw", "source_vector_raw", "source_array_raw", "source_state"};

[[noreturn]] void malformed(std::string_view what) {
    throw std::runtime_error("malformed replay JSON: " + std::string(what));
}

std::size_t skip_space(std::string_view text, std::size_t at) {
    while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t')) ++at;
    return at;
}

// Returns one past the closing quote of the string starting at at.
std::size_t string_end(std::string_view text, std::size_t at) {
    if (at >= text.size() || text[at] != '"') malformed("expected string");
    for (++at; at < text.size(); ++at) {
        if (text[at] == '\\') ++at;
        else if (text[at] == '"') return at + 1;
    }
    malformed("unterminated string");
}

using Leaves = std::vector<std::pair<std::string, std::string>>;

// Walks one JSON value; with leaves, appends every scalar (and empty container)
// as path=raw text. Returns one past the value.
std::size_t walk(std::string_view text, std::size_t at, const std::string& path, Leaves* leaves) {
    at = skip_space(text, at);
    if (at >= text.size()) malformed("truncated value");
    const char open = text[at];
    if (open == '{' || open == '[') {
        const char close = open == '{' ? '}' : ']';
        at = skip_space(text, at + 1);
        if (at < text.size() && text[at] == close) {
            if (leaves) leaves->emplace_back(path, open == '{' ? "{}" : "[]");
            return at + 1;
        }
        for (std::size_t index = 0;; ++index) {
            std::string child;
            if (open == '{') {
                at = skip_space(text, at);
                const auto key_end = string_end(text, at);
                if (leaves) child = (path.empty() ? "" : path + ".") + std::string(text.substr(at + 1, key_end - at - 2));
                at = skip_space(text, key_end);
                if (at >= text.size() || text[at] != ':') malformed("expected ':'");
                ++at;
            } else if (leaves) child = path + "[" + std::to_string(index) + "]";
            at = skip_space(text, walk(text, at, child, leaves));
            if (at >= text.size()) malformed("truncated container");
            if (text[at] == close) return at + 1;
            if (text[at] != ',') malformed("expected ',' or container end");
            ++at;
        }
    }
    std::size_t end = at;
    if (open == '"') end = string_end(text, at);
    else {
        while (end < text.size() && text[end] != ',' && text[end] != '}' && text[end] != ']' &&
               text[end] != ' ' && text[end] != '\n' && text[end] != '\r' && text[end] != '\t') ++end;
        if (end == at) malformed("empty value");
    }
    if (leaves) leaves->emplace_back(path, std::string(text.substr(at, end - at)));
    return end;
}

std::optional<std::string_view> find_member(std::string_view object, std::string_view key) {
    auto at = skip_space(object, 0);
    if (at >= object.size() || object[at] != '{') malformed("expected object");
    at = skip_space(object, at + 1);
    if (at < object.size() && object[at] == '}') return std::nullopt;
    while (true) {
        at = skip_space(object, at);
        const auto key_end = string_end(object, at);
        const auto name = object.substr(at + 1, key_end - at - 2);
        at = skip_space(object, key_end);
        if (at >= object.size() || object[at] != ':') malformed("expected ':'");
        const auto start = skip_space(object, at + 1);
        const auto end = walk(object, start, {}, nullptr);
        if (name == key) return object.substr(start, end - start);
        at = skip_space(object, end);
        if (at >= object.size()) malformed("truncated object");
        if (object[at] == '}') return std::nullopt;
        if (object[at] != ',') malformed("expected ','");
        ++at;
    }
}

Leaves dictionaries(std::string_view document) {
    Leaves leaves;
    for (const auto name : compared_dictionaries) {
        const auto member = find_member(document, name);
        if (!member) leaves.emplace_back(std::string(name), "<missing>");
        else walk(*member, 0, std::string(name), &leaves);
    }
    return leaves;
}

std::string read_text(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + path.string());
    std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad()) throw std::runtime_error("cannot read " + path.string());
    return text;
}

std::uint64_t parse_frames(std::string_view text, const std::filesystem::path& source) {
    std::uint64_t value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value == 0 ||
        value > game::InputScenario::max_frame + 1)
        throw std::runtime_error("invalid completed_source_frames in " + source.string());
    return value;
}

void write_exclusive(const std::filesystem::path& path, std::string_view text, std::string_view what) {
    struct FileClose { void operator()(std::FILE* file) const noexcept { std::fclose(file); } };
    std::unique_ptr<std::FILE, FileClose> file(std::fopen(path.c_str(), "wbx"));
    const auto failure = [&](std::string_view action) {
        return std::system_error(errno ? errno : EIO, std::generic_category(),
                                 std::string(action) + " " + std::string(what) + ": " + path.string());
    };
    if (!file) throw failure("cannot exclusively create");
    if (std::fwrite(text.data(), 1, text.size(), file.get()) != text.size()) throw failure("cannot write");
    if (std::fclose(file.release()) != 0) throw failure("cannot finish");
}
} // namespace

std::filesystem::path replay_state_path(const std::filesystem::path& recording) {
    auto path = recording;
    path += ".state.json";
    return path;
}

std::string json_member(std::string_view object, std::string_view key) {
    const auto member = find_member(object, key);
    if (!member) throw std::runtime_error("JSON document has no \"" + std::string(key) + "\" member");
    return std::string(*member);
}

void write_replay_state(const std::filesystem::path& path, std::uint64_t completed_source_frames,
                        std::string_view game_diagnostics) {
    std::string out = "{\n\"schema_version\":1,\n\"kind\":\"c4-replay-state\",\n\"completed_source_frames\":";
    out += std::to_string(completed_source_frames);
    for (const auto name : compared_dictionaries) {
        out += ",\n\"";
        out += name;
        out += "\":";
        out += json_member(game_diagnostics, name);
    }
    out += "\n}\n";
    write_exclusive(path, out, "replay state");
}

ReplayComparison compare_replay_state(std::string_view sidecar, std::string_view game_diagnostics) {
    const auto recorded = dictionaries(sidecar);
    const auto replayed = dictionaries(game_diagnostics);
    const auto count = std::max(recorded.size(), replayed.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (i >= recorded.size())
            return {false, replayed[i].first + ": not recorded, replayed " + replayed[i].second};
        if (i >= replayed.size())
            return {false, recorded[i].first + ": recorded " + recorded[i].second + ", missing in replay"};
        if (recorded[i].first != replayed[i].first)
            return {false, recorded[i].first + ": key layout differs (replay has " + replayed[i].first + " here)"};
        if (recorded[i].second != replayed[i].second)
            return {false, recorded[i].first + ": recorded " + recorded[i].second +
                               ", replayed " + replayed[i].second};
    }
    return {true, {}};
}

void prepare_replay(Settings& settings, std::ostream& log) {
    const auto sidecar = replay_state_path(settings.replay);
    settings.input_script = settings.replay;
    std::uint64_t frames{};
    if (std::filesystem::is_regular_file(sidecar)) {
        frames = parse_frames(json_member(read_text(sidecar), "completed_source_frames"), sidecar);
        log << "Replay: " << settings.replay.string() << " for its recorded " << frames
            << " source frames; final state is compared with " << sidecar.string() << '\n';
    } else {
        frames = game::InputScenario::load(settings.replay).last_frame() + 1;
        log << "Replay: no " << sidecar.string() << "; running to the scenario end (" << frames
            << " source frames) without a state comparison\n";
    }
    if (settings.source_frames && settings.source_frames != frames)
        throw std::runtime_error("--source-frames " + std::to_string(settings.source_frames) +
                                 " conflicts with the replay length of " + std::to_string(frames) + " source frames");
    settings.source_frames = frames;
}

int finish_replay(const Settings& settings, std::uint64_t completed_source_frames, bool target_reached,
                  std::string_view game_diagnostics, std::ostream& out) {
    const auto sidecar = replay_state_path(settings.replay);
    if (!target_reached) {
        out << "Replay FAILED: stopped after " << completed_source_frames << " of "
            << settings.source_frames << " source frames\n";
        return 1;
    }
    if (!std::filesystem::is_regular_file(sidecar)) {
        out << "Replay ran " << completed_source_frames << " source frames; no comparison was possible ("
            << sidecar.string() << " is missing)\n";
        return 2;
    }
    const auto comparison = compare_replay_state(read_text(sidecar), game_diagnostics);
    if (!comparison.equal) {
        out << "Replay MISMATCH after " << completed_source_frames << " source frames; first differing key: "
            << comparison.first_difference << '\n';
        return 1;
    }
    out << "Replay OK: final source state matches " << sidecar.string() << " after "
        << completed_source_frames << " source frames\n";
    return 0;
}

InputRecording::InputRecording(const std::filesystem::path& path)
    : path_(path), file_(std::fopen(path.c_str(), "wbx")) {
    if (!file_)
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot exclusively create --record file: " + path.string());
}

void InputRecording::tick(std::uint64_t frame, game::InputSnapshot published,
                          std::span<const game::UiCommand> commands, const ui::MenuInput& menu,
                          bool menu_interactive) {
    // Live play never sets ui_command on the published snapshot: commands come
    // from the UI inside the tick. The scenario holds one per frame.
    if (!commands.empty()) published.ui_command = commands.back();
    if (commands.size() > 1) ++collapsed_command_frames_;
    const bool unrecordable = menu.pointer_pressed || menu.enter || menu.tab ||
        (menu_interactive && (menu.left || menu.right || menu.escape_pressed));
    pointer_clicks_ += menu.pointer_pressed;
    enter_presses_ += menu.enter;
    tab_presses_ += menu.tab;
    menu_arrows_ += menu_interactive && (menu.left || menu.right || menu.escape_pressed);
    if (unrecordable && !any_unrecordable_) {
        any_unrecordable_ = true;
        first_unrecordable_frame_ = frame;
    }
    pending_.clear();
    recorder_.record(frame, published, pending_);
    if (pending_.empty()) return;
    if (std::fwrite(pending_.data(), 1, pending_.size(), file_.get()) != pending_.size())
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot write --record file: " + path_.string());
    bytes_ += pending_.size();
    for (const char c : pending_) lines_ += c == '\n';
}

void InputRecording::finish(std::uint64_t completed_source_frames, std::string_view game_diagnostics,
                            std::ostream& warnings) {
    if (completed_source_frames) {
        pending_.clear();
        recorder_.finish(completed_source_frames - 1, pending_);
        bytes_ += pending_.size();
        ++lines_;
        if (std::fwrite(pending_.data(), 1, pending_.size(), file_.get()) != pending_.size())
            throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                    "cannot write --record file: " + path_.string());
    }
    if (std::fclose(file_.release()) != 0)
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot finish --record file: " + path_.string());
    const auto sidecar = replay_state_path(path_);
    write_replay_state(sidecar, completed_source_frames, game_diagnostics);
    warnings << "Recorded " << completed_source_frames << " source frames to " << path_.string()
             << "; final state in " << sidecar.string() << '\n';
    if (any_unrecordable_) {
        warnings << "Warning: --record could not express some live menu input (first at source frame "
                 << first_unrecordable_frame_ << "): " << pointer_clicks_ << " pointer clicks, "
                 << enter_presses_ << " Enter, " << tab_presses_ << " Tab, " << menu_arrows_
                 << " Left/Right/Escape presses on an open menu. The scenario format has no pointer or "
                    "menu-navigation events; only the UI commands they produced (Play, Resume, Restart, "
                    "Menu, Help, CloseHelp, Quit, SelectLocal, SelectWeb) were recorded. Menu-only changes "
                    "(volume, brightness, music, color, graphics panel, focus) are not replayed, so "
                    "--replay may report a mismatch.\n";
    }
    if (collapsed_command_frames_)
        warnings << "Warning: " << collapsed_command_frames_
                 << " source frames dispatched several UI commands; the scenario keeps only the last one.\n";
    if (const auto inexact = recorder_.inexact_mouse_force_frames())
        warnings << "Warning: " << inexact
                 << " source frames had a mouse force with no exact scenario decimal; the nearest was written.\n";
    if (lines_ > game::InputScenario::max_lines || bytes_ > game::InputScenario::max_bytes)
        warnings << "Warning: the recording has " << lines_ << " lines / " << bytes_
                 << " bytes, above the input-scenario limits (" << game::InputScenario::max_lines << " lines, "
                 << game::InputScenario::max_bytes << " bytes); --replay will refuse it.\n";
}

} // namespace c4
