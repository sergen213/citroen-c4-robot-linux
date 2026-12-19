// Test helper: turns a --headless --diagnostics-json report into the --record
// sidecar (FILE.state.json) with the same writer the windowed recorder uses.
#include "core/replay.hpp"

#include <charconv>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    try {
        if (argc != 3) {
            std::cerr << "usage: c4-replay-state-tool HEADLESS-DIAGNOSTICS.json OUT.state.json\n";
            return 2;
        }
        std::ifstream file(argv[1], std::ios::binary);
        if (!file) throw std::runtime_error(std::string("cannot read ") + argv[1]);
        const std::string report{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto frames_text = c4::json_member(report, "completed_source_frames");
        std::uint64_t frames{};
        const auto parsed = std::from_chars(frames_text.data(), frames_text.data() + frames_text.size(), frames);
        if (parsed.ec != std::errc{} || parsed.ptr != frames_text.data() + frames_text.size())
            throw std::runtime_error("invalid completed_source_frames");
        c4::write_replay_state(argv[2], frames, c4::json_member(report, "game"));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "c4-replay-state-tool: " << error.what() << '\n';
        return 1;
    }
}
