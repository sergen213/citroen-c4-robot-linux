#include "core/headless.hpp"

#include "assets/GpuImage.hpp"
#include "core/game_session.hpp"
#include "core/replay.hpp"
#include "core/source_clock.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace c4 {
namespace {
// Headless runs have no device to query. cold_gpu_image_context clamps every
// actual cap into [256, 4096]; every recorded windowed run (AMD RX 7900 XTX
// radeonsi GL, RADV Vulkan and llvmpipe GL) reports maxImageDimension2D /
// GL_MAX_TEXTURE_SIZE 16384 with verified mip storage, which prepares at 4096.
// Feeding that same cap keeps source texture preparation identical to windowed play.
constexpr std::uint32_t headless_backend_texture_limit = 16384;
constexpr bool headless_backend_mip_witness = true;

struct HeadlessRun {
    std::uint64_t requested_source_frames{};
    std::uint64_t completed_source_frames{};
    bool target_reached{};
    std::string_view failure_reason;
    bool input_scenario_finished{};
};

struct FileClose {
    void operator()(std::FILE* file) const noexcept { std::fclose(file); }
};

void json_string(std::string& out, std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (const unsigned char byte : text) {
        if (byte == '"' || byte == '\\') {
            out += '\\';
            out += static_cast<char>(byte);
        } else if (byte < 0x20) {
            out += "\\u00";
            out += hex[byte >> 4];
            out += hex[byte & 15];
        } else out += static_cast<char>(byte);
    }
    out += '"';
}

void write_headless_diagnostics(const std::filesystem::path& path, const Settings& settings,
                                const assets::GpuImageRuntimeContext& context,
                                const HeadlessRun& run, const std::string& game) {
    std::string out = "{\n\"schema_version\":1,\n\"runtime_kind\":\"native-headless\",\n";
    out += "\"backend\":null,\n";
    out += "\"source_frames\":" + std::to_string(run.completed_source_frames) + ",\n";
    out += "\"requested_source_frames\":" + std::to_string(run.requested_source_frames) + ",\n";
    out += "\"completed_source_frames\":" + std::to_string(run.completed_source_frames) + ",\n";
    out += "\"last_source_frame_index\":";
    out += run.completed_source_frames ? std::to_string(run.completed_source_frames - 1) : "null";
    out += ",\n\"target_reached\":";
    out += run.target_reached ? "true" : "false";
    out += ",\n\"finite_stop_failure_reason\":";
    if (run.failure_reason.empty()) out += "null";
    else json_string(out, run.failure_reason);
    out += ",\n\"input_scenario_finished\":";
    out += run.input_scenario_finished ? "true" : "false";
    out += ",\n\"source_texture_preparation\":{\n"
           "\"original_cold_limit_policy\":\"nonzero_feature_word_cold_limit\",\n"
           "\"original_cold_limit_proof\":\"native_equivalent_inference\",\n"
           "\"original_caps_observed\":false,\n"
           "\"current_backend_mip_witness\":null,\n";
    out += "\"prepared_context_mip_witness\":";
    out += headless_backend_mip_witness ? "true" : "false";
    out += ",\n\"current_backend_limit\":null,\n";
    out += "\"assumed_backend_limit\":" + std::to_string(headless_backend_texture_limit) + ",\n";
    out += "\"prepared_context_limit\":" + std::to_string(context.maximum_dimension) + "\n},\n";
    out += "\"source_input\":{\"live_input\":false,\"input_script\":";
    if (settings.input_script.empty()) out += "null";
    else json_string(out, settings.input_script.native());
    out += ",\"replay\":";
    if (settings.replay.empty()) out += "null";
    else json_string(out, settings.replay.native());
    out += "},\n\"ghost_saving\":false,\n\"viewport\":{\"width\":" + std::to_string(settings.width) +
           ",\"height\":" + std::to_string(settings.height) + "},\n";
    out += "\"audio\":{\"mode\":\"offline\",\"device_open\":false},\n";
    out += "\"game\":";
    out += game;
    out += "\n}\n";

    const auto& filename = path.native();
    std::unique_ptr<std::FILE, FileClose> file(std::fopen(filename.c_str(), "wbx"));
    if (!file)
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot exclusively create headless diagnostics: " + filename);
    if (std::fwrite(out.data(), 1, out.size(), file.get()) != out.size())
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot write headless diagnostics: " + filename);
    if (std::fclose(file.release()) != 0)
        throw std::system_error(errno ? errno : EIO, std::generic_category(),
                                "cannot finish headless diagnostics: " + filename);
}
} // namespace

assets::GpuImageRuntimeContext headless_gpu_context() {
    return assets::cold_gpu_image_context(
        headless_backend_texture_limit, headless_backend_texture_limit, headless_backend_mip_witness);
}

int run_headless(const Settings& settings) {
    // --replay has already set input_script and source_frames (prepare_replay).
    if (!settings.source_frames) throw std::runtime_error("--headless requires --source-frames or --replay");
    const auto context = headless_gpu_context();
    GameSessionOptions options;
    options.offline_audio = true;
    options.persist_ghosts = false; // validation runs never touch the user's best-time ghost
    std::cout << "Headless: offline audio; best-time ghost saving is disabled for this run\n";
    GameSession game(settings, context, options);
    game.set_viewport(settings.width, settings.height, settings.fullscreen);

    // Same tick body order as the windowed advance_game: update, target check,
    // advance the deadline, then honor a source quit. Live input stays idle;
    // an --input-script replaces it inside GameSession::update.
    HeadlessRun run;
    run.requested_source_frames = settings.source_frames;
    SourceClock clock(0);
    const game::InputSnapshot idle_input{};
    const ui::MenuInput idle_menu{};
    bool source_quit = false;
    while (true) {
        game.update(idle_input, idle_menu, clock.next_tick_seconds());
        if (game.source_frames() == run.requested_source_frames) break;
        clock.advance();
        if (game.finished()) { source_quit = true; break; }
    }
    if (const auto error = game.audio().error(); !error.empty())
        throw std::runtime_error("Native game offline audio: " + error);
    run.completed_source_frames = game.source_frames();
    run.target_reached = run.completed_source_frames == run.requested_source_frames;
    if (source_quit) run.failure_reason = "source_quit_before_source_target";
    run.input_scenario_finished = game.input_scenario_finished();

    const auto final_game = game.diagnostics();
    if (!settings.diagnostics_json.empty())
        write_headless_diagnostics(settings.diagnostics_json, settings, context, run, final_game);
    std::cout << "Headless source run: " << run.completed_source_frames << " of "
              << run.requested_source_frames << " source frames ("
              << static_cast<double>(run.completed_source_frames) / 32.0 << " s at 32 Hz)";
    if (!settings.input_script.empty())
        std::cout << "; input script " << (run.input_scenario_finished ? "finished" : "not finished");
    if (!run.failure_reason.empty()) std::cout << "; stopped: " << run.failure_reason;
    if (!settings.diagnostics_json.empty()) std::cout << "; diagnostics: " << settings.diagnostics_json.string();
    std::cout << '\n';
    if (!settings.replay.empty())
        return finish_replay(settings, run.completed_source_frames, run.target_reached, final_game, std::cout);
    return run.target_reached ? 0 : 1;
}

} // namespace c4
