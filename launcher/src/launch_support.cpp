#include "launch_support.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

namespace {
constexpr auto GamePrefix = "game-";
constexpr int MaxProblems = 12;
constexpr int MaxVisitedDirectories = 20000;

qint64 integer(const QJsonObject &object, const char *key) {
    const auto value = object.value(QLatin1String(key));
    return value.isDouble() ? value.toInteger(-1) : -1;
}
} // namespace

QString launcherLogDirectory() {
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (!QDir::isAbsolutePath(state)) state = QDir::homePath() + "/.local/state";
    return QDir::cleanPath(state + "/citroen-c4-robot/logs");
}

QString newGameLogPath(QString &error, int keep) {
    const QString directory = launcherLogDirectory();
    if (!QDir().mkpath(directory)) {
        error = "Cannot create log directory " + directory;
        return {};
    }
    QDir dir(directory);
    QStringList old = dir.entryList({QString::fromLatin1(GamePrefix) + "*.log"}, QDir::Files, QDir::Name);
    while (!old.isEmpty() && old.size() >= keep) dir.remove(old.takeFirst());
    const QString stamp = QDateTime::currentDateTimeUtc().toString("yyyyMMddTHHmmsszzz");
    QString path = directory + "/" + GamePrefix + stamp + ".log";
    for (int suffix = 1; QFileInfo::exists(path); ++suffix)
        path = directory + "/" + GamePrefix + stamp + "-" + QString::number(suffix) + ".log";
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        error = "Cannot create log file " + path + ": " + file.errorString();
        return {};
    }
    return path;
}

void appendLauncherLog(const QString &text, qint64 maxBytes) {
    const QString directory = launcherLogDirectory();
    if (text.isEmpty() || !QDir().mkpath(directory)) return;
    const QString path = directory + "/launcher.log";
    if (QFileInfo(path).size() > maxBytes) {
        QFile::remove(path + ".1");
        QFile::rename(path, path + ".1");
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    file.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + "  " + text + "\n").toUtf8());
}

QStringList launcherLogFiles() {
    QDir dir(launcherLogDirectory());
    QStringList result;
    for (const auto &info : dir.entryInfoList({"*.log", "*.log.1"}, QDir::Files, QDir::Time))
        result << info.absoluteFilePath();
    return result;
}

QString readLogTail(const QString &path, qint64 maxBytes) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const qint64 size = file.size();
    const bool cut = size > maxBytes;
    if (cut) file.seek(size - maxBytes);
    QString text = QString::fromUtf8(file.read(maxBytes));
    if (cut) text.prepend(QString("[… first %1 bytes not shown …]\n").arg(size - maxBytes));
    return text;
}

QStringList splitLaunchArguments(const QString &text, QString &error) {
    error.clear();
    const QStringList arguments = QProcess::splitCommand(text);
    for (const auto &argument : arguments) {
        if (argument == "--game-dir" || argument.startsWith("--game-dir=")) {
            error = "--game-dir";
            return {};
        }
    }
    return arguments;
}

QStringList detectOriginalInstallations(const QStringList &roots, int maxDepth) {
    QStringList found;
    int visited = 0;
    for (const auto &root : roots) {
        QList<QPair<QString, int>> pending{{root, 0}};
        while (!pending.isEmpty() && visited < MaxVisitedDirectories) {
            const auto [path, depth] = pending.takeFirst();
            const QFileInfo info(path);
            if (!info.isDir() || info.isSymLink()) continue;
            ++visited;
            const QDir dir(path);
            if (!dir.entryList({"C4_Robot.exe"}, QDir::Files).isEmpty() && !dir.entryList({"C4.wrs"}, QDir::Files).isEmpty()) {
                const QString canonical = info.canonicalFilePath();
                if (!found.contains(canonical)) found << canonical;
                continue;
            }
            if (depth >= maxDepth) continue;
            for (const auto &child : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks | QDir::Hidden, QDir::Name))
                pending.append({path + "/" + child, depth + 1});
        }
    }
    return found;
}

QStringList defaultDetectionRoots() {
    const QString home = QDir::homePath();
    QString data = qEnvironmentVariable("XDG_DATA_HOME");
    if (!QDir::isAbsolutePath(data)) data = home + "/.local/share";
    return {home + "/.wine/drive_c", home + "/Games", data + "/bottles/bottles",
            home + "/Downloads", home + "/Desktop"};
}

ValidationSummary parseValidationReport(const QByteArray &json) {
    ValidationSummary summary;
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json, &error);
    const auto root = document.object();
    if (error.error != QJsonParseError::NoError || !document.isObject() ||
        root.value("tool").toString() != "validate-assets" || !root.value("passed").isBool())
        return summary;
    summary.parsed = true;
    summary.passed = root.value("passed").toBool();
    summary.gameDir = root.value("game_dir").toString();
    summary.missing = integer(root, "missing");
    const auto manifest = root.value("manifest").toObject();
    summary.manifestFound = manifest.value("found").toBool();
    summary.manifestReason = manifest.value("reason").toString();
    summary.expectedFiles = integer(manifest, "expected_files");
    summary.verifiedFiles = integer(manifest, "verified_files");
    const auto sizeMismatch = manifest.value("size_mismatch").toArray();
    const auto hashMismatch = manifest.value("hash_mismatch").toArray();
    if (manifest.value("size_mismatch").isArray()) summary.sizeMismatches = sizeMismatch.size();
    if (manifest.value("hash_mismatch").isArray()) summary.hashMismatches = hashMismatch.size();
    const auto decode = root.value("decode").toObject();
    const auto totals = decode.value("totals").toObject();
    summary.assets = integer(totals, "assets");
    summary.loaded = integer(totals, "loaded");
    summary.unsupported = integer(totals, "unsupported");
    summary.malformed = integer(totals, "malformed");
    if (summary.malformed < 0) summary.malformed = integer(root, "malformed");
    for (const auto &item : decode.value("items").toArray()) {
        if (summary.problems.size() >= MaxProblems) break;
        const auto object = item.toObject();
        if (object.value("status").toString() == "malformed")
            summary.problems << "malformed: " + object.value("path").toString() + ": " + object.value("error").toString();
    }
    for (const auto &path : manifest.value("missing").toArray()) {
        if (summary.problems.size() >= MaxProblems) break;
        summary.problems << "missing: " + path.toString();
    }
    for (const auto *list : {&sizeMismatch, &hashMismatch}) {
        for (const auto &entry : *list) {
            if (summary.problems.size() >= MaxProblems) break;
            summary.problems << (list == &sizeMismatch ? "size mismatch: " : "hash mismatch: ") +
                                entry.toObject().value("path").toString();
        }
    }
    return summary;
}
