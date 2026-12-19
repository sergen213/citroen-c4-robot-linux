#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// Per-user log directory: $XDG_STATE_HOME/citroen-c4-robot/logs (default ~/.local/state/...).
QString launcherLogDirectory();
// Creates the log directory, removes the oldest game-*.log files so at most keep-1 remain,
// and returns a fresh empty per-launch log path. Empty result: error describes why.
QString newGameLogPath(QString &error, int keep = 20);
// Appends one timestamped line to launcher.log; rotates to launcher.log.1 past maxBytes.
void appendLauncherLog(const QString &text, qint64 maxBytes = 1024 * 1024);
// Log files in the log directory, newest first.
QStringList launcherLogFiles();
// Last maxBytes of a log file as UTF-8 text (prefixed by a truncation note when cut).
QString readLogTail(const QString &path, qint64 maxBytes = 2 * 1024 * 1024);

// Splits the user's extra launch argument string with shell-like quoting.
// Refuses --game-dir (it would bypass validation of the active assets).
QStringList splitLaunchArguments(const QString &text, QString &error);

// Directories under the given roots (bounded depth) that contain the original C4_Robot.exe.
QStringList detectOriginalInstallations(const QStringList &roots, int maxDepth = 5);
// Default places an existing extracted Windows installation is usually found.
QStringList defaultDetectionRoots();

struct ValidationSummary {
    bool parsed = false, passed = false, manifestFound = false;
    qint64 assets = -1, loaded = -1, unsupported = -1, malformed = -1, missing = -1;
    qint64 expectedFiles = -1, verifiedFiles = -1, sizeMismatches = -1, hashMismatches = -1;
    QString gameDir, manifestReason;
    QStringList problems; // first malformed/missing/mismatch entries, "path: reason"
};
// Parses the native `--validate-assets` JSON report. parsed=false when the bytes are not that report.
ValidationSummary parseValidationReport(const QByteArray &json);
