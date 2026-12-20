#include "runtime_policy.hpp"
#include "core/runtime_conf.hpp"
#include <QBuffer>
#include <QHash>
#include <QSet>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <archive.h>
#include <archive_entry.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <algorithm>
#include <array>
#include <csignal>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 MaxPackage = 512 * MiB;
constexpr qint64 MaxFile = 128 * MiB;
constexpr qint64 MaxTotal = 1024 * MiB;
constexpr qint64 MaxEnhancedPackage = 1024 * MiB;
const QString PackageName = QStringLiteral("native-linux-x86_64.tar.gz");
const QString EnhancedAsset = QStringLiteral("enhanced-packs-linux.tar");
volatile std::sig_atomic_t cancelled = 0;
void onSignal(int) { cancelled = 1; }
void require(bool ok, const QString &message) {
    if (!ok) throw std::runtime_error(message.toStdString());
}
void checkCancel() { require(!cancelled, QStringLiteral("Update cancelled; active version unchanged unless activation already completed")); }
QByteArray localBytes(const QString &path, qint64 limit) {
    QFile f(path);
    require(f.open(QIODevice::ReadOnly), "Cannot read " + path);
    require(f.size() >= 0 && f.size() <= limit, "File exceeds size limit: " + path);
    const auto result = f.readAll();
    require(result.size() == f.size() && f.error() == QFileDevice::NoError, "Read failed: " + path);
    return result;
}
QJsonObject object(const QByteArray &bytes) {
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(bytes, &error);
    require(error.error == QJsonParseError::NoError && doc.isObject(), "Invalid JSON object");
    return doc.object();
}
QString string(const QJsonObject &obj, const char *key) {
    require(obj.value(key).isString(), QString("Missing string: ") + key);
    return obj.value(key).toString();
}
qint64 number(const QJsonObject &obj, const char *key, qint64 cap) {
    const auto value = obj.value(key);
    const auto integer = value.toInteger(-1);
    require(value.isDouble() && integer >= 0 && integer <= cap && value.toDouble() == static_cast<double>(integer), QString("Invalid size/integer: ") + key);
    return integer;
}
bool validVersion(const QString &version) {
    static const QRegularExpression re(QStringLiteral("^(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})(?:-([0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*))?$"));
    const auto match = re.match(version);
    if (version.size() > 128 || !match.hasMatch()) return false;
    for (const auto &part : match.captured(4).split('.')) {
        bool numeric = false;
        part.toULongLong(&numeric);
        if (numeric && part.size() > 1 && part.startsWith('0')) return false;
        if (!part.isEmpty() && std::all_of(part.begin(), part.end(), [](QChar ch) { return ch.isDigit(); }) && !numeric) return false;
    }
    return true;
}
int compareVersion(const QString &a, const QString &b) {
    const auto ap = a.split('-');
    const auto bp = b.split('-');
    const auto an = ap[0].split('.');
    const auto bn = bp[0].split('.');
    for (int i = 0; i < 3; ++i) {
        const auto x = an[i].toULongLong(), y = bn[i].toULongLong();
        if (x != y) return x < y ? -1 : 1;
    }
    const auto ai = a.indexOf('-'), bi = b.indexOf('-');
    if (ai < 0 || bi < 0) return ai == bi ? 0 : ai < 0 ? 1 : -1;
    const auto ax = a.mid(ai + 1).split('.'), bx = b.mid(bi + 1).split('.');
    for (qsizetype i = 0; i < std::min(ax.size(), bx.size()); ++i) {
        if (ax[i] == bx[i]) continue;
        bool xn = false, yn = false;
        const auto x = ax[i].toULongLong(&xn), y = bx[i].toULongLong(&yn);
        if (xn && yn) return x < y ? -1 : 1;
        if (xn != yn) return xn ? -1 : 1;
        return ax[i] < bx[i] ? -1 : 1;
    }
    return ax.size() == bx.size() ? 0 : ax.size() < bx.size() ? -1 : 1;
}
QString fileDigest(const QString &path, qint64 expected) {
    checkCancel();
    QFile f(path);
    require(f.open(QIODevice::ReadOnly) && f.size() == expected, "File missing or size mismatch: " + path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    std::array<char, 65536> buffer{};
    while (!f.atEnd()) {
        checkCancel();
        const auto count = f.read(buffer.data(), static_cast<qint64>(buffer.size()));
        require(count > 0, "Hash read failed: " + path);
        hash.addData(QByteArrayView(buffer.data(), count));
    }
    return QString::fromLatin1(hash.result().toHex());
}
void verifySignature(const QByteArray &bytes, const QByteArray &signature, const QString &publicKey) {
    require(signature.size() == 64, "Invalid Ed25519 signature length");
    const auto pem = localBytes(publicKey, 16384);
    std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    require(bio != nullptr, "Cannot load trusted key");
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr), EVP_PKEY_free);
    require(key && EVP_PKEY_is_a(key.get(), "ED25519"), "Trusted key must be an Ed25519 public PEM");
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    require(ctx && EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) == 1 && EVP_DigestVerify(ctx.get(), reinterpret_cast<const unsigned char *>(signature.data()), static_cast<size_t>(signature.size()), reinterpret_cast<const unsigned char *>(bytes.data()), static_cast<size_t>(bytes.size())) == 1, "Release manifest signature verification failed");
}
bool safePath(const QString &path) {
    if (path.isEmpty() || path.size() > 512 || path.startsWith('/') || path.contains('\\') || path.contains(':') || path.contains(QChar::Null)) return false;
    for (const auto &part : path.split('/')) {
        if (part.isEmpty() || part == "." || part == ".." || part.startsWith('.')) return false;
        for (auto ch : part) if (ch.unicode() < 32 || ch.unicode() == 127) return false;
    }
    return true;
}
const QSet<QString> &authoredShaders() {
    static const QSet<QString> paths{
        "share/citroen-c4-robot/shaders/vulkan/raster.vert.spv",
        "share/citroen-c4-robot/shaders/vulkan/fullscreen.vert.spv",
        "share/citroen-c4-robot/shaders/vulkan/raster.frag.spv",
        "share/citroen-c4-robot/shaders/vulkan/compose.frag.spv",
        "share/citroen-c4-robot/shaders/vulkan/rt.comp.spv",
        "share/citroen-c4-robot/shaders/vulkan/temporal.comp.spv"};
    return paths;
}
// Further SPIR-V files and Markdown docs are accepted by a strict single-component name, so a release that
// adds one still installs with this updater. Names: ASCII letters, digits, '_' and '-', dot-separated,
// starting with a letter or digit (no hidden files, no traversal, no subdirectories, no other extensions).
bool patternFile(const QString &path) {
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:share/citroen-c4-robot/shaders/vulkan/[A-Za-z0-9][A-Za-z0-9_-]{0,63}(?:\\.[A-Za-z0-9_-]{1,32}){0,3}\\.spv"
        "|share/doc/citroen-c4-robot/(?:docs/)?[A-Za-z0-9][A-Za-z0-9_-]{0,63}(?:\\.[A-Za-z0-9_-]{1,32}){0,3}\\.md)$"));
    return pattern.match(path).hasMatch();
}
bool payloadPath(const QString &path) {
    if (!safePath(path)) return false;
    if (path == "bin/citroen-c4-robot" || path == "bin/c4-launcher" || path == "bin/c4-updater") return true;
    static const QSet<QString> projectFiles{"share/citroen-c4-robot/tools/import_assets.py",
                      "share/citroen-c4-robot/tools/original-assets.json"};
    return projectFiles.contains(path) || authoredShaders().contains(path) || patternFile(path) ||
           c4_update::authorizedRuntimePath(path);
}
// AI-restored Enhanced packs live outside versions/ (enhanced/<V>/{ui,world}); see the signed `enhanced` section.
bool enhancedPath(const QString &path) {
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:ui|world)/(?:manifest\\.json|[A-Za-z0-9][A-Za-z0-9._-]{0,200}\\.png)$"));
    return safePath(path) && pattern.match(path).hasMatch();
}
bool validSha(const QString &value) {
    static const QRegularExpression sha(QStringLiteral("^[0-9a-f]{64}$"));
    return sha.match(value).hasMatch();
}
bool executablePath(const QString &path) {
    return path == "bin/citroen-c4-robot" || path == "bin/c4-launcher" ||
           path == "bin/c4-updater" || path == "tools/innoextract" ||
           path == "runtime/bin/python3";
}
struct FileRecord { QString path, sha; qint64 size; };
struct Enhanced { QString sha; qint64 size; QList<FileRecord> files; };
struct Manifest {
    QString version, sha;
    qint64 size = 0;
    QList<FileRecord> files;
    QByteArray bytes, signature;
    std::optional<Enhanced> enhanced; // Ignored by 0.1.5 updaters, which read only the core keys.
};
Enhanced enhancedSection(const QJsonValue &value) {
    require(value.isObject(), "Invalid enhanced pack section");
    const auto section = value.toObject();
    require(section.value("package").isObject() && section.value("files").isArray(), "Invalid enhanced pack section");
    const auto package = section.value("package").toObject();
    require(string(package, "name") == EnhancedAsset, "Unexpected enhanced pack name");
    Enhanced e{string(package, "sha256"), number(package, "size", MaxEnhancedPackage), {}};
    require(e.size > 0 && validSha(e.sha), "Invalid enhanced pack size/hash");
    const auto list = section.value("files").toArray();
    require(!list.isEmpty() && list.size() <= 10000, "Invalid enhanced pack inventory count");
    QSet<QString> seen;
    qint64 total = 0;
    for (const auto &item : list) {
        require(item.isObject(), "Invalid enhanced pack inventory entry");
        const auto entry = item.toObject();
        FileRecord record{string(entry, "path"), string(entry, "sha256"), number(entry, "size", MaxFile)};
        require(enhancedPath(record.path) && validSha(record.sha) && !seen.contains(record.path), "Unsafe/duplicate enhanced pack path or hash");
        seen.insert(record.path);
        total += record.size;
        require(total <= e.size, "Enhanced pack inventory exceeds its package size");
        e.files.append(std::move(record));
    }
    for (const QString kind : {"ui", "world"}) {
        const bool listed = std::any_of(seen.begin(), seen.end(), [&](const QString &path) { return path.startsWith(kind + '/'); });
        require(!listed || seen.contains(kind + "/manifest.json"), "Enhanced pack kind lacks its manifest.json: " + kind);
    }
    return e;
}
Manifest manifest(const QByteArray &bytes, const QByteArray &signature, const QString &key) {
    verifySignature(bytes, signature, key); // Never parse unverified release metadata.
    auto data = object(bytes);
    require(number(data, "schema_version", 1) == 1 && string(data, "os") == "linux" && string(data, "arch") == "x86_64", "Incompatible manifest schema/platform");
    Manifest m;
    m.version = string(data, "version");
    require(validVersion(m.version), "Invalid release version");
    require(data.value("package").isObject(), "Missing package");
    const auto package = data.value("package").toObject();
    require(string(package, "name") == PackageName, "Unexpected package name");
    m.size = number(package, "size", MaxPackage);
    m.sha = string(package, "sha256");
    require(m.size > 0 && validSha(m.sha), "Invalid package size/hash");
    require(data.value("files").isArray(), "Missing file inventory");
    const auto list = data.value("files").toArray();
    require(!list.isEmpty() && list.size() <= 10000, "Invalid file inventory count");
    QSet<QString> seen;
    qint64 total = 0;
    for (const auto &value : list) {
        require(value.isObject(), "Invalid inventory entry");
        const auto entry = value.toObject();
        FileRecord item{string(entry, "path"), string(entry, "sha256"), number(entry, "size", MaxFile)};
        require(payloadPath(item.path) && validSha(item.sha) && !seen.contains(item.path), "Unsafe/duplicate inventory path or hash");
        // Reject a file that is another listed file's parent, in either order.
        for (const auto &prior : seen) require(!item.path.startsWith(prior + '/') && !prior.startsWith(item.path + '/'), "Conflicting file inventory paths");
        seen.insert(item.path);
        total += item.size;
        require(total <= MaxTotal, "Decompressed size exceeds limit");
        m.files.append(std::move(item));
    }
    for (const auto &name : {"bin/citroen-c4-robot", "bin/c4-launcher", "bin/c4-updater"}) require(seen.contains(name), "Release missing native target");
    qsizetype shaderCount = 0;
    for (const auto &shader : authoredShaders()) shaderCount += seen.contains(shader) ? 1 : 0;
    require(shaderCount == 0 || shaderCount == authoredShaders().size(), "Authored Vulkan shader payload must be complete or absent");
    if (data.contains("enhanced")) m.enhanced = enhancedSection(data.value("enhanced"));
    m.bytes = bytes;
    m.signature = signature;
    return m;
}
struct Config { QString repository, key, root, channel; };
Config config(const QString &path) {
    const auto data = object(localBytes(path, 65536));
    Config c{string(data, "repository"), string(data, "trusted_key"), string(data, "install_root"), string(data, "channel")};
    static const QRegularExpression repository(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,99}/[A-Za-z0-9][A-Za-z0-9_.-]{0,99}$"));
    require(repository.match(c.repository).hasMatch(), "Configure repository as owner/repo; no repository is assumed");
    require(QDir::isAbsolutePath(c.key) && QFileInfo(c.key).isFile(), "Configure trusted_key as an existing absolute pinned Ed25519 public PEM path");
    require(c.channel == "stable" || c.channel == "experimental", "Channel must be stable or experimental");
    require(QDir::isAbsolutePath(c.root) && c.root != "/" && QDir::cleanPath(c.root) == c.root, "install_root must be an absolute clean private managed directory, not /");
    const auto canonicalKey = QFileInfo(c.key).canonicalFilePath();
    const auto insideRoot = [&](const QString &candidate) {
        const auto clean = QDir::cleanPath(candidate);
        return clean == c.root || clean.startsWith(c.root + '/');
    };
    require(!canonicalKey.isEmpty() && !insideRoot(c.key) && !insideRoot(canonicalKey),
            "The independently pinned trust key must reside outside the managed installation tree");
    require(!insideRoot(QFileInfo(path).absoluteFilePath()) && !insideRoot(QFileInfo(path).canonicalFilePath()),
            "Updater configuration must reside outside the managed installation tree");
    c.key = canonicalKey;
    return c;
}
void noSymlinks(const QString &path) {
    QString current;
    for (const auto &part : path.split('/', Qt::SkipEmptyParts)) {
        current += '/' + part;
        struct stat st{};
        if (::lstat(QFile::encodeName(current).constData(), &st) == 0) require(S_ISDIR(st.st_mode), "Install path component is not a real directory: " + current);
        else require(errno == ENOENT, "Cannot inspect install path: " + current);
    }
}
void privateRoot(const QString &root) {
    noSymlinks(root);
    QString ancestor;
    for (const auto &part : root.split('/', Qt::SkipEmptyParts)) {
        ancestor += '/' + part;
        struct stat parent{};
        if (::lstat(QFile::encodeName(ancestor).constData(), &parent) == 0) {
            require(parent.st_uid == 0 || parent.st_uid == ::geteuid(), "Install ancestor is owned by another user");
            require((parent.st_mode & 0022) == 0 || (parent.st_uid == 0 && (parent.st_mode & S_ISVTX)),
                    "Install ancestor is writable by other users without root-owned sticky protection");
        }
    }
    if (!QFileInfo::exists(root)) {
        require(QDir().mkpath(root), "Cannot create install root");
        require(::chmod(QFile::encodeName(root).constData(), 0700) == 0, "Cannot secure install root");
    }
    struct stat st{};
    require(::lstat(QFile::encodeName(root).constData(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == ::geteuid() && (st.st_mode & 0077) == 0, "install_root must be owned by this user with permissions 0700");
    const auto versions = root + "/versions";
    noSymlinks(versions);
    require(QDir().mkpath(versions), "Cannot create versions directory");
}
bool trustedUrl(const QUrl &url) {
    static const QSet<QString> hosts{"api.github.com", "github.com", "objects.githubusercontent.com", "release-assets.githubusercontent.com"};
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty() &&
           (url.port() == -1 || url.port() == 443) && hosts.contains(url.host());
}
void stderrEvent(const QJsonObject &event) {
    const auto bytes = QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stderr);
    std::fflush(stderr);
}
void updateStage(const char *stage) {
    stderrEvent({{"event", "update_stage"}, {"stage", QString::fromLatin1(stage)}});
}
struct PackageProgress {
    qint64 total, received = 0, reported = 0;
    QElapsedTimer elapsed;
    explicit PackageProgress(qint64 size) : total(size) {
        elapsed.start();
        report();
    }
    void report() {
        stderrEvent({{"event", "download_progress"}, {"received_bytes", received}, {"total_bytes", total}});
        reported = received;
        elapsed.restart();
    }
    void wrote(qint64 count) {
        require(count > 0 && count <= total - received, "Package transfer exceeds signed size");
        received += count;
        if (received < total && (received - reported >= MiB || elapsed.elapsed() >= 100)) report();
    }
    void finish() {
        require(received == total, "Package transfer size mismatch");
        report();
    }
};
void download(QNetworkAccessManager &manager, QUrl url, QIODevice &output, qint64 cap, PackageProgress *progress = nullptr) {
    for (int redirects = 0; redirects <= 5; ++redirects) {
        checkCancel();
        require(trustedUrl(url), "Only HTTPS GitHub release endpoints are permitted");
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "CitroenC4Robot-Native-Updater");
        request.setRawHeader("Accept", url.host() == "api.github.com" ? "application/vnd.github+json" : "application/octet-stream");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        auto ssl = QSslConfiguration::defaultConfiguration();
        ssl.setProtocol(QSsl::TlsV1_2OrLater);
        request.setSslConfiguration(ssl);
        std::unique_ptr<QNetworkReply> reply(manager.get(request));
        reply->setReadBufferSize(65536);
        QEventLoop loop;
        // A transfer fails when no byte arrives for StallMs, or when it outlasts a deadline generous enough for
        // CAP bytes at 32 KiB/s, so slow but steady links still complete large packages.
        constexpr int StallMs = 120000;
        const qint64 deadlineMs = 600000 + cap / 32;
        QTimer timer, cancelTimer;
        QElapsedTimer elapsed;
        timer.setSingleShot(true);
        elapsed.start();
        QString failure;
        qint64 received = 0;
        auto drain = [&] {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status != 200) { reply->readAll(); return; }
            while (reply->bytesAvailable() > 0 && failure.isEmpty()) {
                const auto bytes = reply->read(65536);
                if (bytes.isEmpty()) failure = "Download read failed";
                else if (bytes.size() > cap - received) failure = "Download exceeds declared/allowed size";
                else if (output.write(bytes) != bytes.size()) failure = "Download storage write failed";
                else {
                    received += bytes.size();
                    if (progress) progress->wrote(bytes.size());
                    timer.start(StallMs);
                }
                if (!failure.isEmpty()) reply->abort();
            }
        };
        QObject::connect(reply.get(), &QNetworkReply::readyRead, &loop, drain);
        QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(&timer, &QTimer::timeout, &loop, [&] { failure = "Download stalled: no data for 120 s"; reply->abort(); });
        QObject::connect(&cancelTimer, &QTimer::timeout, &loop, [&] {
            if (cancelled) { failure = "Download cancelled"; reply->abort(); }
            else if (elapsed.elapsed() > deadlineMs) { failure = "Download exceeded its time limit"; reply->abort(); }
        });
        timer.start(StallMs);
        cancelTimer.start(100);
        loop.exec();
        drain();
        require(failure.isEmpty(), failure);
        require(reply->error() == QNetworkReply::NoError, "HTTPS download failed: " + reply->errorString());
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300 && status < 400) {
            url = url.resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl());
            continue;
        }
        require(status == 200, "HTTPS endpoint did not return 200");
        return;
    }
    require(false, "Too many HTTPS redirects");
}
QByteArray fetch(QNetworkAccessManager &manager, const QUrl &url, qint64 cap) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    require(buffer.open(QIODevice::WriteOnly), "Cannot open download buffer");
    download(manager, url, buffer, cap);
    return bytes;
}
// Where a release's assets come from: a local signed fixture directory, or GitHub URLs.
struct Release { Manifest metadata; QString notes, url; QUrl package, enhanced; QString local, enhancedLocal; };
QString offlineDirectory(const QString &offline) {
    require(QDir::isAbsolutePath(offline) && QFileInfo(offline).isDir(), "--release-dir must be an absolute local directory");
    return offline;
}
QJsonArray releaseListing(QNetworkAccessManager &manager, const Config &c) {
    // ponytail: inspect the newest 100 GitHub releases; paginate if this project's release cadence outgrows that window.
    const auto bytes = fetch(manager, QUrl("https://api.github.com/repos/" + c.repository + "/releases?per_page=100"), 8 * MiB);
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(bytes, &error);
    require(error.error == QJsonParseError::NoError && doc.isArray(), "Invalid GitHub release response");
    return doc.array();
}
QUrl assetUrl(const QJsonObject &asset, const Config &c) {
    const QUrl url(asset.value("browser_download_url").toString());
    require(trustedUrl(url) && url.host() == "github.com" && url.path().startsWith('/' + c.repository + "/releases/download/"), "Invalid GitHub asset URL");
    return url;
}
// The pack asset of the already-installed version (tag v<V>); never looks for a newer release.
QUrl enhancedAssetFor(QNetworkAccessManager &manager, const Config &c, const QString &version) {
    QUrl found;
    for (const auto &value : releaseListing(manager, c)) {
        const auto release = value.toObject();
        if (!release.value("draft").isBool() || release.value("draft").toBool() || release.value("tag_name").toString() != 'v' + version) continue;
        for (const auto &assetValue : release.value("assets").toArray()) {
            const auto asset = assetValue.toObject();
            if (asset.value("name").toString() != EnhancedAsset) continue;
            require(found.isEmpty(), "Duplicate enhanced pack release assets");
            found = assetUrl(asset, c);
        }
    }
    require(!found.isEmpty(), "Release v" + version + " has no " + EnhancedAsset + " asset");
    return found;
}
Release findRelease(QNetworkAccessManager &manager, const Config &c, const QString &offline) {
    if (!offline.isEmpty()) {
        offlineDirectory(offline);
        auto m = manifest(localBytes(offline + "/manifest.json", 4 * MiB), localBytes(offline + "/manifest.sig", 64), c.key);
        require(c.channel == "experimental" || !m.version.contains('-'), "Prerelease is incompatible with stable channel");
        return {std::move(m), "Offline signed release", "", {}, {}, offline + '/' + PackageName, offline + '/' + EnhancedAsset};
    }
    QString best;
    QJsonObject selected;
    QHash<QString, QUrl> chosenAssets;
    for (const auto &value : releaseListing(manager, c)) {
        const auto release = value.toObject();
        if (!release.value("draft").isBool() || release.value("draft").toBool() || !release.value("prerelease").isBool()) continue;
        QString version = release.value("tag_name").toString();
        if (version.startsWith('v')) version.remove(0, 1);
        if (!validVersion(version) || (c.channel == "stable" && (release.value("prerelease").toBool() || version.contains('-')))) continue;
        QHash<QString, QUrl> assets;
        for (const auto &assetValue : release.value("assets").toArray()) {
            const auto asset = assetValue.toObject();
            const auto name = asset.value("name").toString();
            if (name == "manifest.json" || name == "manifest.sig" || name == PackageName || name == EnhancedAsset) {
                require(!assets.contains(name), "Duplicate release asset names");
                assets.insert(name, assetUrl(asset, c));
            }
        }
        if (!assets.contains("manifest.json") || !assets.contains("manifest.sig") || !assets.contains(PackageName) ||
            (!best.isEmpty() && compareVersion(version, best) <= 0)) continue;
        best = version;
        selected = release;
        chosenAssets = assets;
    }
    require(!best.isEmpty(), "No compatible signed native Linux x86_64 release found");
    auto m = manifest(fetch(manager, chosenAssets.value("manifest.json"), 4 * MiB), fetch(manager, chosenAssets.value("manifest.sig"), 64), c.key);
    require(m.version == best, "Signed version differs from GitHub tag");
    return {std::move(m), selected.value("body").toString(), selected.value("html_url").toString(),
            chosenAssets.value(PackageName), chosenAssets.value(EnhancedAsset), {}, {}};
}
QString activeVersion(const QString &root, const QString &link = "current") {
    const auto path = root + '/' + link;
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) { require(errno == ENOENT, "Cannot inspect version link"); return {}; }
    require(S_ISLNK(st.st_mode), "Version activation path is not a symlink");
    std::array<char, 512> bytes{};
    const auto count = ::readlink(QFile::encodeName(path).constData(), bytes.data(), bytes.size());
    require(count > 0 && static_cast<size_t>(count) < bytes.size(), "Invalid version activation link");
    const auto target = QString::fromUtf8(bytes.data(), static_cast<qsizetype>(count));
    require(target.startsWith("versions/") && validVersion(target.mid(9)), "Unsafe version activation link");
    return target.mid(9);
}
Manifest installed(const Config &c, const QString &version, bool verifyFiles) {
    const auto directory = c.root + "/versions/" + version;
    noSymlinks(directory);
    auto m = manifest(localBytes(directory + "/.c4-manifest.json", 4 * MiB), localBytes(directory + "/.c4-manifest.sig", 64), c.key);
    require(m.version == version, "Installed signed manifest version mismatch");
    if (verifyFiles) {
        QSet<QString> expected{".c4-manifest.json", ".c4-manifest.sig"};
        QSet<QString> directories;
        for (const auto &file : m.files) {
            expected.insert(file.path);
            QString parent = file.path;
            while (parent.contains('/')) {
                parent.truncate(parent.lastIndexOf('/'));
                directories.insert(parent);
            }
            const auto path = directory + '/' + file.path;
            noSymlinks(QFileInfo(path).absolutePath());
            struct stat st{};
            require(::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISREG(st.st_mode) &&
                    st.st_nlink == 1 && (st.st_mode & 07777) == (executablePath(file.path) ? 0755 : 0644) &&
                    fileDigest(path, file.size) == file.sha, "Installed file integrity/mode failure: " + file.path);
        }
        const std::filesystem::path base(directory.toStdString());
        for (const auto &entry : std::filesystem::recursive_directory_iterator(base)) {
            checkCancel();
            const auto relative = QString::fromStdString(entry.path().lexically_relative(base).generic_string());
            struct stat st{};
            const auto full = QString::fromStdString(entry.path().string());
            require(::lstat(QFile::encodeName(full).constData(), &st) == 0, "Cannot inspect installed inventory");
            if (S_ISDIR(st.st_mode)) require(directories.contains(relative), "Unlisted installed directory");
            else require(S_ISREG(st.st_mode) && st.st_nlink == 1 && expected.contains(relative), "Unlisted/link/special installed entry");
        }
    }
    return m;
}
void durableFile(QFile &f) {
    require(f.flush() && ::fsync(f.handle()) == 0, "Cannot flush update file");
}
void writeFile(const QString &path, const QByteArray &bytes) {
    QFile f(path);
    require(f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(bytes) == bytes.size(), "Cannot write staged metadata");
    durableFile(f);
}
void syncDirectory(const QString &directory) {
    const int fd = ::open(QFile::encodeName(directory).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    require(fd >= 0, "Cannot open directory for durability");
    const int result = ::fsync(fd);
    ::close(fd);
    require(result == 0, "Cannot sync installation directory");
}
// Extracts exactly FILES (regular entries only, each listed once with its signed size and hash).
// The core package is gzip-compressed; the Enhanced pack asset is a plain tar (no filter accepted).
void extractFiles(const QString &package, const QString &destination, const QList<FileRecord> &files, bool gzip, bool (*allowed)(const QString &)) {
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    require(reader != nullptr, "Cannot allocate archive reader");
    if (gzip) archive_read_support_filter_gzip(reader.get());
    archive_read_support_format_tar(reader.get());
    require(archive_read_open_filename(reader.get(), QFile::encodeName(package).constData(), 65536) == ARCHIVE_OK, "Cannot open tar package");
    QHash<QString, const FileRecord *> expected;
    for (const auto &file : files) expected.insert(file.path, &file);
    QSet<QString> seen;
    archive_entry *entry = nullptr;
    int status = 0;
    std::array<char, 65536> bytes{};
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        checkCancel();
        const auto raw = archive_entry_pathname(entry);
        require(raw != nullptr, "Archive path missing");
        const auto path = QString::fromUtf8(raw);
        require(path.toUtf8() == QByteArray(raw) && allowed(path) && expected.contains(path) && !seen.contains(path), "Unsafe, duplicate or unlisted archive entry");
        require(archive_entry_filetype(entry) == AE_IFREG && archive_entry_symlink(entry) == nullptr && archive_entry_hardlink(entry) == nullptr && archive_entry_sparse_count(entry) == 0, "Archive links/sparse/special entries are forbidden");
        const auto &record = *expected.value(path);
        require(archive_entry_size(entry) == record.size, "Archive entry size mismatch");
        const auto full = destination + '/' + path;
        require(QDir().mkpath(QFileInfo(full).absolutePath()), "Cannot create staged directory");
        QFile f(full);
        require(f.open(QIODevice::WriteOnly | QIODevice::NewOnly), "Cannot create staged file");
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 size = 0;
        la_ssize_t count = 0;
        while ((count = archive_read_data(reader.get(), bytes.data(), bytes.size())) > 0) {
            checkCancel();
            size += count;
            require(size <= record.size && f.write(bytes.data(), count) == count, "Archive decompression/write exceeds declared size");
            hash.addData(QByteArrayView(bytes.data(), count));
        }
        require(count == 0 && size == record.size && QString::fromLatin1(hash.result().toHex()) == record.sha, "Extracted file hash/size mismatch");
        require(::fchmod(f.handle(), executablePath(path) ? 0755 : 0644) == 0, "Cannot set staged file permissions");
        durableFile(f);
        seen.insert(path);
    }
    require(status == ARCHIVE_EOF && seen.size() == expected.size(), "Malformed or incomplete archive");
    require(archive_read_close(reader.get()) == ARCHIVE_OK, "Archive close failed");
}
// Persist nested directories before the top-level rename.
void syncTree(const QString &destination) {
    for (const auto &entry : std::filesystem::recursive_directory_iterator(destination.toStdString())) if (entry.is_directory()) syncDirectory(QString::fromStdString(entry.path().string()));
    syncDirectory(destination);
}
void extract(const QString &package, const QString &destination, const Manifest &m) {
    extractFiles(package, destination, m.files, true, payloadPath);
    writeFile(destination + "/.c4-manifest.json", m.bytes);
    writeFile(destination + "/.c4-manifest.sig", m.signature);
    syncTree(destination);
}
// Copies a local release asset or downloads it into DESTINATION, reporting progress against the signed size.
void transfer(QNetworkAccessManager &manager, const QString &local, const QUrl &url, const QString &destination, qint64 size) {
    PackageProgress progress(size);
    QFile output(destination);
    require(output.open(QIODevice::WriteOnly | QIODevice::NewOnly), "Cannot create download staging file");
    if (!local.isEmpty()) {
        QFile input(local);
        require(input.open(QIODevice::ReadOnly) && input.size() == size, "Cannot copy local release asset or size mismatch: " + local);
        std::array<char, 65536> buffer{};
        qint64 total = 0;
        while (!input.atEnd()) {
            checkCancel();
            const auto count = input.read(buffer.data(), static_cast<qint64>(buffer.size()));
            total += count;
            require(count > 0 && total <= size && output.write(buffer.data(), count) == count, "Local release asset read/write failed");
            progress.wrote(count);
        }
    } else {
        download(manager, url, output, size, &progress);
    }
    durableFile(output);
    progress.finish();
}
// enhanced/<V> must hold exactly the signed files (0644, any link count) under exactly their parent directories.
void verifyPackTree(const QString &directory, const Enhanced &e) {
    noSymlinks(directory);
    struct stat st{};
    require(::lstat(QFile::encodeName(directory).constData(), &st) == 0 && S_ISDIR(st.st_mode), "Enhanced pack directory missing");
    QHash<QString, const FileRecord *> expected;
    QSet<QString> directories;
    for (const auto &file : e.files) {
        expected.insert(file.path, &file);
        directories.insert(file.path.section('/', 0, 0));
    }
    const std::filesystem::path base(directory.toStdString());
    for (const auto &entry : std::filesystem::recursive_directory_iterator(base)) {
        checkCancel();
        const auto relative = QString::fromStdString(entry.path().lexically_relative(base).generic_string());
        struct stat item{};
        require(::lstat(QFile::encodeName(QString::fromStdString(entry.path().string())).constData(), &item) == 0, "Cannot inspect enhanced pack");
        if (S_ISDIR(item.st_mode)) require(directories.contains(relative), "Unlisted enhanced pack directory: " + relative);
        else require(S_ISREG(item.st_mode) && expected.contains(relative), "Unlisted/special enhanced pack entry: " + relative);
    }
    for (const auto &file : e.files) {
        const auto path = directory + '/' + file.path;
        struct stat item{};
        require(::lstat(QFile::encodeName(path).constData(), &item) == 0 && S_ISREG(item.st_mode) && (item.st_mode & 07777) == 0644 &&
                item.st_size == file.size && fileDigest(path, file.size) == file.sha, "Enhanced pack file integrity failure: " + file.path);
    }
}
bool packTreeValid(const QString &directory, const Enhanced &e) {
    try {
        verifyPackTree(directory, e);
        return true;
    } catch (const std::exception &) {
        if (cancelled) throw;
        return false;
    }
}
// Hard-links every signed file found (by size, then sha256) in another version's pack into TREE.
// Returns false, linking nothing, unless all files are available, so unchanged packs need no download.
// Unreadable or odd candidates are skipped: reuse is only an optimisation over the verified download.
bool linkPack(const QString &parent, const QString &version, const Enhanced &e, const QString &tree) {
    QMultiHash<qint64, QString> candidates;
    std::error_code error;
    const auto entries = [&error](const QString &directory) {
        std::vector<std::filesystem::path> paths;
        std::filesystem::directory_iterator it(directory.toStdString(), error), end;
        for (; !error && it != end; it.increment(error)) paths.push_back(it->path());
        if (error) paths.clear();
        error.clear();
        return paths;
    };
    for (const auto &other : entries(parent)) {
        const auto name = QString::fromStdString(other.filename().string());
        if (name == version || !validVersion(name)) continue;
        for (const QString kind : {"ui", "world"}) {
            const auto kindDir = parent + '/' + name + '/' + kind;
            struct stat st{};
            if (::lstat(QFile::encodeName(parent + '/' + name).constData(), &st) != 0 || !S_ISDIR(st.st_mode) ||
                ::lstat(QFile::encodeName(kindDir).constData(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
            for (const auto &file : entries(kindDir)) {
                const auto path = QString::fromStdString(file.string());
                if (::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() &&
                    (st.st_mode & 07777) == 0644) candidates.insert(st.st_size, path);
            }
        }
    }
    QHash<QString, QString> digests;
    QList<std::pair<QString, QString>> plan;
    for (const auto &file : e.files) {
        QString source;
        for (const auto &path : candidates.values(file.size)) {
            if (!digests.contains(path)) {
                try {
                    digests.insert(path, fileDigest(path, file.size));
                } catch (const std::exception &) {
                    if (cancelled) throw;
                    digests.insert(path, {});
                }
            }
            if (digests.value(path) == file.sha) { source = path; break; }
        }
        if (source.isEmpty()) return false;
        plan.append({source, tree + '/' + file.path});
    }
    for (const auto &[source, target] : plan) {
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) ||
            ::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) != 0) {
            // E.g. another filesystem: start the staging tree over for the verified extraction.
            require(QDir(tree).removeRecursively() && QDir().mkdir(tree), "Cannot reset enhanced staging directory");
            return false;
        }
    }
    return true;
}
struct PackSource { QString local; std::function<QUrl()> remote; };
// Makes <root>/enhanced/<V> match the signed `enhanced` section of M. Returns none|verified|installed.
QString ensureEnhanced(QNetworkAccessManager &manager, const Config &c, const Manifest &m, const PackSource &source) {
    if (!m.enhanced) return "none";
    const auto &e = *m.enhanced;
    const auto parent = c.root + "/enhanced";
    noSymlinks(parent);
    require(QDir().mkpath(parent), "Cannot create enhanced pack directory");
    const auto final = parent + '/' + m.version;
    const bool present = QFileInfo::exists(final) || QFileInfo(final).isSymLink();
    if (present && packTreeValid(final, e)) return "verified";
    checkCancel();
    QTemporaryDir stage(c.root + "/.staging-XXXXXX");
    require(stage.isValid(), "Cannot create private staging directory");
    const auto tree = stage.path() + "/tree";
    require(QDir().mkdir(tree), "Cannot create extraction staging directory");
    if (!linkPack(parent, m.version, e, tree)) {
        const auto package = stage.path() + '/' + EnhancedAsset;
        updateStage("enhanced");
        transfer(manager, source.local, source.local.isEmpty() ? source.remote() : QUrl(), package, e.size);
        require(fileDigest(package, e.size) == e.sha, "Enhanced pack SHA256 mismatch");
        extractFiles(package, tree, e.files, false, enhancedPath);
    }
    syncTree(tree);
    verifyPackTree(tree, e);
    checkCancel();
    // An invalid existing pack is moved into staging and removed with it.
    if (present) require(::rename(QFile::encodeName(final).constData(), QFile::encodeName(stage.path() + "/invalid").constData()) == 0, "Cannot remove invalid enhanced pack");
    require(::rename(QFile::encodeName(tree).constData(), QFile::encodeName(final).constData()) == 0, "Cannot install enhanced pack");
    syncDirectory(parent);
    return "installed";
}
PackSource packSource(const Release &release) {
    return {release.enhancedLocal, [url = release.enhanced] {
        require(!url.isEmpty(), "Release has no " + EnhancedAsset + " asset");
        return url;
    }};
}
void activate(const QString &root, const QString &version, const QString &link) {
    const auto temporary = root + "/.activate-" + link;
    const auto final = root + '/' + link;
    activeVersion(root, link); // Never overwrite a pre-existing non-version file.
    // Stale temporary links only originate from an interrupted activation under our private locked root.
    struct stat st{};
    if (::lstat(QFile::encodeName(temporary).constData(), &st) == 0) {
        require(S_ISLNK(st.st_mode) && ::unlink(QFile::encodeName(temporary).constData()) == 0, "Unsafe activation temporary path");
    }
    require(::symlink(QFile::encodeName("versions/" + version).constData(), QFile::encodeName(temporary).constData()) == 0, "Cannot prepare activation link");
    require(::rename(QFile::encodeName(temporary).constData(), QFile::encodeName(final).constData()) == 0, "Atomic activation failed");
    syncDirectory(root);
}
void recoverActivation(const Config &c) {
    const auto path = c.root + "/.activation.json";
    if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) return;
    require(!QFileInfo(path).isSymLink(), "Unsafe activation journal");
    const auto data = object(localBytes(path, 4096));
    const auto from = string(data, "from"), to = string(data, "to");
    require((from.isEmpty() || validVersion(from)) && validVersion(to), "Invalid activation journal versions");
    const auto current = activeVersion(c.root);
    require(current == from || current == to, "Activation journal/current conflict");
    if (current == to) {
        installed(c, to, true);
        if (!from.isEmpty()) {
            activate(c.root, from, "previous");
        }
    }
    require(QFile::remove(path), "Cannot clear activation journal");
    syncDirectory(c.root);
}
void switchVersion(const Config &c, const QString &from, const QString &to) {
    checkCancel();
    activeVersion(c.root, "previous");
    QSaveFile journal(c.root + "/.activation.json");
    const auto bytes = QJsonDocument(QJsonObject{{"from", from}, {"to", to}}).toJson(QJsonDocument::Compact);
    require(journal.open(QIODevice::WriteOnly) && journal.write(bytes) == bytes.size() &&
            journal.flush() && ::fsync(journal.handle()) == 0 && journal.commit(), "Cannot persist activation journal");
    syncDirectory(c.root);
    activate(c.root, to, "current");
    // One atomic current rename is the commit point. The durable journal repairs
    // previous on the next invocation if power loss interrupts this step.
    recoverActivation(c);
}
// Activates TO and keeps the game's runtime.conf loadable by it (core/runtime_conf.hpp); settings are only
// moved between runtime.conf and its per-schema snapshots, never deleted.
QJsonObject activateWithSettings(const Config &c, const QString &from, const QString &to) {
    const bool legacy = c4::legacy_runtime_conf_reader(to.toStdString());
    const auto path = c4::config_path();
    c4::RuntimeConfSwitch settings;
    // Switching the file first means an interrupted activation leaves the still-active release a schema
    // it reads, and its launcher brings the newer snapshot back on start.
    if (legacy) settings = c4::select_runtime_conf(path, true);
    switchVersion(c, from, to);
    if (!legacy) settings = c4::select_runtime_conf(path, false);
    static constexpr std::array<const char *, 3> actions{"unchanged", "restored", "reset"};
    QJsonObject result{{"action", actions[static_cast<std::size_t>(settings.action)]}, {"legacy_reader", legacy},
                       {"path", QFile::decodeName(path.c_str())}};
    if (settings.action != c4::RuntimeConfSwitch::Action::Unchanged) {
        result["kept"] = QFile::decodeName(settings.kept.c_str());
        result["kept_schema"] = settings.kept_schema;
    }
    if (settings.action == c4::RuntimeConfSwitch::Action::Restored) result["restored_schema"] = settings.restored_schema;
    return result;
}
bool prepareRelease(QNetworkAccessManager &manager, const Config &c, const Release &release, const QString &current) {
    const auto &m = release.metadata;
    require(current.isEmpty() || compareVersion(m.version, current) >= 0,
            "Downgrade refused; use explicit rollback for a preserved version");
    checkCancel();
    const auto final = c.root + "/versions/" + m.version;
    if (QFileInfo::exists(final) || QFileInfo(final).isSymLink()) {
        updateStage("verify");
        // main already fully authenticates current before dispatching either action.
        const auto preserved = installed(c, m.version, m.version != current);
        require(preserved.bytes == m.bytes && preserved.signature == m.signature,
                "Existing preserved version differs from this signed release; never overwrite");
        checkCancel();
        return true;
    }
    QTemporaryDir stage(c.root + "/.staging-XXXXXX");
    require(stage.isValid(), "Cannot create private staging directory");
    const auto package = stage.path() + "/package.tar.gz";
    transfer(manager, release.local, release.package, package, m.size);
    updateStage("verify");
    require(fileDigest(package, m.size) == m.sha, "Package SHA256 mismatch");
    const auto tree = stage.path() + "/tree";
    require(QDir().mkdir(tree), "Cannot create extraction staging directory");
    updateStage("extract");
    extract(package, tree, m);
    updateStage("preserve");
    checkCancel();
    require(::rename(QFile::encodeName(tree).constData(), QFile::encodeName(final).constData()) == 0, "Cannot preserve staged version");
    syncDirectory(c.root + "/versions");
    checkCancel();
    return false;
}
QJsonObject install(QNetworkAccessManager &manager, const Config &c, const Release &release, const QString &current) {
    prepareRelease(manager, c, release, current);
    // Packs come before activation, also for an already preserved or active version (repair).
    const auto enhanced = ensureEnhanced(manager, c, release.metadata, packSource(release));
    const auto &version = release.metadata.version;
    const bool updated = current != version;
    QJsonObject result{{"version", version}, {"install_path", c.root + "/versions/" + version}, {"updated", updated}, {"enhanced", enhanced}};
    if (updated) result["runtime_conf"] = activateWithSettings(c, current, version);
    return result;
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    ::umask(0077);
    try {
        QString configPath, action, offline;
        const auto args = app.arguments();
        for (qsizetype i = 1; i < args.size(); ++i) {
            const auto arg = args[i];
            if (arg == "--config" || arg == "--release-dir") {
                require(i + 1 < args.size(), "Missing CLI option value");
                auto &target = arg == "--config" ? configPath : offline;
                require(target.isEmpty(), "Duplicate CLI option");
                target = args[++i];
            } else if (arg == "--check" || arg == "--download" || arg == "--install" || arg == "--rollback" || arg == "--verify-current" ||
                       arg == "--install-enhanced") {
                require(action.isEmpty(), "Choose exactly one updater action");
                action = arg;
            } else require(false, "Unknown updater argument: " + arg);
        }
        require(!configPath.isEmpty() && !action.isEmpty(), "Usage: c4-updater --config PATH --check|--download|--install|--rollback|--verify-current|--install-enhanced [--release-dir ABSOLUTE_SIGNED_FIXTURE]");
        const auto c = config(configPath);
        privateRoot(c.root);
        QLockFile lock(c.root + "/.update.lock");
        lock.setStaleLockTime(0);
        require(lock.tryLock(0), "Another updater owns the install lock");
        recoverActivation(c);
        const auto current = activeVersion(c.root);
        Manifest active;
        if (!current.isEmpty() && action != "--rollback") active = installed(c, current, true);
        QJsonObject result;
        if (action == "--verify-current") {
            require(offline.isEmpty() && !current.isEmpty(), "--verify-current requires an active installed version and does not accept --release-dir");
            // A missing or damaged pack never fails the core verification; --install-enhanced repairs it.
            const auto enhanced = !active.enhanced ? "none" : packTreeValid(c.root + "/enhanced/" + current, *active.enhanced) ? "verified" : "missing";
            result = {{"version", current}, {"install_path", c.root + "/versions/" + current}, {"verified", true}, {"enhanced", enhanced}};
        } else if (action == "--install-enhanced") {
            require(!current.isEmpty(), "--install-enhanced requires an active installed version");
            QNetworkAccessManager manager;
            const PackSource source{offline.isEmpty() ? QString() : offlineDirectory(offline) + '/' + EnhancedAsset,
                                    [&] { return enhancedAssetFor(manager, c, current); }};
            result = {{"version", current}, {"enhanced", ensureEnhanced(manager, c, active, source)}};
        } else if (action == "--rollback") {
            require(offline.isEmpty(), "--release-dir is not valid for rollback");
            const auto previous = activeVersion(c.root, "previous");
            require(!current.isEmpty() && !previous.isEmpty() && current != previous, "No distinct preserved version is available for rollback");
            installed(c, previous, true);
            checkCancel();
            const auto settings = activateWithSettings(c, current, previous);
            result = {{"version", previous}, {"install_path", c.root + "/versions/" + previous}, {"rolled_back", true},
                      {"runtime_conf", settings}};
        } else {
            QNetworkAccessManager manager;
            const auto release = findRelease(manager, c, offline);
            if (action == "--check") result = {{"release", release.url}, {"version", release.metadata.version}, {"notes", release.notes}, {"installed_version", current}, {"update_available", current.isEmpty() || compareVersion(release.metadata.version, current) > 0}};
            else if (action == "--download") {
                const bool already = prepareRelease(manager, c, release, current);
                // The 0.1.5 launcher requires exactly these 4 reply keys; the pack state is not reported here.
                ensureEnhanced(manager, c, release.metadata, packSource(release));
                const auto path = QFileInfo(c.root + "/versions/" + release.metadata.version).canonicalFilePath();
                require(!path.isEmpty(), "Preserved candidate path is unavailable");
                result = {{"version", release.metadata.version}, {"download_path", path}, {"downloaded", true}, {"already_downloaded", already}};
            }
            else result = install(manager, c, release, current);
        }
        const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
        std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
        return 0;
    } catch (const std::exception &error) {
        const auto bytes = QJsonDocument(QJsonObject{{"error", QString::fromUtf8(error.what())}}).toJson(QJsonDocument::Compact) + '\n';
        std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
        return 1;
    }
}
