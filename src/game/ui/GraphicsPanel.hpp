#pragma once

#include "GraphicsPanelRows.hpp"
#include "UiResources.hpp"
#include "core/settings.hpp"

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace c4::ui {

// Exclusive fullscreen modes of the window's display (refresh rounded to whole Hz).
struct DisplayMode {
    int width{}, height{}, refresh{};
    bool operator==(const DisplayMode&) const = default;
};
struct DisplayInfo {
    std::vector<DisplayMode> modes;
    int desktop_width{}, desktop_height{};
};
// Renderer/display transaction. confirm_display: apply now, persist only after Keep.
struct GraphicsRequest {
    c4::Settings settings;
    bool confirm_display{};
};

// Native SETTINGS extension of the original menus (reached from the original
// settings and pause screens). Display/graphics rows are a draft committed by
// Apply; audio, controls and interface rows apply and persist immediately.
class GraphicsPanel {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds keep_timeout{15};
    static constexpr unsigned tab_count = 7;
    enum class Tab : unsigned char { Display, Graphics, Effects, Audio, Controls, Interface, Status };

    explicit GraphicsPanel(Resources& resources);
    void configure(const c4::Settings& active,
                   const rendering::quality::GraphicsCapabilities& caps,
                   const rendering::quality::ResolvedGraphics& effective,
                   std::uint32_t supported_rt_effects, std::uint32_t active_rt_effects,
                   std::string_view backend_name,
                   std::string_view capability_reason, std::string_view apply_error,
                   std::optional<bool> observed_vsync, const DisplayInfo& display = {});
    void set_gamepad(bool connected, bool rumble);
    // Original menu master_vol (0..100), shown and edited by the Audio tab.
    void set_master_volume(int volume) noexcept;
    void open();
    void close() noexcept;
    bool is_open() const noexcept { return open_; }
    bool keep_prompt_open() const noexcept { return keep_deadline_.has_value(); }
    bool capturing_key() const noexcept { return capture_ >= 0; }
    Tab tab() const noexcept { return static_cast<Tab>(tab_); }
    // Focus index: tabs, then the current tab's rows (group titles included), then 3 buttons.
    int focus() const noexcept { return focus_; }
    unsigned row_count() const noexcept { return row_count_; }
    unsigned scroll_offset() const noexcept { return scroll_; } // First visible row.
    std::string_view row_label(unsigned row) const noexcept { return row < row_count_ ? std::string_view(rows_[row].label) : std::string_view(); }
    bool row_enabled(unsigned row) const noexcept { return row < row_count_ && rows_[row].enabled; }
    std::string_view row_value(unsigned row) const noexcept { return row < row_count_ ? std::string_view(rows_[row].value) : std::string_view(); }
    // Rows that fit between the column titles and the help line; the list scrolls past it.
    static constexpr unsigned visible_rows = 13;
    // Advances the keep-display countdown; a passed deadline reverts.
    void tick(Clock::time_point now);
    void input(const MenuInput& input);
    void draw(Painter& painter);
    std::optional<GraphicsRequest> take_request();
    std::optional<c4::Settings> take_live_request();
    std::optional<int> take_master_volume() noexcept;
    bool take_display_kept() noexcept;

private:
    enum class Control : unsigned char {
        WindowMode, Resolution, Refresh, Vsync, FrameLimit, FrameInterpolation,
        Profile, Backend, Filtering, Samples, PostAA, Ssao, Shadows, Pbr,
        InternalHdr, Bloom, Exposure, ToneMapping,
        Reflections, RayShadows, GlobalIllumination, Denoising,
        SourceAtq, SourceMtq, SourceStq, SourceCgm, SourceShq, SourceAno, SourceBloom,
        MasterVolume, MusicVolume, EffectsVolume,
        Layout, Bind0, Bind1, Bind2, Bind3, Bind4, Bind5, Bind6, Bind7, ResetKeys,
        Gamepad, Deadzone, Vibration,
        Language, UiPack,
        StatusPage,
        Header, // EFFECTS group title; never focused.
        Extra,  // Area-owned row from GraphicsPanelRows.hpp; Row::extra indexes extras_.
        Count
    };
    using Text = panel_rows::Text;
    struct Row {
        Control control{};
        std::string label;
        std::string value, applied, help;
        bool enabled{true};
        int extra{-1};
    };
    struct Hit { int focus{-1}; int direction{1}; };

    std::string_view t(Text text) const noexcept;
    std::string name(std::string_view english) const;
    void refresh_rows();
    void refresh_status();
    void change(Control control, int direction);
    void activate(int focus, int direction, bool select);
    void apply();
    void revert_display();
    void keep_display();
    void live_changed();
    void capture(std::uint16_t key);
    Hit hit(float x, float y) const noexcept;
    bool focusable(int focus) const noexcept;
    void move_focus(int direction);
    void scroll(int rows) noexcept;
    void follow_focus() noexcept;
    panel_rows::Context row_context(const rendering::quality::ResolvedGraphics& preset) const;
    int focus_count() const noexcept { return static_cast<int>(tab_count + row_count_ + 3); }
    int first_button() const noexcept { return static_cast<int>(tab_count + row_count_); }
    void select_tab(unsigned tab);
    void custom() noexcept;
    void set_profile(rendering::quality::Preset preset);
    std::vector<std::array<int, 2>> resolutions() const;
    std::vector<int> refresh_rates() const;
    std::vector<std::string> wrap(std::string_view value, float width) const;
    void text(Painter& painter, std::string_view value, float x, float y, float alpha = 1,
              bool centered = false) const;
    unsigned status_rows() const noexcept;

    Resources& resources_;
    std::uint32_t font_{}, white_{};
    c4::Settings active_, draft_, keep_previous_;
    rendering::quality::GraphicsCapabilities caps_;
    rendering::quality::ResolvedGraphics effective_;
    assets::SourceProfile launch_source_{};
    assets::SourceProfile launch_effective_{}; // Tiers the loaded world actually uses.
    std::array<bool, 7> launch_explicit_{};    // Per selector, in source_options order.
    std::optional<bool> observed_vsync_;
    std::uint32_t supported_rt_effects_{}, active_rt_effects_{};
    std::string backend_name_, capability_reason_, apply_error_, status_;
    Text notice_{};
    DisplayInfo display_;
    std::optional<GraphicsRequest> request_;
    std::optional<c4::Settings> live_request_;
    std::optional<int> master_request_;
    std::vector<Row> rows_;
    std::vector<panel_rows::Row> extras_;
    std::array<std::size_t, panel_rows::group_count + 1> extra_groups_{}; // extras_ range per group.
    unsigned row_count_{}, tab_{}, status_page_{}, status_pages_{1}, scroll_{};
    int focus_{}, pressed_{-1}, pressed_direction_{1}, capture_{-1}, prompt_focus_{1};
    int master_volume_{100};
    std::vector<std::size_t> status_lines_;
    Clock::time_point now_{Clock::now()};
    std::optional<Clock::time_point> keep_deadline_;
    bool configured_{}, open_{}, pending_{}, awaiting_keep_{}, reverting_{}, kept_{};
    bool gamepad_connected_{}, rumble_{};
};

} // namespace c4::ui
