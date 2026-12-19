#pragma once

#include <filesystem>
#include <string_view>

namespace c4 {

// runtime.conf schema generations (standard C++ and POSIX only: the updater links this file too).
// A schema version grows only when fields are added; a field keeps its name, meaning and value range in
// every later schema, so a reader may skip the fields of a newer schema (load_settings keeps them verbatim).
// Releases before 0.1.5 read only schema 1 and refuse everything else. Their settings survive a rollback
// through per-schema snapshots beside runtime.conf: runtime.conf.v<schema>.bak holds the latest settings
// written in that schema while a file of another schema is active.

// $XDG_CONFIG_HOME/citroen-c4-robot/runtime.conf, else $HOME/.config/citroen-c4-robot/runtime.conf.
std::filesystem::path config_path();
// Schema a runtime.conf declares on its first "version" line; 0 when the file is missing or declares none.
int runtime_conf_schema(const std::filesystem::path& path);
std::filesystem::path runtime_conf_snapshot(const std::filesystem::path& path, int schema);
// Before a writer of WRITTEN_SCHEMA replaces PATH: an older-schema file becomes that schema's snapshot.
void snapshot_older_runtime_conf(const std::filesystem::path& path, int written_schema);
// True for releases before 0.1.5 (MAJOR.MINOR.PATCH[-PRERELEASE]); they read only runtime.conf schema 1.
bool legacy_runtime_conf_reader(std::string_view release_version);

struct RuntimeConfSwitch {
    enum class Action { Unchanged, Restored, Reset };
    Action action = Action::Unchanged;
    std::filesystem::path kept; // Snapshot now holding the replaced runtime.conf (Restored, Reset).
    int kept_schema = 0;
    int restored_schema = 0;    // Schema of the snapshot that became runtime.conf (Restored).
};

// Makes PATH loadable by the release about to run.
// Legacy reader: a schema >= 2 file moves to its snapshot and the schema 1 snapshot becomes runtime.conf
// (Restored); without one no runtime.conf remains and that release starts from its defaults (Reset).
// Current reader: a schema 1 file moves to its snapshot when a schema >= 2 snapshot exists, and the newest
// such snapshot becomes runtime.conf (Restored). Anything else stays untouched.
RuntimeConfSwitch select_runtime_conf(const std::filesystem::path& path, bool legacy_reader);

} // namespace c4
