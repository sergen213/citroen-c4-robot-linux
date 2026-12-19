// --validate-renderer and --benchmark: both open the selected backend through
// the normal runtime on the current display (there is no hidden path: the
// runtime pauses presentation while its window is hidden) and play the real
// race scene from an input script in private XDG dirs.
#include "core/private_xdg.hpp"
#include "core/replay.hpp"
#include "core/validate_common.hpp"
#include "platform/runtime.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace c4 {
namespace {
using validate::Check;
using validate::number;

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file.flush()) throw std::runtime_error("cannot write " + path.string());
}

std::string read_text(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + path.string());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// SDL picks X11 or Wayland from these; an explicit SDL_VIDEODRIVER (e.g. offscreen) is the caller's choice.
std::string display_problem() {
    for (const char* name : {"SDL_VIDEODRIVER", "DISPLAY", "WAYLAND_DISPLAY"})
        if (const char* value = std::getenv(name); value && *value) return {};
    return "no display: DISPLAY, WAYLAND_DISPLAY and SDL_VIDEODRIVER are unset; run it on a desktop session or a "
           "private Xvfb/KWin (tools/perf_private_kwin.sh). Nothing was rendered.";
}

std::string member(std::string_view object, std::string_view key) {
    try { return json_member(object, key); } catch (const std::exception&) { return "null"; }
}
std::uint64_t unsigned_member(std::string_view object, std::string_view key) {
    const auto text = member(object, key);
    return text == "null" ? 0 : std::stoull(text);
}

struct FrameStats {
    std::uint32_t width{}, height{};
    std::size_t distinct_colors{};
    double luminance_mean{}, luminance_stddev{}, differs_from_first{};
};

FrameStats frame_stats(const std::filesystem::path& path) {
    const auto bytes = read_text(path);
    std::size_t at = 0;
    const auto token = [&] {
        while (at < bytes.size() && std::isspace(static_cast<unsigned char>(bytes[at]))) ++at;
        const auto start = at;
        while (at < bytes.size() && !std::isspace(static_cast<unsigned char>(bytes[at]))) ++at;
        return bytes.substr(start, at - start);
    };
    if (token() != "P6") throw std::runtime_error("capture is not a binary PPM: " + path.string());
    FrameStats stats;
    stats.width = static_cast<std::uint32_t>(std::stoul(token()));
    stats.height = static_cast<std::uint32_t>(std::stoul(token()));
    if (token() != "255") throw std::runtime_error("capture is not 8-bit: " + path.string());
    ++at;
    const std::size_t pixels = static_cast<std::size_t>(stats.width) * stats.height;
    if (!pixels || bytes.size() - at < pixels * 3) throw std::runtime_error("truncated capture: " + path.string());
    const auto* rgb = reinterpret_cast<const unsigned char*>(bytes.data() + at);
    std::unordered_set<std::uint32_t> colors;
    double sum = 0, squares = 0;
    std::size_t different = 0;
    for (std::size_t i = 0; i < pixels; ++i) {
        const auto* p = rgb + i * 3;
        colors.insert(static_cast<std::uint32_t>(p[0]) << 16 | p[1] << 8 | p[2]);
        const double y = 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
        sum += y;
        squares += y * y;
        if (p[0] != rgb[0] || p[1] != rgb[1] || p[2] != rgb[2]) ++different;
    }
    stats.distinct_colors = colors.size();
    stats.luminance_mean = sum / pixels;
    stats.luminance_stddev = std::sqrt(std::max(0.0, squares / pixels - stats.luminance_mean * stats.luminance_mean));
    stats.differs_from_first = static_cast<double>(different) / pixels;
    return stats;
}

struct RuntimeRun {
    int status{-1};
    std::string error, diagnostics;
};

// One normal windowed runtime run: real race scene from a script, vsync off, no frame cap.
RuntimeRun run_scene(Settings settings, const PrivateXdg& xdg, std::string_view script, std::uint64_t source_frames,
                     const std::filesystem::path& capture) {
    settings.input_script = xdg.root() / "scene.input";
    write_file(settings.input_script, script);
    settings.source_frames = source_frames;
    settings.diagnostics_json = xdg.root() / "diagnostics.json";
    settings.capture = capture;
    settings.vsync = false;
    settings.frame_limit = 0;
    RuntimeRun run;
    try {
        run.status = run_runtime(settings);
        run.diagnostics = read_text(settings.diagnostics_json);
    } catch (const std::exception& error) {
        run.error = error.what();
    }
    return run;
}

// The Play + Up race start; the race phase is reached near source frame 346.
constexpr std::string_view race_script = "0 Play 1\n0 Up 1\n";
constexpr std::uint64_t renderer_source_frames = 384;
} // namespace

int run_validate_renderer(const Settings& base) {
    std::vector<Check> checks;
    std::string extra;
    {
        validate::StdoutToLog quiet;
        if (const auto problem = display_problem(); !problem.empty()) {
            checks.push_back({"display", false, problem});
        } else {
            PrivateXdg xdg("citroen-validate-renderer");
            Settings settings = base;
            settings.fullscreen = false;
            const auto capture = xdg.root() / "frame.ppm";
            const auto run = run_scene(settings, xdg, race_script, renderer_source_frames, capture);
            const auto& d = run.diagnostics;
            const std::string backend = d.empty() ? "null" : member(d, "backend");
            const std::string fallback = d.empty() ? "null" : member(d, "backend_fallback_reason");
            const bool created = run.error.empty() && backend == "\"" + settings.renderer + "\"" &&
                                 (fallback == "null" || fallback == "\"\"");
            checks.push_back({"backend_created", created,
                "requested " + settings.renderer + "; runtime " + (run.error.empty() ? "exit " + std::to_string(run.status)
                                                                                    : "threw: " + run.error) +
                "; backend " + backend + ", fallback reason " + fallback});
            if (!d.empty()) {
                const auto draws = member(d, "draw_calls");
                const auto frames = unsigned_member(d, "rendered_frames");
                const auto world = draws == "null" ? 0 : unsigned_member(draws, "world");
                const bool reached = member(d, "target_reached") == "true";
                checks.push_back({"scene_rendered", run.status == 0 && reached && frames > 0 && world > 0,
                    std::to_string(frames) + " presented frames over " + std::to_string(renderer_source_frames) +
                    " source frames (race start), target reached " + (reached ? "yes" : "no") + ", world draw calls " +
                    std::to_string(world)});
                const auto vulkan = member(d, "vulkan");
                if (settings.renderer == "vulkan" && vulkan != "null" && member(vulkan, "validation_enabled") == "true") {
                    const auto errors = unsigned_member(vulkan, "validation_errors");
                    checks.push_back({"backend_errors", run.status == 0 && errors == 0,
                        "Khronos validation enabled: " + std::to_string(errors) + " errors, " +
                        std::to_string(unsigned_member(vulkan, "validation_warnings")) + " warnings"});
                } else {
                    checks.push_back({"backend_errors", run.status == 0 && run.error.empty(),
                        std::string(settings.renderer == "vulkan"
                            ? "Vulkan calls checked by the runtime; Khronos validation not requested (set C4_VULKAN_VALIDATION=1 for counts)"
                            : "every frame's glGetError checked by the runtime") +
                        "; runtime " + (run.error.empty() ? "raised no backend error" : "threw: " + run.error)});
                }
                extra = "\"diagnostics_backend\":" + backend + ",\n\"draw_calls\":" + draws;
            }
            try {
                const auto stats = frame_stats(capture);
                checks.push_back({"framebuffer_non_uniform",
                    stats.distinct_colors > 64 && stats.luminance_stddev > 2 && stats.differs_from_first > 0.05,
                    "final frame " + std::to_string(stats.width) + "x" + std::to_string(stats.height) + ": " +
                    std::to_string(stats.distinct_colors) + " distinct colours, luminance mean " +
                    number(stats.luminance_mean, 1) + " stddev " + number(stats.luminance_stddev, 1) + ", " +
                    number(stats.differs_from_first * 100, 1) + "% of pixels differ from the first"});
            } catch (const std::exception& error) {
                checks.push_back({"framebuffer_non_uniform", false, error.what()});
            }
        }
    }
    return validate::report("validate-renderer", checks, extra);
}

int run_benchmark(const Settings& base) {
    std::vector<Check> checks;
    std::string extra;
    {
        validate::StdoutToLog quiet;
        if (const auto problem = display_problem(); !problem.empty()) {
            checks.push_back({"display", false, problem});
        } else {
            PrivateXdg xdg("citroen-benchmark");
            std::vector<std::uint64_t> presents;
            presents.reserve(1 << 16);
            set_present_observer([&](std::uint64_t ns) { presents.push_back(ns); });
            const auto run = run_scene(base, xdg, validate::standard_script, validate::standard_script_frames, {});
            set_present_observer({});
            const auto& d = run.diagnostics;
            const bool reached = !d.empty() && member(d, "target_reached") == "true";
            const std::string backend = d.empty() ? "null" : member(d, "backend");
            checks.push_back({"run_completed", run.error.empty() && run.status == 0 && reached,
                "runtime " + (run.error.empty() ? "exit " + std::to_string(run.status) : "threw: " + run.error) +
                ", " + std::to_string(validate::standard_script_frames) + " source frames reached " +
                (reached ? "yes" : "no") + ", backend " + backend});
            std::vector<double> ms;
            for (std::size_t i = 1; i < presents.size(); ++i) ms.push_back((presents[i] - presents[i - 1]) / 1e6);
            checks.push_back({"frame_samples", ms.size() >= 100,
                std::to_string(presents.size()) + " presentations timestamped (every one, not the 512-sample diagnostics ring)"});
            if (!ms.empty()) {
                const double total = std::accumulate(ms.begin(), ms.end(), 0.0);
                auto ordered = ms;
                std::sort(ordered.begin(), ordered.end());
                const auto count = ordered.size();
                const auto rank = [&](double q) {
                    return ordered[std::min(count - 1, static_cast<std::size_t>(std::ceil(q * count)) - 1)];
                };
                const double median = count % 2 ? ordered[count / 2] : (ordered[count / 2 - 1] + ordered[count / 2]) / 2;
                // Same definition as tools/benchmark_native.py: FPS of the mean of the slowest 1% / 0.1% intervals.
                const auto low = [&](double q) {
                    const auto n = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(count * q)));
                    const double mean = std::accumulate(ordered.end() - static_cast<std::ptrdiff_t>(n), ordered.end(), 0.0) / n;
                    return 1000.0 / mean;
                };
                const auto draws = d.empty() ? std::string("null") : member(d, "draw_calls");
                extra = "\"benchmark\":{\"backend\":" + backend + ",\"width\":" + std::to_string(base.width) +
                        ",\"height\":" + std::to_string(base.height) + ",\"fullscreen\":" + (base.fullscreen ? "true" : "false") +
                        ",\"vsync\":false,\"frame_limit\":0,\"source_frames\":" + std::to_string(validate::standard_script_frames) +
                        ",\"presented_frames\":" + std::to_string(presents.size()) +
                        ",\"measured_seconds\":" + number(total / 1000, 3) +
                        ",\"avg_fps\":" + number(1000.0 * count / total, 1) + ",\"median_ms\":" + number(median, 3) +
                        ",\"p95_ms\":" + number(rank(.95), 3) + ",\"p99_ms\":" + number(rank(.99), 3) +
                        ",\"max_ms\":" + number(ordered.back(), 3) + ",\"low_1pct_fps\":" + number(low(.01), 1) +
                        ",\"low_0_1pct_fps\":" + number(low(.001), 1) + ",\"draw_calls\":" + draws +
                        ",\"matrices\":\"tools/benchmark_native.py --suite perf (presets x backends, present trace, RSS/VRAM)\"}";
            }
        }
    }
    return validate::report("benchmark", checks, extra);
}

} // namespace c4
