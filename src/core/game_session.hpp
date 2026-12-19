#pragma once

#include "assets/GpuImage.hpp"
#include "game/GameState.hpp"
#include "game/ui/NativeUi.hpp"
#include "render_scene.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace c4 {

struct GameSessionOptions {
    // Windowed play opens the SDL audio device and falls back to the offline
    // mixer; headless validation never opens a device.
    bool offline_audio = false;
    // False keeps a finished race's best-time ghost in memory (same source
    // state as a successful save) without writing the user's data directory.
    bool persist_ghosts = true;
};

// Owns the world and every borrower; the final render scene never moves.
class GameSession {
public:
    GameSession(const Settings& settings, const assets::GpuImageRuntimeContext& file_context,
                const GameSessionOptions& options = {});
    ~GameSession();
    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    rendering::RenderScene& scene();
    ui::NativeUi& ui();
    void set_viewport(int pixel_width, int pixel_height, bool fullscreen);
    void update(game::InputSnapshot input, const ui::MenuInput& menu, double seconds_deadlines);
    rendering::FrameSnapshot frame(int pixel_width, int pixel_height) const;
    bool finished() const;
    std::uint64_t source_frames() const;
    bool input_scenario_finished() const;
    // Non-none UI commands dispatched by the last update, in dispatch order.
    std::span<const game::UiCommand> ui_commands() const;
    // Read-only views for headless validation (--self-test).
    const game::SharedState& state() const;
    const game::ComponentIds& ids() const;
    const physics::PhysicsWorld& physics() const;
    // Mutable bodies for --validate-physics probes (e.g. lifting the car to test the source gravity).
    physics::PhysicsWorld& physics();
    const std::vector<game::VisualState>& visuals() const;
    // Called with each source SOUND name started from now on (empty function clears).
    void observe_sounds(std::function<void(std::string_view)> observer);
    std::string diagnostics() const;
    audio::Audio& audio();
    bool cursor_visible() const;
    physics::Var source_mouse_mode() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace c4
