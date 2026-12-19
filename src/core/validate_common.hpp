#pragma once

// Shared pieces of the --validate-* / --benchmark developer modes: a JSON
// report written to stdout, stdout kept clean while the game logs, and a
// headless session stepped one 32 Hz source tick at a time.
#include "core/game_session.hpp"
#include "core/headless.hpp"
#include "core/source_clock.hpp"

#include <cmath>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace c4::validate {

inline void quote(std::string& out, std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (const unsigned char byte : text) {
        if (byte == '"' || byte == '\\') { out += '\\'; out += static_cast<char>(byte); }
        else if (byte < 0x20) { out += "\\u00"; out += hex[byte >> 4]; out += hex[byte & 15]; }
        else out += static_cast<char>(byte);
    }
    out += '"';
}

inline std::string number(double value, int precision = 3) {
    if (!std::isfinite(value)) return "null";
    std::ostringstream out;
    out << std::fixed << std::setprecision(precision) << value;
    return out.str();
}

// One named check with its measured detail.
struct Check {
    std::string name;
    bool passed{};
    std::string detail;
};

// {"mode":..., "checks":[...], "passed":N, "failed":N, "result":"pass|fail"} on stdout.
inline int report(std::string_view mode, const std::vector<Check>& checks, std::string_view extra = {}) {
    std::string out = "{\n\"mode\":";
    quote(out, mode);
    out += ",\n\"checks\":[";
    int passed = 0, failed = 0;
    for (std::size_t i = 0; i < checks.size(); ++i) {
        (checks[i].passed ? passed : failed) += 1;
        out += i ? ",\n{\"name\":" : "\n{\"name\":";
        quote(out, checks[i].name);
        out += checks[i].passed ? ",\"passed\":true,\"detail\":" : ",\"passed\":false,\"detail\":";
        quote(out, checks[i].detail);
        out += '}';
    }
    out += "\n],\n";
    if (!extra.empty()) { out += extra; out += ",\n"; }
    out += "\"passed\":" + std::to_string(passed) + ",\n\"failed\":" + std::to_string(failed) + ",\n\"result\":";
    out += failed == 0 && passed > 0 ? "\"pass\"" : "\"fail\"";
    out += "\n}\n";
    std::cout << out << std::flush;
    return failed == 0 && passed > 0 ? 0 : 1;
}

// Routes std::cout to std::clog while the game runs so stdout carries only the report.
class StdoutToLog {
public:
    StdoutToLog() : previous_(std::cout.rdbuf(std::clog.rdbuf())) {}
    ~StdoutToLog() { std::cout.rdbuf(previous_); }
    StdoutToLog(const StdoutToLog&) = delete;
    StdoutToLog& operator=(const StdoutToLog&) = delete;

private:
    std::streambuf* previous_;
};

// Headless session, offline audio, ghost saving off, stepped tick by tick.
class Session {
public:
    Session(const Settings& settings, const assets::GpuImageRuntimeContext& context)
        : session_(settings, context, options()) {
        session_.set_viewport(settings.width, settings.height, settings.fullscreen);
    }
    void tick(game::InputSnapshot input = {}) {
        session_.update(input, {}, clock_.next_tick_seconds());
        clock_.advance();
    }
    void command(game::UiCommand command) {
        game::InputSnapshot input;
        input.ui_command = command;
        tick(input);
    }
    // Play from the menu and hold Up until the race phase; false if it never starts.
    bool start_race() {
        command(game::UiCommand::play);
        game::InputSnapshot up;
        up.key_cuu = true;
        for (int n = 0; n < 3000 && state().phase != game::GamePhase::race; ++n) tick(up);
        return state().phase == game::GamePhase::race;
    }
    GameSession& game() { return session_; }
    const game::SharedState& state() const { return session_.state(); }
    const game::ComponentIds& ids() const { return session_.ids(); }
    physics::Body& player() { return session_.physics().body(session_.ids().p_aracgovde); }

private:
    static GameSessionOptions options() {
        GameSessionOptions result;
        result.offline_audio = true;
        result.persist_ghosts = false;
        return result;
    }
    GameSession session_;
    SourceClock clock_{0};
};

// The same 10-second (320-frame) script as tests/source_backend_compare.input,
// run to 640 source frames by --self-test framerate checks and --benchmark.
inline constexpr std::string_view standard_script = "0 Play 1\n0 Up 1\n192 C 1\n193 C 0\n288 Up 0\n";
inline constexpr std::uint64_t standard_script_frames = 640;

} // namespace c4::validate
