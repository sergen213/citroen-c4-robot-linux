#pragma once

#include "Ghost.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Native offline additions next to the authentic single best-time bhlt.rc4: a local
// leaderboard of every finished race and a bounded library of race/imported ghosts.
// Nothing here is an original feature; the original kept only bhlt.rc4 and ranked online.
namespace c4::game {
class LeaderboardError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
inline constexpr int leaderboard_version = 1;
inline constexpr std::size_t leaderboard_capacity = 10000;
// Ghosts of the newest races are kept, plus the best race's ghost.
inline constexpr std::size_t race_ghost_keep = 20;
inline constexpr std::size_t imported_ghost_capacity = 50;

struct LeaderboardEntry {
    std::uint64_t id{};
    std::int64_t finished_unix{};
    physics::Var time{};
    std::array<physics::Var,9> splits{};
    std::string name;
    int color{};      // c4_texture_rengi 0..9
    int ghost_mode{}; // hedef_ghost_car 0 none, 1 local, 2 web
    std::string ghost; // race-<id>.rc4 inside ghost_library_directory(), empty when not kept
};
struct Leaderboard {
    std::vector<LeaderboardEntry> entries; // ascending id
};

std::filesystem::path leaderboard_path();
std::filesystem::path ghost_library_directory();
std::filesystem::path local_ghost_backup_path();

std::string serialize_leaderboard(const Leaderboard& board);
// Invalid, truncated or checksum-mismatched text throws LeaderboardError.
Leaderboard parse_leaderboard(std::string_view text);
// Absent file is an empty board; a corrupted one throws and is never rewritten.
Leaderboard load_leaderboard();
// Best race: lowest time, earliest id on ties.
const LeaderboardEntry* best_entry(const Leaderboard& board);

// Appends the race, keeps its ghost when it fits the original loader, rotates old race ghosts.
LeaderboardEntry record_finished_race(const GhostTrack& track, int color, int ghost_mode,
                                      std::int64_t finished_unix);

struct LibraryGhost {
    std::filesystem::path path;
    bool imported{};
    bool shipped{};    // historical server #1 ghost copied from the user's own C4.wrs::twhlt.rc4
    bool active{};     // byte-identical to the current bhlt.rc4
    std::string name;
    physics::Var record_ticks{};
    std::size_t record_count{};
    std::optional<LeaderboardEntry> entry;
};
struct GhostLibrary {
    Leaderboard board;                 // empty when absent or corrupted (then reported in errors)
    std::vector<LibraryGhost> ghosts;
    std::optional<GhostTrack> active;  // current bhlt.rc4
    std::vector<std::string> errors;   // unreadable files are reported, never deleted
};
GhostLibrary list_ghost_library();

// Bytes of a ghost file the original bhlt.rc4 loader accepts (copied, never re-encoded).
std::string validated_ghost_bytes(const std::filesystem::path& path);
// Library name of the historical server #1 ghost copy.
inline constexpr std::string_view shipped_server_ghost_file = "shipped-server-1.rc4";
// Decodes the web-format ghost shipped as <asset_root>/C4.wrs::twhlt.rc4 (read-only) and stores
// its lossless bhlt.rc4 conversion in the library. It is an offline copy of the online server's
// best ghost at release time, never a live ranking; nothing is activated.
std::filesystem::path import_shipped_server_ghost(const std::filesystem::path& asset_root);
// Copies a validated ghost file verbatim into the library; returns the library path.
std::filesystem::path import_ghost(const std::filesystem::path& file);
// Writes a validated library/bhlt ghost verbatim (bhlt.rc4 format) to destination.
void export_ghost(const std::filesystem::path& source, const std::filesystem::path& destination);
// Makes source the local ghost raced next: backs up the current bhlt.rc4 to bhlt.rc4.bak,
// then replaces bhlt.rc4 atomically. Callers confirm before replacing an existing ghost.
void activate_ghost(const std::filesystem::path& source);
} // namespace c4::game
