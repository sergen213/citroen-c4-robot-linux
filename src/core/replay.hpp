#pragma once

#include "core/settings.hpp"
#include "game/GameState.hpp"
#include "game/InputScenario.hpp"
#include "game/ui/NativeUi.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace c4 {

// FILE.state.json beside a --record FILE.
std::filesystem::path replay_state_path(const std::filesystem::path& recording);
// Exclusively creates the sidecar: completed_source_frames plus the final
// source_raw/source_vector_raw/source_array_raw/source_state dictionaries,
// copied verbatim from a GameSession::diagnostics() document.
void write_replay_state(const std::filesystem::path& path, std::uint64_t completed_source_frames,
                        std::string_view game_diagnostics);
// Raw JSON text of a top-level member of an object document; throws if absent.
std::string json_member(std::string_view object, std::string_view key);

struct ReplayComparison {
    bool equal{};
    std::string first_difference; // "path: recorded X, replayed Y" when unequal
};
ReplayComparison compare_replay_state(std::string_view sidecar, std::string_view game_diagnostics);

// --replay FILE: the recording becomes the input script; source_frames is the
// sidecar's completed_source_frames, or the scenario end without a sidecar.
void prepare_replay(Settings& settings, std::ostream& log);
// Prints the verdict. 0: final dictionaries equal the sidecar; 1: they differ or
// the run stopped short; 2: no sidecar, so no comparison was possible.
int finish_replay(const Settings& settings, std::uint64_t completed_source_frames, bool target_reached,
                  std::string_view game_diagnostics, std::ostream& out);

// --record FILE: appends each source tick's published input as scenario lines.
class InputRecording {
public:
    explicit InputRecording(const std::filesystem::path& path);
    // menu: the live UI input of the same tick; menu_interactive: a menu or panel
    // accepted pointer/keyboard navigation (cursor shown).
    void tick(std::uint64_t frame, game::InputSnapshot published, std::span<const game::UiCommand> commands,
              const ui::MenuInput& menu, bool menu_interactive);
    // Closes the recording, writes FILE.state.json and warns about anything the
    // scenario format could not express.
    void finish(std::uint64_t completed_source_frames, std::string_view game_diagnostics, std::ostream& warnings);

private:
    struct FileClose { void operator()(std::FILE* file) const noexcept { std::fclose(file); } };
    std::filesystem::path path_;
    std::unique_ptr<std::FILE, FileClose> file_;
    game::InputRecorder recorder_;
    std::string pending_;
    std::uint64_t lines_{}, bytes_{};
    std::uint64_t pointer_clicks_{}, enter_presses_{}, tab_presses_{}, menu_arrows_{};
    std::uint64_t collapsed_command_frames_{};
    std::uint64_t first_unrecordable_frame_{};
    bool any_unrecordable_{};
};

} // namespace c4
