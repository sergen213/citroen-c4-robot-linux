#include <QApplication>
#include "integration.hpp"
#include "quality_controls.hpp"
#include "launch_support.hpp"
#include "runtime_settings.hpp"
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QLocale>
#include <QScreen>
#include <QTextCursor>
#include <QUrl>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QPixmap>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariant>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include "game/Leaderboard.hpp"
#include "game/SourceTime.hpp"
#include <array>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <memory>

QJsonObject probeHardware();
QString validateAssets(const QString &root);
bool isNativeElf(const QString &path);

namespace {
QString configPath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/launcher.json";
}
QString saveJson(const QString &path, const QJsonObject &object) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return "Cannot create configuration directory";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return file.errorString();
    const QByteArray bytes = QJsonDocument(object).toJson();
    if (file.write(bytes) != bytes.size() || !file.commit()) return file.errorString();
    return {};
}
QString importerPath() {
    const QString bin = QCoreApplication::applicationDirPath();
    QStringList paths{bin + "/../share/citroen-c4-robot/tools/import_assets.py",
                      bin + "/tools/import_assets.py"};
    const QString developerImporter = qEnvironmentVariable("C4_IMPORTER_PATH");
    if (QDir::isAbsolutePath(developerImporter)) paths.append(developerImporter);
    for (const auto &path : paths)
        if (QFileInfo(path).isFile() && !QFileInfo(path).isSymLink()) return QFileInfo(path).canonicalFilePath();
    return {};
}
QString deployedTool(const QString &relative, const QString &systemName) {
    const QString root = QFileInfo(QCoreApplication::applicationDirPath() + "/..").canonicalFilePath();
    const QString packaged = root + "/" + relative;
    return QFileInfo(packaged).isExecutable() ? packaged : QStandardPaths::findExecutable(systemName);
}
QProcessEnvironment nativeEnvironment(const QString &executable) {
    auto environment = QProcessEnvironment::systemEnvironment();
    const QString root = QFileInfo(QFileInfo(executable).absolutePath() + "/..").canonicalFilePath();
    // A relocated authenticated closure must not load plugins/libraries from the old AppImage mount.
    if (QFileInfo(root + "/plugins").isDir()) {
        for (const auto *name : {"APPDIR", "APPIMAGE", "OWD", "QTDIR", "QML2_IMPORT_PATH",
                                 "PYTHONHOME", "PYTHONPATH", "LD_LIBRARY_PATH", "QT_PLUGIN_PATH",
                                 "QT_QPA_PLATFORM_PLUGIN_PATH"})
            environment.remove(QString::fromLatin1(name));
        environment.insert("QT_PLUGIN_PATH", root + "/plugins");
    }
    return environment;
}
QString desktopArgument(QString value) {
    value.replace('\\', "\\\\\\\\");
    value.replace('"', "\\\\\"");
    value.replace('`', "\\\\`");
    value.replace('$', "\\\\$");
    value.replace('%', "%%");
    return '"' + value + '"';
}
QString nativeBinary(const QString &name) {
    const QString bin = QCoreApplication::applicationDirPath();
    const QString deployed = bin + "/" + name;
    if (isNativeElf(deployed)) return QFileInfo(deployed).canonicalFilePath();
    const QFileInfo cache(bin + "/../CMakeCache.txt");
    if (QFileInfo(bin).fileName() == "launcher" && cache.isFile() && !cache.isSymLink()) {
        const QString build = bin + "/../" + name;
        if (isNativeElf(build)) return QFileInfo(build).canonicalFilePath();
        if (name == "c4-updater") {
            const QString updater = bin + "/../updater/" + name;
            if (isNativeElf(updater)) return QFileInfo(updater).canonicalFilePath();
        }
    }
    return deployed;
}
bool obsoleteAppImageBinary(const QString &path, const QString &name) {
    const auto parts = path.split('/');
    const QFileInfo file(path);
    return parts.size() == 6 && parts[0].isEmpty() && parts[1] == "tmp"
        && parts[2].startsWith(".mount_") && parts[2].size() > 7
        && parts[3] == "usr" && parts[4] == "bin" && parts[5] == name
        && !file.exists() && !file.isSymLink();
}
QString writeConfig(const QJsonObject &config) {
    QJsonObject saved = config;
    const QString game = nativeBinary("citroen-c4-robot"), updater = nativeBinary("c4-updater");
    // Deployment-relative defaults are rediscovered; only explicit custom paths belong on disk.
    if (saved.value("executable").toString() == game && isNativeElf(game)) saved.remove("executable");
    if (saved.value("updater").toString() == updater && isNativeElf(updater)) saved.remove("updater");
    return saveJson(configPath(), saved);
}
QJsonObject defaults() {
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/citroen-c4-robot";
    return {{"managed_root", data}, {"assets", ""}, {"installer", ""},
            {"source_kind", "installer"}, {"source_directory", ""},
            {"executable", nativeBinary("citroen-c4-robot")}, {"updater", nativeBinary("c4-updater")},
            {"prefer_managed", true}, {"width", 1280}, {"height", 720}, {"fullscreen", false},
            {"vsync", true}, {"frame_limit", 60}, {"language", "en"}, {"repository", ""},
            {"trusted_key", ""}, {"install_root", data + "/native"}, {"channel", "stable"},
            {"startup_check", false}, {"background_check", false}, {"notify_updates", true},
            {"background_downloads", false}, {"auto_install", false}, {"shortcut", false}, {"history", QJsonArray{}},
            {"extra_arguments", ""}};
}
constexpr qint64 MaxValidationReport = 64LL * 1024 * 1024;
}

class Launcher final : public QMainWindow {
    QJsonObject config_ = defaults();
    QString loadError_;
    bool turkish_ = false;
    bool busy_ = false;
    bool cancelled_ = false;
    bool quietUpdate_ = false;
    bool backgroundDownload_ = false, oversizedUpdateLine_ = false;
    // Startup pack repair runs before the graphics probe and the startup update check, which then follow it.
    bool startupProbe_ = false, startupPackRepair_ = false, pendingStartupCheck_ = false;
    qint64 downloadReceived_ = -1, downloadTotal_ = -1;
    QString downloadCurrent_, downloadPrevious_;
    QString stagedAssets_;
    QString updateAction_;
    QByteArray updateOutput_, updateErrorLine_, graphicsOutput_;
    QString graphicsExecutable_, graphicsSelected_, graphicsRenderer_, graphicsError_;
    QJsonObject graphicsBackends_;
    unsigned graphicsGeneration_ = 0;
    unsigned nativeLaunchCount_ = 0;
    QTabWidget *tabs_{};
    QLabel *assetStatus_{}, *versionStatus_{}, *artwork_{};
    QPlainTextEdit *log_{}, *hardware_{}, *notes_{}, *history_{};
    QProgressBar *progress_{};
    QProcess importProcess_, updateProcess_, nativeProcess_, restartProcess_, graphicsProcess_, assetValidationProcess_;
    QFutureWatcher<QString> validation_, assetHashCheck_;
    QFutureWatcher<QStringList> detection_;
    QByteArray assetValidationOutput_, assetValidationError_;
    QString assetValidationDir_, assetHashResult_;
    bool assetValidationManaged_ = false, assetValidationOverflow_ = false;
    QLineEdit *extraArguments_{};
    QWidget *ghostPage_{};
    QTableWidget *ghostTable_{};
    QLabel *ghostStatus_{}, *ghostErrors_{};
    QComboBox *resolution_{}, *logFiles_{};
    QPlainTextEdit *validationReport_{}, *logView_{};
    QLabel *setupGuide_{}, *detectStatus_{}, *logDirectory_{};
    QPushButton *validate_{}, *detect_{};
    QTimer backgroundTimer_, graphicsTimeout_;
    std::unique_ptr<QualityControls> qualityControls_;
    std::unique_ptr<RuntimeControls> runtimeControls_;
    QWidget *gamePage_{};
    QLineEdit *installer_{}, *originalDirectory_{}, *managedRoot_{}, *game_{}, *updater_{}, *repository_{}, *key_{}, *updateRoot_{}, *offlineRelease_{};
    QComboBox *sourceKind_{}, *language_{}, *channel_{};
    QSpinBox *width_{}, *height_{}, *limit_{};
    QCheckBox *fullscreen_{}, *vsync_{}, *shortcut_{}, *preferManaged_{}, *startup_{}, *background_{}, *downloads_{}, *notify_{}, *automatic_{};
    QPushButton *launch_{}, *import_{}, *repair_{}, *check_{}, *downloadUpdate_{}, *installUpdate_{}, *rollback_{}, *restart_{}, *save_{}, *cancel_{}, *probeGraphics_{}, *repairPacks_{};

    QString t(const char *english, const char *turkish) const {
        return QString::fromUtf8(turkish_ ? turkish : english);
    }
    void append(const QString &text) {
        const QString trimmed = text.trimmed();
        log_->appendPlainText(trimmed);
        appendLauncherLog(trimmed);
    }
    void failure(const QString &text, bool silent = false) {
        append(text);
        setProperty("operationError", text);
        if (!silent && property("integrationRoot").toString().isEmpty())
            QMessageBox::warning(this, t("Operation failed", "İşlem başarısız"), text);
    }
    QLabel *label(const QString &text, QWidget *parent = nullptr) {
        auto *result = new QLabel(text, parent);
        result->setWordWrap(true);
        result->setTextFormat(Qt::PlainText);
        result->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return result;
    }
    QPushButton *button(const QString &text, QLayout *layout, const std::function<void()> &action) {
        auto *result = new QPushButton(text);
        result->setAccessibleName(text);
        layout->addWidget(result);
        connect(result, &QPushButton::clicked, this, action);
        return result;
    }
    QWidget *page(const QString &title, QVBoxLayout *&layout) {
        auto *widget = new QWidget;
        layout = new QVBoxLayout(widget);
        layout->setContentsMargins(24, 22, 24, 22);
        layout->setSpacing(14);
        tabs_->addTab(widget, title);
        return widget;
    }
    QLineEdit *pathField(QFormLayout *form, const QString &title, const QString &initial,
                         bool directory = false, const QString &filter = {}) {
        auto *row = new QWidget;
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *edit = new QLineEdit(initial);
        edit->setAccessibleName(title);
        layout->addWidget(edit);
        button(t("Browse…", "Gözat…"), layout, [this, edit, title, directory, filter] {
            const QString chosen = directory ? QFileDialog::getExistingDirectory(this, title, edit->text())
                : QFileDialog::getOpenFileName(this, title, edit->text(), filter);
            if (!chosen.isEmpty()) edit->setText(chosen);
        });
        form->addRow(title, row);
        return edit;
    }
    QCheckBox *checkbox(QFormLayout *form, const QString &title, const char *key) {
        auto *box = new QCheckBox(title);
        box->setAccessibleName(title);
        box->setChecked(config_.value(key).toBool());
        form->addRow(box);
        return box;
    }
    QSpinBox *number(QFormLayout *form, const QString &title, const char *key, int min, int max) {
        auto *box = new QSpinBox;
        box->setRange(min, max);
        box->setValue(config_.value(key).toInt());
        box->setAccessibleName(title);
        form->addRow(title, box);
        return box;
    }
    void readConfig() {
        QFile file(configPath());
        if (!file.exists()) return;
        if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
            loadError_ = "Configuration unreadable or exceeds 1 MiB; not overwritten automatically.";
            return;
        }
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            loadError_ = "Invalid configuration JSON; not overwritten automatically.";
            return;
        }
        auto saved = document.object();
        // Only missing historical AppImage bundle paths migrate, and only to validated current defaults.
        if (obsoleteAppImageBinary(saved.value("executable").toString(), "citroen-c4-robot") &&
            isNativeElf(config_.value("executable").toString())) saved.remove("executable");
        if (obsoleteAppImageBinary(saved.value("updater").toString(), "c4-updater") &&
            isNativeElf(config_.value("updater").toString())) saved.remove("updater");
        for (auto it = saved.begin(); it != saved.end(); ++it) config_[it.key()] = it.value();
    }
    bool saveSettings(bool report = true) {
        QJsonObject next = config_;
        next["installer"] = installer_->text().trimmed();
        next["source_kind"] = sourceKind_->currentData().toString();
        next["source_directory"] = originalDirectory_->text().trimmed();
        next["managed_root"] = QDir::cleanPath(managedRoot_->text().trimmed());
        next["executable"] = game_->text().trimmed();
        next["updater"] = updater_->text().trimmed();
        next["repository"] = repository_->text().trimmed();
        next["trusted_key"] = key_->text().trimmed();
        next["install_root"] = QDir::cleanPath(updateRoot_->text().trimmed());
        next["offline_release"] = offlineRelease_->text().trimmed();
        next["channel"] = channel_->currentData().toString();
        next["language"] = language_->currentData().toString();
        next["width"] = width_->value(); next["height"] = height_->value();
        next["frame_limit"] = limit_->value(); next["fullscreen"] = fullscreen_->isChecked();
        next["vsync"] = vsync_->isChecked(); next["shortcut"] = shortcut_->isChecked();
        next["prefer_managed"] = preferManaged_->isChecked();
        next["startup_check"] = startup_->isChecked(); next["background_check"] = background_->isChecked();
        next["background_downloads"] = downloads_->isChecked();
        next["notify_updates"] = notify_->isChecked(); next["auto_install"] = automatic_->isChecked();
        next["extra_arguments"] = extraArguments_->text().trimmed();
        QString argumentError;
        splitLaunchArguments(next["extra_arguments"].toString(), argumentError);
        if (!argumentError.isEmpty()) {
            if (report) failure(t("Extra launch arguments may not contain --game-dir: the launcher always passes the validated active asset directory.",
                                  "Ek başlatma bağımsız değişkenleri --game-dir içeremez: başlatıcı her zaman doğrulanmış etkin varlık dizinini verir."));
            return false;
        }
        const auto graphics = qualityControls_->save();
        for (auto it = graphics.begin(); it != graphics.end(); ++it) next[it.key()] = it.value();
        if (!QDir::isAbsolutePath(next["managed_root"].toString()) ||
            !QDir::isAbsolutePath(next["install_root"].toString())) {
            if (report) failure(t("Managed asset and native update roots must be absolute paths.",
                                  "Varlık ve yerel güncelleme kökleri mutlak yollar olmalıdır."));
            return false;
        }
        // Game-owned options live in the game's runtime.conf; an invalid file is left untouched (see launchGame).
        if (const QString error = runtimeControls_->save(); !error.isEmpty()) {
            if (report) failure(error);
            return false;
        }
        const QString error = writeConfig(next);
        if (!error.isEmpty()) { if (report) failure(error); return false; }
        config_ = next;
        backgroundTimer_.setInterval(60 * 60 * 1000);
        if (background_->isChecked()) backgroundTimer_.start(); else backgroundTimer_.stop();
        refreshStatus();
        return true;
    }
    void setBusy(bool busy) {
        busy = busy || backgroundDownload_;
        if (busy && !busy_) { cancelled_ = false; setProperty("operationError", QString()); }
        busy_ = busy;
        setProperty("busy", busy);
        // Whatever ended (game, import, probe, updater), pending startup steps resume from one place.
        if (!busy && (startupProbe_ || startupPackRepair_ || pendingStartupCheck_))
            QTimer::singleShot(0, this, [this] { continueStartup(); });
        setProperty("backgroundDownload", backgroundDownload_);
        for (auto *control : {import_, repair_, check_, downloadUpdate_, installUpdate_, rollback_, restart_, repairPacks_, save_, probeGraphics_, validate_, detect_}) control->setEnabled(!busy);
        launch_->setEnabled(!busy || (backgroundDownload_ && !property("nativeRunning").toBool()));
        tabs_->setEnabled(!busy || backgroundDownload_);
        // Keep sections navigable, but freeze inputs used by the in-flight updater and Home Play.
        for (int index : {1, 2, 4}) tabs_->widget(index)->setEnabled(!busy);
        gamePage_->setEnabled(!busy);
        cancel_->setEnabled(busy);
        if (!backgroundDownload_) {
            progress_->setRange(0, busy ? 0 : 1);
            progress_->setValue(busy ? 0 : 1);
            progress_->setTextVisible(false);
            progress_->setAccessibleName(t("Operation busy indicator", "İşlem meşgul göstergesi"));
            progress_->setAccessibleDescription({});
        }
    }
    void refreshStatus() {
        const QString assets = config_.value("assets").toString();
        assetStatus_->setText(assets.isEmpty() ? t("No validated assets activated.", "Doğrulanmış varlık etkin değil.")
            : t("Active asset directory: ", "Etkin varlık dizini: ") + assets);
        setupGuide_->setVisible(assets.isEmpty());
        const QString root = config_.value("install_root").toString();
        const QString current = QFileInfo(root + "/current").canonicalFilePath();
        versionStatus_->setText(t("Active native version: ", "Etkin yerel sürüm: ") +
            (current.isEmpty() ? t("local build / no managed release", "yerel derleme / yönetilen sürüm yok") : QFileInfo(current).fileName()));
        QStringList lines;
        for (const auto &entry : config_.value("history").toArray()) {
            const auto object = entry.toObject();
            lines << object.value("time").toString() + "  " + object.value("action").toString() + "  " + object.value("version").toString();
        }
        const QStringList versions = QDir(root + "/versions").entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        lines << t("Local version directories (not a signature audit):", "Yerel sürüm dizinleri (imza denetimi değildir):") << versions;
        history_->setPlainText(lines.join('\n'));
    }
    void record(const QString &action, const QString &version) {
        QJsonArray history = config_.value("history").toArray();
        history.append(QJsonObject{{"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"action", action}, {"version", version}});
        while (history.size() > 100) history.removeFirst();
        config_["history"] = history;
        const QString error = writeConfig(config_);
        if (!error.isEmpty()) failure(error);
        refreshStatus();
    }
    void showValidatedArtwork(const QString &root) {
        const QPixmap image(root + QString::fromUtf8("/app/C4 Robot Yardım_files/c4_robot_title.png"));
        if (image.isNull()) { artwork_->clear(); artwork_->hide(); return; }
        artwork_->setPixmap(image.scaled(640, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        artwork_->setToolTip(t("Original artwork loaded locally from your validated import; never bundled.",
                               "Özgün görsel doğrulanmış yerel aktarmanızdan yüklendi; paketlenmez."));
        artwork_->show();
    }
    void makeShortcut() {
        // Restrict shortcut creation to this user's own application menu directory.
        const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        const QString dir = data + "/applications";
        const QString executable = QCoreApplication::applicationFilePath();
        if (executable.contains('\n') || executable.contains('\r') || !QDir().mkpath(dir)) {
            failure(t("Cannot create user desktop shortcut.", "Kullanıcı masaüstü kısayolu oluşturulamıyor.")); return;
        }
        const QString dataRoot = QFileInfo(data).canonicalFilePath();
        const QString destination = dir + "/citroen-c4-robot-native.desktop";
        if (dataRoot.isEmpty() || !QFileInfo(dir).canonicalFilePath().startsWith(dataRoot + "/") ||
            QFileInfo(destination).isSymLink()) {
            failure(t("Shortcut destination must stay inside your real XDG data directory and not be a symlink.",
                      "Kısayol hedefi gerçek XDG veri dizininizde olmalı ve sembolik bağlantı olmamalıdır.")); return;
        }
        QSaveFile file(destination);
        const QByteArray text = ("[Desktop Entry]\nType=Application\nName=Citroën C4 Robot Native Launcher\n"
            "Comment=Native Linux reconstruction launcher\nExec=" + desktopArgument(executable) +
            "\nTerminal=false\nCategories=Game;\n").toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.commit()) failure(file.errorString());
        else append(t("User application-menu shortcut created.", "Kullanıcı uygulama menüsü kısayolu oluşturuldu."));
    }
    void validateAsync(const QString &root, const std::function<void()> &success) {
        disconnect(&validation_, nullptr, this, nullptr);
        connect(&validation_, &QFutureWatcher<QString>::finished, this, [this, success] {
            const QString error = validation_.result();
            if (cancelled_) { setProperty("nativeRunning", false); append(t("Operation cancelled; active assets unchanged.", "İşlem iptal edildi; etkin varlıklar değişmedi.")); setBusy(false); return; }
            if (!error.isEmpty()) { setProperty("nativeRunning", false); setBusy(false); failure(error); return; }
            success();
        });
        validation_.setFuture(QtConcurrent::run([root] { return validateAssets(root); }));
    }
    void importAssets() {
        if (busy_ || !saveSettings()) return;
        const bool directorySource = config_.value("source_kind").toString() == "directory";
        const QString source = config_.value(directorySource ? "source_directory" : "installer").toString();
        const QString importer = importerPath();
        const QString python = deployedTool("runtime/bin/python3", "python3");
        const QString extractor = directorySource ? QString() : deployedTool("tools/innoextract", "innoextract");
        const QFileInfo sourceInfo(source);
        if (sourceInfo.isSymLink() || (directorySource ? !sourceInfo.isDir() : !sourceInfo.isFile())) {
            failure(directorySource
                ? t("Select your original installation application directory first. It is copied, never activated in place.",
                    "Önce özgün kurulumun uygulama dizinini seçin. Dizin kopyalanır, yerinde etkinleştirilmez.")
                : t("Select a regular original installer file first.", "Önce normal bir özgün kurulum dosyası seçin."));
            return;
        }
        if (importer.isEmpty() || python.isEmpty() || (!directorySource && extractor.isEmpty())) {
            failure(t("Import requires the packaged Python runtime and importer; installer input also requires native innoextract. Source builds may set C4_IMPORTER_PATH to the absolute tools/import_assets.py path.",
                      "Aktarma paketlenmiş Python ve aktarıcı gerektirir; kurulum dosyası ayrıca yerel innoextract gerektirir. Kaynak derlemesi C4_IMPORTER_PATH için tools/import_assets.py mutlak yolunu kullanabilir."));
            return;
        }
        const QString base = QDir::cleanPath(QFileInfo(config_.value("managed_root").toString()).absoluteFilePath() + "/assets");
        if (!directorySource && !QDir().mkpath(base)) {
            failure(t("Cannot create managed asset directory.", "Yönetilen varlık dizini oluşturulamıyor."));
            return;
        }
        stagedAssets_ = base + "/" + QDateTime::currentDateTimeUtc().toString("yyyyMMddTHHmmsszzz") + "-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        setBusy(true);
        setProperty("importRunning", true);
        setProperty("importPhase", "started");
        append(t("Importing into a fresh directory; current assets and the original source remain untouched:\n",
                 "Yeni dizine aktarılıyor; mevcut varlıklar ve özgün kaynak korunuyor:\n") + stagedAssets_);
        importProcess_.setProgram(python);
        QStringList arguments{"-I", "-u", importer, directorySource ? "--directory" : "--installer",
                              source, "--output", stagedAssets_};
        if (!directorySource) arguments << "--innoextract" << extractor;
        importProcess_.setArguments(arguments);
        importProcess_.start();
    }
    QString nativeGame() const {
        if (preferManaged_ ? preferManaged_->isChecked() : config_.value("prefer_managed").toBool()) {
            const QString root = updateRoot_ ? updateRoot_->text().trimmed() : config_.value("install_root").toString();
            const QString current = root + "/current";
            if (QFileInfo(current + "/bin/citroen-c4-robot").exists()) {
                // Resolve the activation link, not the executable: its directories/file still pass the strict ELF guard.
                const QString activated = QFileInfo(current).canonicalFilePath();
                if (activated.isEmpty() || QFileInfo(activated).absolutePath() != root + "/versions") return {};
                return activated + "/bin/citroen-c4-robot";
            }
        }
        return game_ ? game_->text().trimmed() : config_.value("executable").toString();
    }
    void invalidateGraphics() {
        qualityControls_->setCapabilities({});
        setProperty("graphicsCapabilities", QVariant::fromValue(QJsonObject{}));
    }
    void startGraphicsProbe(const QString &renderer) {
        ++graphicsGeneration_;
        graphicsRenderer_ = renderer;
        graphicsError_.clear(); graphicsOutput_.clear();
        graphicsProcess_.setProgram(graphicsExecutable_);
        graphicsProcess_.setProcessEnvironment(nativeEnvironment(graphicsExecutable_));
        const QStringList arguments{"--graphics-capabilities", "--renderer", renderer, "--quality", "original",
                                    "--rt-reflections", "off", "--rt-shadows", "off", "--rt-gi", "off"};
        graphicsProcess_.setArguments(arguments);
        graphicsProcess_.setWorkingDirectory(QFileInfo(graphicsExecutable_).absolutePath());
        graphicsTimeout_.start(60000);
        graphicsProcess_.start();
    }
    void probeGraphics() {
        if (busy_) return;
        qualityControls_->setCapabilities({});
        setProperty("graphicsCapabilities", QVariant::fromValue(QJsonObject{}));
        setProperty("graphicsProbeError", QString());
        graphicsExecutable_ = nativeGame();
        if (!isNativeElf(graphicsExecutable_)) {
            const QString error = t("Select an executable native game ELF before probing its actual graphics pipelines.",
                                    "Gerçek grafik işleme hatlarını yoklamadan önce çalıştırılabilir yerel oyun ELF seçin.");
            qualityControls_->setCapabilities({{"error", error}});
            setProperty("graphicsProbeError", error); append(error);
            return;
        }
        graphicsSelected_ = qualityControls_->renderer();
        graphicsBackends_ = {};
        setBusy(true); setProperty("graphicsProbeRunning", true);
        append(t("Probing actual native OpenGL and Vulkan initialization; hardware extensions alone do not enable controls.",
                 "Gerçek yerel OpenGL ve Vulkan başlatması yoklanıyor; yalnızca donanım uzantıları denetimleri etkinleştirmez."));
        startGraphicsProbe(graphicsSelected_);
    }
    void graphicsProbeFinished(int code, QProcess::ExitStatus status) {
        graphicsTimeout_.stop();
        graphicsOutput_ += graphicsProcess_.readAllStandardOutput();
        const QString stderrText = QString::fromUtf8(graphicsProcess_.readAllStandardError());
        if (!stderrText.isEmpty()) append(stderrText);
        QJsonParseError parse;
        const auto document = QJsonDocument::fromJson(graphicsOutput_, &parse);
        const auto object = document.object();
        const bool available = !cancelled_ && graphicsError_.isEmpty() && code == 0 && status == QProcess::NormalExit
            && parse.error == QJsonParseError::NoError && document.isObject()
            && object.value("schema_version").toInt() == 1
            && object.value("renderer").toString() == graphicsRenderer_ && object.value("capabilities").isObject()
            && !object.contains("error");
        QString error = graphicsError_;
        if (!available && error.isEmpty()) error = cancelled_ ? t("Graphics probe cancelled.", "Grafik yoklaması iptal edildi.")
            : object.value("error").toString(stderrText.isEmpty()
                ? t("Native backend initialization failed or returned invalid capability JSON.",
                    "Yerel arka uç başlatması başarısız veya geçersiz yetenek JSON'u döndürdü.") : stderrText);
        graphicsBackends_[graphicsRenderer_] = QJsonObject{{"available", available}, {"error", error}, {"report", object}};
        if (!cancelled_ && graphicsBackends_.size() == 1) {
            startGraphicsProbe(graphicsRenderer_ == "opengl" ? "vulkan" : "opengl");
            return;
        }
        const auto selected = graphicsBackends_.value(graphicsSelected_).toObject();
        QJsonObject combined = selected.value("report").toObject();
        combined["backends"] = graphicsBackends_;
        if (!selected.value("available").toBool()) combined["error"] = selected.value("error");
        setProperty("graphicsProbeRunning", false);
        setProperty("graphicsCapabilities", QVariant::fromValue(combined));
        setProperty("graphicsProbeError", combined.value("error").toString());
        qualityControls_->setCapabilities(combined);
        hardware_->appendPlainText(QString::fromUtf8(QJsonDocument(combined).toJson()));
        setBusy(false);
        continueStartup();
    }
    // The one continuation of the startup sequence: graphics probe, then automatic pack repair (background),
    // then the requested startup update check. Every operation end calls it, so a step that fails to start
    // (preflight, config save, FailedToStart) or fails never stalls the steps after it.
    void continueStartup() {
        if (busy_ && !backgroundDownload_) return; // An operation that owns the launcher calls back when done.
        if (startupProbe_) {
            startupProbe_ = false;
            probeGraphics();
            if (busy_) return;
        }
        if (startupPackRepair_ && !busy_) {
            startupPackRepair_ = false;
            runUpdate("--install-enhanced", true);
            if (busy_) return;
        }
        if (pendingStartupCheck_ && !busy_) {
            pendingStartupCheck_ = false;
            runUpdate("--check", true);
        }
    }
    // The pack switches follow the game the next launch starts (managed, AppImage or custom ELF).
    void syncPacks() { if (runtimeControls_) runtimeControls_->setGameExecutable(nativeGame()); }
    // The active managed version's signed manifest lists Enhanced packs that its ROOT/enhanced/VERSION lacks
    // (e.g. 0.1.5's updater installed it, which ignores packs). c4-updater --install-enhanced fetches them.
    bool managedPacksMissing() const {
        if (config_.value("repository").toString().isEmpty() || config_.value("trusted_key").toString().isEmpty()) return false;
        const QString root = config_.value("install_root").toString();
        const QString current = QFileInfo(root + "/current").canonicalFilePath();
        if (current.isEmpty() || QFileInfo(current).absolutePath() != QFileInfo(root + "/versions").canonicalFilePath()) return false;
        QFile manifest(current + "/.c4-manifest.json");
        if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 4 * 1024 * 1024) return false;
        if (!QJsonDocument::fromJson(manifest.readAll()).object().value("enhanced").isObject()) return false;
        // A symlink is never a valid pack (the game ignores it too); the updater replaces it with the signed pack.
        const QFileInfo packs(root + "/enhanced/" + QFileInfo(current).fileName());
        return packs.isSymLink() || !packs.isDir();
    }
    void launchGame() {
        if ((busy_ && !backgroundDownload_) || property("nativeRunning").toBool()) return;
        if (!backgroundDownload_ && !saveSettings()) return;
        if (const QString lock = runtimeControls_->olderReleaseLock(); !lock.isEmpty()) { failure(lock); return; }
        if (const QString error = runtimeControls_->loadError(); !error.isEmpty()) {
            failure(t("The game refuses its runtime.conf, so it would not start. Fix or remove the file, then try again. The game reports: ",
                      "Oyun runtime.conf dosyasını reddediyor, bu yüzden başlamaz. Dosyayı düzeltin veya kaldırın, sonra yeniden deneyin. Oyunun bildirdiği: ") + error);
            return;
        }
        const QString executable = nativeGame();
        const QString assets = config_.value("assets").toString();
        if (!isNativeElf(executable)) {
            failure(t("Select an executable native ELF matching this Linux host; Windows files and scripts are refused.",
                      "Bu Linux sistemiyle uyumlu çalıştırılabilir yerel ELF seçin; Windows dosyaları ve betikler reddedilir.")); return;
        }
        if (assets.isEmpty()) { failure(t("Import and validate assets first.", "Önce varlıkları aktarın ve doğrulayın.")); return; }
        setProperty("nativeRunning", true);
        if (!backgroundDownload_) setBusy(true);
        else launch_->setEnabled(false);
        setProperty("nativeExecutable", QFileInfo(executable).canonicalFilePath());
        append(t("Validating active asset hashes before launching…", "Başlatmadan önce etkin varlık özetleri doğrulanıyor…"));
        const QStringList arguments{"--game-dir", assets, "--width", QString::number(width_->value()),
            "--height", QString::number(height_->value()), "--vsync", vsync_->isChecked() ? "on" : "off",
            "--frame-limit", QString::number(limit_->value())};
        QStringList actual = arguments;
        actual.append(qualityControls_->arguments());
        QString graphicsError;
        actual.append(runtimeControls_->arguments(graphicsError));
        if (!graphicsError.isEmpty()) {
            setProperty("nativeRunning", false); setBusy(false); failure(graphicsError); return;
        }
        actual << (fullscreen_->isChecked() ? "--fullscreen" : "--windowed");
        QString argumentError;
        actual.append(splitLaunchArguments(config_.value("extra_arguments").toString(), argumentError));
        const QString integrationRoot = property("integrationRoot").toString();
        if (!integrationRoot.isEmpty()) {
            bool capValid = false;
            int frames = property("integrationFrameCount").toInt(&capValid);
            if (!capValid) frames = 3;
            if (frames < 1 || frames > 600) {
                setProperty("nativeRunning", false); setBusy(false);
                failure(t("Integration frame cap must be between 1 and 600.",
                          "Bütünleştirme kare sınırı 1 ile 600 arasında olmalıdır.")); return;
            }
            setProperty("nativeFrames", frames);
            const QString suffix = ++nativeLaunchCount_ == 1 ? QString() : "-" + QString::number(nativeLaunchCount_);
            const QString capture = integrationRoot + "/native" + suffix + ".ppm";
            const QString diagnostics = integrationRoot + "/native" + suffix + ".json";
            setProperty("nativeCapturePath", capture); setProperty("nativeDiagnosticsPath", diagnostics);
            actual << "--frames" << QString::number(frames) << "--capture" << capture << "--diagnostics-json" << diagnostics;
        }
        validateAsync(assets, [this, executable, actual] {
            showValidatedArtwork(config_.value("assets").toString());
            if (!property("integrationRoot").toString().isEmpty()) {
                nativeProcess_.setProgram(executable); nativeProcess_.setArguments(actual);
                nativeProcess_.setProcessEnvironment(nativeEnvironment(executable));
                nativeProcess_.setWorkingDirectory(QFileInfo(executable).absolutePath());
                nativeProcess_.start();
            } else {
                QProcess process;
                process.setProgram(executable); process.setArguments(actual);
                process.setProcessEnvironment(nativeEnvironment(executable));
                process.setWorkingDirectory(QFileInfo(executable).absolutePath());
                // Detached children outlive the launcher; their stdout/stderr go to a rotated per-launch file.
                QString logError;
                const QString logPath = newGameLogPath(logError);
                if (!logPath.isEmpty()) {
                    QFile header(logPath);
                    if (header.open(QIODevice::WriteOnly | QIODevice::Append))
                        header.write(("# " + QDateTime::currentDateTimeUtc().toString(Qt::ISODate) + "  " + executable + " "
                                      + actual.join(' ') + "\n").toUtf8());
                    header.close();
                    process.setStandardOutputFile(logPath, QIODevice::Append);
                    process.setStandardErrorFile(logPath, QIODevice::Append);
                } else append(logError + t(" — game output is not captured.", " — oyun çıktısı kaydedilmiyor."));
                setProperty("nativeLogPath", logPath);
                qint64 pid = 0;
                const bool started = process.startDetached(&pid);
                setProperty("nativeRunning", false);
                setBusy(false);
                if (!started) failure(process.errorString());
                else {
                    append(t("Native game process started, PID ", "Yerel oyun süreci başlatıldı, PID ") + QString::number(pid));
                    if (!logPath.isEmpty()) append(t("Game output log: ", "Oyun çıktı günlüğü: ") + logPath);
                }
            }
        });
    }
    QString number(qint64 value) const { return value < 0 ? t("n/a", "yok") : QString::number(value); }
    void validateAssetsAction() {
        if (busy_ || !saveSettings()) return;
        const QString executable = nativeGame();
        if (!isNativeElf(executable)) {
            failure(t("Select an executable native game ELF before validating assets.",
                      "Varlıkları doğrulamadan önce çalıştırılabilir yerel oyun ELF seçin.")); return;
        }
        QString directory = config_.value("assets").toString();
        assetValidationManaged_ = !directory.isEmpty();
        if (!assetValidationManaged_) directory = originalDirectory_->text().trimmed();
        if (directory.isEmpty() || !QFileInfo(directory).isDir()) {
            failure(t("Import assets, or select an original installation directory on this page, before validating.",
                      "Doğrulamadan önce varlıkları aktarın veya bu sayfada özgün kurulum dizini seçin.")); return;
        }
        assetValidationDir_ = QFileInfo(directory).absoluteFilePath();
        assetValidationOutput_.clear(); assetValidationError_.clear(); assetHashResult_.clear();
        assetValidationOverflow_ = false;
        setBusy(true);
        setProperty("assetValidationRunning", true);
        setProperty("assetValidationPassed", false);
        setProperty("assetValidationExitCode", QVariant());
        const QString running = t("Validating assets in ", "Varlıklar doğrulanıyor: ") + assetValidationDir_ + " …";
        progress_->setFormat(running); progress_->setTextVisible(true);
        progress_->setAccessibleDescription(running);
        validationReport_->setPlainText(running);
        append(running);
        assetValidationProcess_.setProgram(executable);
        assetValidationProcess_.setArguments({"--game-dir", assetValidationDir_, "--validate-assets"});
        assetValidationProcess_.setProcessEnvironment(nativeEnvironment(executable));
        assetValidationProcess_.setWorkingDirectory(QFileInfo(executable).absolutePath());
        if (!assetValidationManaged_) { assetValidationProcess_.start(); return; }
        // Managed imports also carry the importer's size/SHA-256 manifest; check it first.
        const QString root = assetValidationDir_;
        assetHashCheck_.setFuture(QtConcurrent::run([root] { return validateAssets(root); }));
    }
    void assetValidationFinished(int code, QProcess::ExitStatus status, const QString &startError = {}) {
        assetValidationOutput_ += assetValidationProcess_.readAllStandardOutput();
        assetValidationError_ += assetValidationProcess_.readAllStandardError();
        const auto summary = parseValidationReport(assetValidationOutput_);
        const bool normal = startError.isEmpty() && status == QProcess::NormalExit && !cancelled_ && !assetValidationOverflow_;
        const bool hashPassed = !assetValidationManaged_ || assetHashResult_.isEmpty();
        const bool passed = normal && code == 0 && summary.parsed && summary.passed && hashPassed;
        QStringList lines;
        lines << (passed ? t("Asset validation PASSED", "Varlık doğrulaması BAŞARILI")
                         : t("Asset validation FAILED", "Varlık doğrulaması BAŞARISIZ"));
        if (!startError.isEmpty()) lines << t("Validator could not start: ", "Doğrulayıcı başlatılamadı: ") + startError;
        else if (cancelled_) lines << t("Cancelled before completion.", "Tamamlanmadan iptal edildi.");
        else if (status != QProcess::NormalExit) lines << t("Validator crashed (no exit status).", "Doğrulayıcı çöktü (çıkış durumu yok).");
        else lines << t("Validator exit status: ", "Doğrulayıcı çıkış durumu: ") + QString::number(code);
        if (assetValidationOverflow_) lines << t("Validator report exceeded 64 MiB and was stopped.", "Doğrulayıcı raporu 64 MiB sınırını aştı ve durduruldu.");
        lines << t("Directory: ", "Dizin: ") + assetValidationDir_;
        if (assetValidationManaged_)
            lines << t("Import manifest size/SHA-256 check: ", "Aktarma bildirimi boyut/SHA-256 denetimi: ")
                     + (assetHashResult_.isEmpty() ? t("passed", "başarılı") : assetHashResult_);
        if (summary.parsed) {
            lines << t("Decoded assets: ", "Çözülen varlıklar: ") + number(summary.assets)
                     + t(" — loaded ", " — yüklenen ") + number(summary.loaded)
                     + t(", unsupported ", ", desteklenmeyen ") + number(summary.unsupported)
                     + t(", malformed ", ", bozuk ") + number(summary.malformed);
            lines << t("Original file manifest: ", "Özgün dosya bildirimi: ")
                     + (summary.manifestFound
                        ? number(summary.verifiedFiles) + " / " + number(summary.expectedFiles) + t(" verified", " doğrulandı")
                        : t("not found (hashes not checked)", "bulunamadı (özetler denetlenmedi)"))
                     + t(", missing ", ", eksik ") + number(summary.missing)
                     + t(", size mismatches ", ", boyut uyuşmazlığı ") + number(summary.sizeMismatches)
                     + t(", hash mismatches ", ", özet uyuşmazlığı ") + number(summary.hashMismatches);
            if (!summary.manifestReason.isEmpty()) lines << summary.manifestReason;
            if (!summary.problems.isEmpty()) lines << t("First problems:", "İlk sorunlar:") << summary.problems;
            if (code == 0 && !summary.passed) lines << t("Inconsistent: exit status 0 with a failing report.", "Tutarsız: başarısız rapor ile çıkış durumu 0.");
            if (code != 0 && summary.passed) lines << t("Inconsistent: passing report with a non-zero exit status.", "Tutarsız: başarılı rapor ile sıfır olmayan çıkış durumu.");
        } else if (startError.isEmpty()) {
            lines << t("No valid --validate-assets JSON report on standard output.", "Standart çıktıda geçerli --validate-assets JSON raporu yok.");
        }
        if (!summary.parsed || code != 0) {
            QStringList errors = QString::fromUtf8(assetValidationError_).split('\n', Qt::SkipEmptyParts);
            if (!errors.isEmpty()) lines << t("Validator stderr (last lines):", "Doğrulayıcı stderr (son satırlar):") << errors.mid(std::max<qsizetype>(0, errors.size() - 12));
        }
        const QString report = lines.join('\n');
        validationReport_->setPlainText(report);
        append(lines.first() + " — " + lines.at(1));
        setProperty("assetValidationRunning", false);
        setProperty("assetValidationPassed", passed);
        setProperty("assetValidationExitCode", startError.isEmpty() && status == QProcess::NormalExit ? QVariant(code) : QVariant());
        setProperty("assetValidationReport", report);
        setBusy(false);
    }
    QStringList previousImports() const {
        QStringList result;
        const QString base = config_.value("managed_root").toString() + "/assets";
        for (const auto &info : QDir(base).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::Reversed))
            if (QFileInfo(info.absoluteFilePath() + "/asset-manifest.json").isFile()) result << info.absoluteFilePath();
        return result;
    }
    void detectInstallations(const QStringList &roots) {
        if (busy_) return;
        setBusy(true); setProperty("detectionRunning", true);
        detectStatus_->setText(t("Searching for existing installations…", "Mevcut kurulumlar aranıyor…"));
        detection_.setFuture(QtConcurrent::run([roots] { return detectOriginalInstallations(roots); }));
    }
    void detectionFinished() {
        const QStringList found = detection_.result();
        const QStringList imports = previousImports();
        QStringList lines;
        for (const auto &path : found) lines << t("Original installation: ", "Özgün kurulum: ") + path;
        for (const auto &path : imports) lines << t("Previous managed import: ", "Önceki yönetilen aktarma: ") + path;
        for (const auto &line : lines) append(line);
        if (!found.isEmpty() && !QFileInfo(originalDirectory_->text().trimmed()).isDir()) {
            sourceKind_->setCurrentIndex(sourceKind_->findData("directory"));
            originalDirectory_->setText(found.first());
        }
        detectStatus_->setText(found.isEmpty() && imports.isEmpty()
            ? t("No existing installation found in the usual locations. Choose the installer or directory manually.",
                "Olağan konumlarda mevcut kurulum bulunamadı. Kurulum dosyasını veya dizini elle seçin.")
            : t("Found %1 original installation(s) and %2 previous import(s); see the operation log.",
                "%1 özgün kurulum ve %2 önceki aktarma bulundu; işlem günlüğüne bakın.")
                .arg(found.size()).arg(imports.size()));
        setProperty("detectedInstallations", found);
        setProperty("detectionRunning", false);
        setBusy(false);
    }
    void refreshLogs() {
        const QString selected = logFiles_->currentData().toString();
        logFiles_->blockSignals(true);
        logFiles_->clear();
        for (const auto &path : launcherLogFiles())
            logFiles_->addItem(QFileInfo(path).fileName() + "  (" + QLocale().formattedDataSize(QFileInfo(path).size()) + ")", path);
        const int index = logFiles_->findData(selected);
        logFiles_->setCurrentIndex(index >= 0 ? index : 0);
        logFiles_->blockSignals(false);
        showSelectedLog();
    }
    void showSelectedLog() {
        const QString path = logFiles_->currentData().toString();
        logView_->setPlainText(path.isEmpty() ? t("No log files yet. Logs appear after the launcher runs an operation or launches the game.",
                                                  "Henüz günlük dosyası yok. Günlükler başlatıcı bir işlem yaptığında veya oyunu başlattığında oluşur.")
                                              : readLogTail(path));
        logView_->moveCursor(QTextCursor::End);
    }
    void syncResolutionPreset() {
        const QString current = QString::number(width_->value()) + "x" + QString::number(height_->value());
        const int index = resolution_->findData(current);
        resolution_->blockSignals(true);
        resolution_->setCurrentIndex(index >= 0 ? index : 0);
        resolution_->blockSignals(false);
    }
    bool writeUpdaterConfig(QString &path) {
        path = QFileInfo(configPath()).absolutePath() + "/updater.json";
        QJsonObject updater{{"repository", config_.value("repository")}, {"trusted_key", config_.value("trusted_key")},
                            {"install_root", config_.value("install_root")}, {"channel", config_.value("channel")}};
        const QString error = saveJson(path, updater);
        if (!error.isEmpty()) { failure(error, quietUpdate_); return false; }
        return true;
    }
    void updateErrorLine(const QByteArray &line) {
        const auto document = QJsonDocument::fromJson(line);
        const auto object = document.object();
        const QString event = object.value("event").toString();
        const bool transfers = updateAction_ == "--download" || updateAction_ == "--install" || updateAction_ == "--install-enhanced";
        if (transfers && event == "download_progress") {
            const auto receivedValue = object.value("received_bytes"), totalValue = object.value("total_bytes");
            const qint64 received = receivedValue.toInteger(-1), total = totalValue.toInteger(-1);
            // The core package is at most 512 MiB, the Enhanced pack package at most 1 GiB.
            if (object.size() != 3 || !receivedValue.isDouble() || !totalValue.isDouble()
                || received < 0 || total <= 0 || total > 1024LL * 1024 * 1024 || received > total
                || receivedValue.toDouble() != double(received) || totalValue.toDouble() != double(total)
                || (downloadTotal_ >= 0 && (total != downloadTotal_ || received < downloadReceived_))) {
                append(t("Invalid updater progress ignored.", "Geçersiz güncelleyici ilerlemesi yok sayıldı."));
                return;
            }
            downloadReceived_ = received; downloadTotal_ = total;
            const QString text = t("Downloading: ", "İndiriliyor: ") + QString::number(received) + " / " + QString::number(total) + t(" bytes", " bayt");
            progress_->setRange(0, int(total));
            progress_->setValue(int(received));
            progress_->setFormat(text); progress_->setTextVisible(true);
            progress_->setAccessibleName(t("Signed package download progress", "İmzalı paket indirme ilerlemesi"));
            progress_->setAccessibleDescription(text);
            return;
        }
        if (transfers && event == "update_stage") {
            const QString stage = object.value("stage").toString();
            QString text;
            if (object.size() == 2 && stage == "enhanced") {
                // A second transfer (the Enhanced packs) follows with its own total.
                downloadReceived_ = downloadTotal_ = -1;
                text = t("Installing the signed Enhanced UI and world texture packs…",
                         "İmzalı geliştirilmiş arayüz ve dünya doku paketleri yükleniyor…");
            }
            if (object.size() == 2 && stage == "verify") text = t("Verifying signed package and files…", "İmzalı paket ve dosyalar doğrulanıyor…");
            if (object.size() == 2 && stage == "extract") text = t("Extracting verified native package…", "Doğrulanmış yerel paket çıkarılıyor…");
            if (object.size() == 2 && stage == "preserve") text = t("Preserving authenticated native version…", "Kimliği doğrulanmış yerel sürüm saklanıyor…");
            if (!text.isEmpty()) {
                progress_->setRange(0, 0); progress_->setFormat(text); progress_->setTextVisible(true);
                progress_->setAccessibleName(t("Updater verification stage", "Güncelleyici doğrulama aşaması"));
                progress_->setAccessibleDescription(text); append(text);
                return;
            }
        }
        if (!line.isEmpty()) append(QString::fromUtf8(line));
    }
    void consumeUpdateError(bool finished = false) {
        const QByteArray bytes = updateProcess_.readAllStandardError();
        for (const char byte : bytes) {
            if (byte == '\n') {
                if (!oversizedUpdateLine_) updateErrorLine(updateErrorLine_);
                updateErrorLine_.clear(); oversizedUpdateLine_ = false;
            } else if (!oversizedUpdateLine_) {
                if (updateErrorLine_.size() < 4096) updateErrorLine_.append(byte);
                else {
                    append(QString::fromUtf8(updateErrorLine_) + t(" [stderr line truncated]", " [stderr satırı kısaltıldı]"));
                    updateErrorLine_.clear(); oversizedUpdateLine_ = true;
                }
            }
        }
        if (finished) {
            if (!oversizedUpdateLine_ && !updateErrorLine_.isEmpty()) updateErrorLine(updateErrorLine_);
            updateErrorLine_.clear(); oversizedUpdateLine_ = false;
        }
    }
    void runUpdate(const QString &action, bool quiet = false) {
        if (busy_ || !saveSettings(!quiet)) return;
        quietUpdate_ = quiet;
        if (config_.value("repository").toString().isEmpty() || config_.value("trusted_key").toString().isEmpty()) {
            failure(t("Updates are unconfigured: set your real owner/repository and pinned Ed25519 PEM public key in Settings. No release URL or trust key is assumed.",
                      "Güncellemeler yapılandırılmadı: Ayarlar'da gerçek sahip/depo ve sabitlenmiş Ed25519 PEM açık anahtarını girin. Yayın adresi veya güven anahtarı varsayılmaz."), quiet); return;
        }
        // The launcher's own configured updater, never one found through the managed tree: it authenticates
        // current and its signed installation itself before touching any pack (--install-enhanced).
        const QString executable = config_.value("updater").toString();
        if (!isNativeElf(executable)) { failure(t("Native c4-updater ELF is missing or incompatible.", "Yerel c4-updater ELF eksik veya uyumsuz."), quiet); return; }
        QString path;
        if (!writeUpdaterConfig(path)) return;
        updateAction_ = action; updateOutput_.clear(); updateErrorLine_.clear();
        oversizedUpdateLine_ = false; downloadReceived_ = downloadTotal_ = -1;
        // Package and pack downloads run in the background: Play stays available (without packs the game
        // simply keeps the original art until they are installed).
        backgroundDownload_ = action == "--download" || action == "--install-enhanced";
        if (backgroundDownload_) {
            const QString root = config_.value("install_root").toString();
            downloadCurrent_ = QFileInfo(root + "/current").canonicalFilePath();
            downloadPrevious_ = QFileInfo(root + "/previous").canonicalFilePath();
        }
        setBusy(true);
        if (backgroundDownload_) {
            progress_->setRange(0, 0); progress_->setValue(0);
            progress_->setAccessibleDescription(t("Waiting for authenticated package download.", "Kimliği doğrulanmış paket indirmesi bekleniyor."));
        }
        append(t("Updater operation: ", "Güncelleyici işlemi: ") + action);
        updateProcess_.setProgram(executable);
        updateProcess_.setProcessEnvironment(nativeEnvironment(executable));
        QStringList arguments{"--config", path, action};
        if (action != "--rollback" && action != "--verify-current" && !offlineRelease_->text().trimmed().isEmpty())
            arguments << "--release-dir" << offlineRelease_->text().trimmed();
        updateProcess_.setArguments(arguments);
        updateProcess_.start();
    }
    void updateFinished(int code, QProcess::ExitStatus status) {
        updateOutput_ += updateProcess_.readAllStandardOutput();
        consumeUpdateError(true);
        backgroundDownload_ = false;
        setBusy(property("nativeRunning").toBool());
        if (updateAction_ == "--install-enhanced") syncPacks();
        QTimer::singleShot(0, this, [this] { continueStartup(); });
        if (cancelled_) { append(t("Updater cancelled; consult operation log for activation status.", "Güncelleyici iptal edildi; etkinleştirme durumunu işlem günlüğünden inceleyin.")); refreshStatus(); return; }
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(updateOutput_, &error);
        const auto object = document.object();
        if (code != 0 || status != QProcess::NormalExit || error.error != QJsonParseError::NoError || !document.isObject() || object.contains("error")) {
            failure(object.value("error").toString(t("Updater failed or returned invalid JSON.", "Güncelleyici başarısız veya geçersiz JSON döndürdü.")), quietUpdate_); return;
        }
        append(QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
        if (updateAction_ == "--install-enhanced") {
            const QString state = object.value("enhanced").toString();
            if (!object.value("version").isString() || (state != "none" && state != "verified" && state != "installed")) {
                failure(t("Updater pack response is missing required fields.", "Güncelleyici paket yanıtında gerekli alanlar eksik."), quietUpdate_); return;
            }
            append(state == "none" ? t("This version ships no Enhanced packs.", "Bu sürüm geliştirilmiş paket içermiyor.")
                   : state == "verified" ? t("Enhanced packs verified: every file matches the signed release.",
                                             "Geliştirilmiş paketler doğrulandı: her dosya imzalı yayınla eşleşiyor.")
                   : t("Enhanced packs installed and verified against the signed release.",
                       "Geliştirilmiş paketler yüklendi ve imzalı yayına göre doğrulandı."));
            return;
        }
        if (updateAction_ == "--verify-current") {
            const QString installed = QFileInfo(object.value("install_path").toString()).canonicalFilePath();
            const QString current = QFileInfo(config_.value("install_root").toString() + "/current").canonicalFilePath();
            if (!object.value("verified").toBool() || !object.value("version").isString() ||
                installed.isEmpty() || installed != current) {
                failure(t("Updater did not authenticate the active launcher version.",
                          "Güncelleyici etkin başlatıcı sürümünü doğrulamadı.")); return;
            }
            launchVerifiedLauncher(installed);
            return;
        }
        if (updateAction_ == "--check") {
            if (!object.value("update_available").isBool() || !object.value("version").isString() || !object.value("notes").isString()) {
                failure(t("Updater check response is missing required fields.", "Güncelleme yanıtında gerekli alanlar eksik."), quietUpdate_); return;
            }
            notes_->setPlainText(t("Release: ", "Yayın: ") + object.value("version").toString() + "\n" + object.value("release").toString() + "\n\n" + object.value("notes").toString());
            const bool available = object.value("update_available").toBool();
            if (!available) append(t("No newer signed release found.", "Daha yeni imzalı yayın bulunamadı."));
            if (available && config_.value("auto_install").toBool()) QTimer::singleShot(0, this, [this] {
                if (!busy_ && config_.value("auto_install").toBool()) runUpdate("--install", true);
            });
            else if (available && config_.value("background_downloads").toBool()) QTimer::singleShot(0, this, [this] {
                if (!busy_ && !config_.value("auto_install").toBool() && config_.value("background_downloads").toBool()) runUpdate("--download", true);
            });
            else if (available && config_.value("notify_updates").toBool() && property("integrationRoot").toString().isEmpty()) QMessageBox::information(this, t("Native update available", "Yerel güncelleme mevcut"),
                t("A signed native release is available. See Updates for notes and install when ready.",
                  "İmzalı yerel yayın mevcut. Notlar için Güncellemeler'e bakın ve hazır olduğunuzda yükleyin."));
        } else if (updateAction_ == "--download") {
            const QString version = object.value("version").toString();
            const QString versions = QFileInfo(config_.value("install_root").toString() + "/versions").canonicalFilePath();
            const QString path = object.value("download_path").toString();
            const QString candidate = QFileInfo(path).canonicalFilePath();
            if (object.size() != 4 || !object.value("version").isString() || version.isEmpty()
                || version == "." || version == ".." || version.contains('/') || version.contains('\\')
                || !object.value("download_path").isString() || !object.value("downloaded").isBool()
                || !object.value("downloaded").toBool() || !object.value("already_downloaded").isBool()
                || versions.isEmpty() || candidate != versions + "/" + version || path != candidate
                || QFileInfo(candidate).isSymLink()
                || QFileInfo(config_.value("install_root").toString() + "/current").canonicalFilePath() != downloadCurrent_
                || QFileInfo(config_.value("install_root").toString() + "/previous").canonicalFilePath() != downloadPrevious_
                || !isNativeElf(candidate + "/bin/citroen-c4-robot")
                || !isNativeElf(candidate + "/bin/c4-launcher") || !isNativeElf(candidate + "/bin/c4-updater")) {
                failure(t("Updater download response did not identify a complete immutable native candidate.",
                          "Güncelleyici indirme yanıtı eksiksiz değişmez yerel adayı tanımlamadı."), quietUpdate_); return;
            }
            const QString ready = t("Signed native release ready to install: ", "İmzalı yerel yayın yüklemeye hazır: ") + version
                + t(". Download did not activate it; current version and history are unchanged.",
                    ". İndirme etkinleştirmedi; geçerli sürüm ve geçmiş değişmedi.");
            append(ready); refreshStatus();
            if (config_.value("notify_updates").toBool() && property("integrationRoot").toString().isEmpty())
                QMessageBox::information(this, t("Native download ready", "Yerel indirme hazır"), ready);
        } else {
            if (!object.value("version").isString() || !object.value("install_path").isString()) {
                failure(t("Updater activation response is missing required fields.", "Güncelleyici etkinleştirme yanıtında alanlar eksik."), quietUpdate_); return;
            }
            const QString installed = QFileInfo(object.value("install_path").toString()).canonicalFilePath();
            const QString current = QFileInfo(config_.value("install_root").toString() + "/current").canonicalFilePath();
            if (installed.isEmpty() || installed != current ||
                !isNativeElf(installed + "/bin/c4-launcher") || !isNativeElf(installed + "/bin/c4-updater")) {
                failure(t("Activated release is missing its native launcher/updater or differs from current.",
                          "Etkin yayın yerel başlatıcı/güncelleyici içermiyor veya geçerli sürümden farklı.")); return;
            }
            const QString version = object.value("version").toString();
            record(updateAction_, version);
            updater_->setText(installed + "/bin/c4-updater");
            game_->setText(installed + "/bin/citroen-c4-robot");
            // The updater kept runtime.conf loadable by VERSION; show what it moved before anything saves again.
            const QString moved = runtimeConfSwitchMessage(object.value("runtime_conf").toObject(), version, turkish_);
            if (c4::legacy_runtime_conf_reader(version.toStdString())) runtimeControls_->setOlderRelease(version);
            else { runtimeControls_->setOlderRelease({}); runtimeControls_->reload(); }
            if (!moved.isEmpty()) {
                append(moved);
                if (property("integrationRoot").toString().isEmpty())
                    QMessageBox::information(this, t("Settings kept", "Ayarlar saklandı"), moved);
            }
            if (!runtimeControls_->olderReleaseLock().isEmpty()) append(runtimeControls_->olderReleaseLock());
            if (!saveSettings()) return;
            if (property("integrationRoot").toString().isEmpty())
                QTimer::singleShot(0, this, [this] { if (!busy_) probeGraphics(); });
            append(t("Activation complete. New launches use the managed version; running processes, settings and original assets are preserved.",
                     "Etkinleştirme tamamlandı. Yeni başlatmalar yönetilen sürümü kullanır; çalışan süreçler, ayarlar ve özgün varlıklar korunur."));
        }
    }
    void restartLauncher() { runUpdate("--verify-current"); }
    void launchVerifiedLauncher(const QString &activated) {
        const QString root = config_.value("install_root").toString();
        const QString versions = QFileInfo(root + "/versions").canonicalFilePath();
        const QString executable = activated + "/bin/c4-launcher";
        if (versions.isEmpty() || !activated.startsWith(versions + "/") || !isNativeElf(executable)) {
            failure(t("Install a verified managed native release before restarting its launcher.",
                      "Başlatıcıyı yeniden başlatmadan önce doğrulanmış yönetilen yerel yayın yükleyin.")); return;
        }
        // Signature, inventory, modes and hashes were just reverified by the native updater.
        // Relaunch the immutable versioned path, never the old AppImage mount or current symlink.
        const QString integrationRoot = property("integrationRoot").toString();
        if (!integrationRoot.isEmpty()) {
            setBusy(true); setProperty("restartRunning", true);
            restartProcess_.setProgram(executable);
            restartProcess_.setProcessEnvironment(nativeEnvironment(executable));
            restartProcess_.setArguments({"--integration-restart", integrationRoot});
            restartProcess_.setWorkingDirectory(activated);
            restartProcess_.start();
        } else {
            QProcess process;
            process.setProgram(executable); process.setWorkingDirectory(activated);
            process.setProcessEnvironment(nativeEnvironment(executable));
            if (!process.startDetached()) failure(process.errorString());
            else QCoreApplication::quit();
        }
    }
    static std::filesystem::path localPath(const QString &path) { return QFile::encodeName(path).toStdString(); }
    static QString displayPath(const std::filesystem::path &path) { return QFile::decodeName(path.c_str()); }
    static QString raceTime(c4::physics::Var ticks) {
        std::string text;
        c4::game::source_time_text(text, ticks, "");
        return QString::fromStdString(text);
    }
    QString colourName(int colour) const {
        // c4_texture_rengi order from C4.wdl:16.
        static constexpr std::array<std::array<const char *, 2>, 10> names{{
            {"Grey", "Gri"}, {"Red", "Kırmızı"}, {"Ash", "Kül"}, {"Gold", "Altın"}, {"Blue", "Mavi"},
            {"Camel", "Devetüyü"}, {"Green", "Yeşil"}, {"White", "Beyaz"}, {"Black", "Siyah"}, {"Turquoise", "Turkuaz"}}};
        return colour >= 0 && colour < 10 ? t(names[colour][0], names[colour][1]) : QString("—");
    }
    QString ghostModeName(int mode) const {
        if (mode == 0) return t("No ghost", "İstemiyorum");
        if (mode == 1) return t("This PC's best", "Bilgisayarımdaki 1.");
        return t("Server's best", "Sunucudaki 1.");
    }
    QString selectedGhost() const {
        const int row = ghostTable_->currentRow();
        const auto *item = row >= 0 ? ghostTable_->item(row, 0) : nullptr;
        return item ? item->data(Qt::UserRole).toString() : QString();
    }
    void refreshGhosts() {
        ghostTable_->setRowCount(0);
        c4::game::GhostLibrary library;
        try { library = c4::game::list_ghost_library(); }
        catch (const std::exception &error) { library.errors.emplace_back(error.what()); }
        std::map<std::string, const c4::game::LibraryGhost *> byFile;
        bool activeListed = false;
        for (const auto &ghost : library.ghosts) {
            byFile[ghost.path.filename().string()] = &ghost;
            activeListed = activeListed || ghost.active;
        }
        auto addRow = [this](const QStringList &cells, const QString &path) {
            const int row = ghostTable_->rowCount();
            ghostTable_->insertRow(row);
            for (int column = 0; column < cells.size(); ++column) {
                auto *item = new QTableWidgetItem(cells[column]);
                item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                if (column == 0) item->setData(Qt::UserRole, path);
                ghostTable_->setItem(row, column, item);
            }
        };
        auto entries = library.board.entries;
        std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) { return a.time.raw < b.time.raw; });
        int rank = 0;
        for (const auto &entry : entries) {
            const auto found = entry.ghost.empty() ? byFile.end() : byFile.find(entry.ghost);
            const bool kept = found != byFile.end();
            addRow({QString::number(++rank), raceTime(entry.time),
                    QDateTime::fromSecsSinceEpoch(entry.finished_unix).toString("yyyy-MM-dd HH:mm"),
                    QString::fromStdString(entry.name), colourName(entry.color), ghostModeName(entry.ghost_mode),
                    kept ? t("Race #", "Yarış #") + QString::number(entry.id) : t("Not kept", "Saklanmadı"),
                    kept && found->second->active ? QString::fromUtf8("✓") : QString()},
                   kept ? displayPath(found->second->path) : QString());
        }
        for (const auto &ghost : library.ghosts) {
            if (!ghost.shipped) continue;
            // An offline copy shipped inside C4.wrs, never presented as a live or current ranking.
            addRow({"—", raceTime(ghost.record_ticks), "—", QString::fromStdString(ghost.name), "—", "—",
                    t("Historical server #1 (offline copy shipped with the game)", "Geçmiş sunucu 1. (oyunla gelen çevrimdışı kopya)"),
                    ghost.active ? QString::fromUtf8("✓") : QString()},
                   displayPath(ghost.path));
        }
        for (const auto &ghost : library.ghosts) {
            if (!ghost.imported) continue;
            addRow({"—", raceTime(ghost.record_ticks),
                    QFileInfo(displayPath(ghost.path)).lastModified().toString("yyyy-MM-dd HH:mm"),
                    QString::fromStdString(ghost.name), "—", "—",
                    t("Imported ", "Aktarılmış ") + displayPath(ghost.path.filename()),
                    ghost.active ? QString::fromUtf8("✓") : QString()},
                   displayPath(ghost.path));
        }
        if (library.active && !activeListed) {
            QString path;
            try { path = displayPath(c4::game::local_ghost_path()); } catch (const std::exception &) {}
            addRow({"—", raceTime(library.active->record_ticks), "—", QString::fromStdString(library.active->name),
                    "—", "—", t("Current bhlt.rc4", "Geçerli bhlt.rc4"), QString::fromUtf8("✓")}, path);
        }
        ghostStatus_->setText(library.active
            ? t("Active local ghost (raced with “BİLGİSAYARIMDAKİ 1.”): ", "Etkin yerel hayalet araba (“BİLGİSAYARIMDAKİ 1.” ile yarışılır): ")
              + QString::fromStdString(library.active->name) + " — " + raceTime(library.active->record_ticks)
            : t("No readable local ghost yet: finish a race or choose one below.",
                "Henüz okunabilir yerel hayalet araba yok: bir yarışı bitirin veya aşağıdan birini seçin."));
        QStringList errors;
        for (const auto &error : library.errors) errors << QString::fromStdString(error);
        ghostErrors_->setText(errors.isEmpty() ? QString()
            : t("Unreadable records (kept unchanged, not deleted):\n", "Okunamayan kayıtlar (değiştirilmeden saklandı, silinmedi):\n") + errors.join('\n'));
        ghostErrors_->setVisible(!errors.isEmpty());
    }
    bool activateGhost(const QString &path, bool interactive) {
        try {
            const auto bytes = c4::game::validated_ghost_bytes(localPath(path));
            const auto chosen = c4::game::parse_ghost(bytes);
            const auto active = c4::game::local_ghost_path();
            const auto current = c4::game::read_local_file(active, c4::game::ghost_max_bytes);
            if (interactive && current && *current != bytes) {
                QString text = t("Race this ghost next?\nNew: ", "Sonraki yarışta bu hayalete karşı yarışılsın mı?\nYeni: ")
                    + QString::fromStdString(chosen.name) + " — " + raceTime(chosen.record_ticks);
                std::optional<c4::game::GhostTrack> previous;
                try { previous = c4::game::parse_ghost(*current); } catch (const std::exception &) {}
                text += t("\nCurrent: ", "\nGeçerli: ") + (previous
                    ? QString::fromStdString(previous->name) + " — " + raceTime(previous->record_ticks)
                    : t("unreadable file", "okunamayan dosya"));
                if (previous && previous->record_ticks < chosen.record_ticks)
                    text += t("\n\nThe current ghost is faster. Until you beat the new ghost, a finish only replaces it when it is faster than the new one.",
                              "\n\nGeçerli hayalet araba daha hızlı. Yeni hayalet arabayı geçene kadar bir yarış yalnızca yeni olandan hızlıysa onun yerine geçer.");
                text += t("\nThe current file is kept as bhlt.rc4.bak.", "\nGeçerli dosya bhlt.rc4.bak olarak saklanır.");
                if (QMessageBox::question(this, t("Replace local ghost", "Yerel hayalet arabayı değiştir"), text) != QMessageBox::Yes) return false;
            }
            c4::game::activate_ghost(localPath(path));
            append(t("Local ghost for the next race: ", "Sonraki yarışın yerel hayalet arabası: ")
                   + QString::fromStdString(chosen.name) + " — " + raceTime(chosen.record_ticks));
            refreshGhosts();
            return true;
        } catch (const std::exception &error) {
            failure(t("Ghost not activated: ", "Hayalet araba etkinleştirilmedi: ") + QString::fromUtf8(error.what()), !interactive);
            refreshGhosts();
            return false;
        }
    }
    bool exportGhost(const QString &path, const QString &destination, bool interactive) {
        try {
            c4::game::export_ghost(localPath(path), localPath(destination));
            append(t("Ghost exported in original bhlt.rc4 format: ", "Hayalet araba özgün bhlt.rc4 biçiminde dışa aktarıldı: ") + destination);
            return true;
        } catch (const std::exception &error) {
            failure(t("Ghost not exported: ", "Hayalet araba dışa aktarılmadı: ") + QString::fromUtf8(error.what()), !interactive);
            return false;
        }
    }
    bool importGhost(const QString &file, bool interactive) {
        try {
            const auto stored = c4::game::import_ghost(localPath(file));
            append(t("Ghost added to the list (the active ghost is unchanged): ", "Hayalet araba listeye eklendi (etkin hayalet araba değişmedi): ")
                   + displayPath(stored));
            refreshGhosts();
            return true;
        } catch (const std::exception &error) {
            failure(t("Ghost not imported: ", "Hayalet araba içe aktarılmadı: ") + QString::fromUtf8(error.what()), !interactive);
            return false;
        }
    }
    QString assetRoot() const {
        QString directory = config_.value("assets").toString();
        if (directory.isEmpty()) directory = originalDirectory_->text().trimmed();
        if (!directory.isEmpty() && !QFileInfo::exists(directory + "/C4.wrs") && QFileInfo::exists(directory + "/app/C4.wrs"))
            directory += "/app";
        return directory;
    }
    bool addShippedServerGhost(bool interactive, QString root = {}) {
        if (root.isEmpty()) root = assetRoot();
        if (root.isEmpty()) {
            failure(t("Import your original game files first: the ghost is read from your own C4.wrs.",
                      "Önce özgün oyun dosyalarınızı aktarın: hayalet araba kendi C4.wrs dosyanızdan okunur."), !interactive);
            return false;
        }
        try {
            const auto stored = c4::game::import_shipped_server_ghost(localPath(root));
            append(t("Historical server #1 ghost added from your C4.wrs (offline copy; the active ghost is unchanged): ",
                     "Geçmiş sunucu 1. hayalet arabası C4.wrs dosyanızdan eklendi (çevrimdışı kopya; etkin hayalet araba değişmedi): ")
                   + displayPath(stored));
            refreshGhosts();
            return true;
        } catch (const std::exception &error) {
            failure(t("Historical server ghost not added: ", "Geçmiş sunucu hayalet arabası eklenmedi: ") + QString::fromUtf8(error.what()), !interactive);
            return false;
        }
    }
    void createGhostPage() {
        QVBoxLayout *p;
        ghostPage_ = page(t("Ghosts and records", "Hayaletler ve rekorlar"), p);
        p->addWidget(label(t("The original game kept one best-time ghost on this PC (bhlt.rc4) and ranked players on the C4 Robot server, which is no longer online; online rankings are not recreated. This native port adds an offline local leaderboard of every finished race and keeps the ghosts of your 20 newest races plus your best.",
                            "Özgün oyun bu bilgisayarda tek bir en iyi zaman hayalet arabası (bhlt.rc4) saklıyor ve oyuncuları artık çevrimiçi olmayan C4 Robot sunucusunda sıralıyordu; çevrimiçi sıralamalar yeniden oluşturulmaz. Bu yerel sürüm, biten her yarışın çevrimdışı yerel skor listesini ekler ve en yeni 20 yarışınızın ve en iyi yarışınızın hayalet arabalarını saklar.")));
        ghostStatus_ = label(""); ghostStatus_->setStyleSheet("color:#f2c66d;"); p->addWidget(ghostStatus_);
        ghostTable_ = new QTableWidget(0, 8);
        ghostTable_->setObjectName("ghostRecords");
        ghostTable_->setAccessibleName(t("Local leaderboard and ghost list", "Yerel skor listesi ve hayalet araba listesi"));
        ghostTable_->setHorizontalHeaderLabels({t("Rank", "Sıra"), t("Time", "Süre"), t("Date", "Tarih"), t("Player", "Oyuncu"),
            t("Car colour", "Araç rengi"), t("Ghost choice", "Hayalet seçimi"), t("Ghost", "Hayalet"), t("Active", "Etkin")});
        ghostTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
        ghostTable_->setSelectionMode(QAbstractItemView::SingleSelection);
        ghostTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        ghostTable_->verticalHeader()->hide();
        ghostTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        ghostTable_->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
        ghostTable_->setStyleSheet("QTableWidget {background:#10151c;gridline-color:#364150;} QHeaderView::section {background:#222a35;padding:5px;border:0;}");
        p->addWidget(ghostTable_, 1);
        auto *actions = new QHBoxLayout; p->addLayout(actions);
        button(t("Race this ghost next", "Sonraki yarışta bu hayalete karşı yarış"), actions, [this] {
            const QString path = selectedGhost();
            if (path.isEmpty()) failure(t("Select a row that has a kept ghost.", "Saklanmış hayalet arabası olan bir satır seçin."));
            else activateGhost(path, true);
        });
        button(t("Export ghost…", "Hayaleti dışa aktar…"), actions, [this] {
            const QString path = selectedGhost();
            if (path.isEmpty()) { failure(t("Select a row that has a kept ghost.", "Saklanmış hayalet arabası olan bir satır seçin.")); return; }
            const QString destination = QFileDialog::getSaveFileName(this, t("Export ghost", "Hayaleti dışa aktar"),
                QDir::homePath() + "/bhlt.rc4", t("C4 Robot ghost (*.rc4)", "C4 Robot hayalet araba (*.rc4)"));
            if (!destination.isEmpty()) exportGhost(path, destination, true);
        });
        button(t("Import ghost…", "Hayalet içe aktar…"), actions, [this] {
            const QString file = QFileDialog::getOpenFileName(this, t("Import ghost", "Hayalet içe aktar"), QDir::homePath(),
                t("C4 Robot ghost (*.rc4);;All files (*)", "C4 Robot hayalet araba (*.rc4);;Tüm dosyalar (*)"));
            if (!file.isEmpty()) importGhost(file, true);
        });
        auto *more = new QHBoxLayout; p->addLayout(more);
        button(t("Add historical server #1 ghost…", "Geçmiş sunucu 1. hayaletini ekle…"), more, [this] {
            if (QMessageBox::question(this, t("Historical server #1 ghost", "Geçmiş sunucu 1. hayalet arabası"),
                    t("Your original game files contain a copy of the online server's best ghost as it was when the game shipped (C4.wrs::twhlt.rc4). The server is gone: this is an offline copy, not a current ranking. Add it to the list? Your active ghost does not change.",
                      "Özgün oyun dosyalarınız, oyun yayımlandığında çevrimiçi sunucudaki en iyi hayalet arabanın bir kopyasını içerir (C4.wrs::twhlt.rc4). Sunucu artık yok: bu güncel bir sıralama değil, çevrimdışı bir kopyadır. Listeye eklensin mi? Etkin hayalet arabanız değişmez."))
                == QMessageBox::Yes) addShippedServerGhost(true);
        });
        button(t("Refresh", "Yenile"), actions, [this] { refreshGhosts(); });
        button(t("Open records folder", "Kayıt klasörünü aç"), more, [this] {
            try {
                const auto directory = c4::game::local_data_directory();
                std::filesystem::create_directories(directory);
                if (!QDesktopServices::openUrl(QUrl::fromLocalFile(displayPath(directory))))
                    failure(t("No file manager could open the records folder.", "Kayıt klasörünü açabilecek dosya yöneticisi yok."));
            } catch (const std::exception &error) { failure(QString::fromUtf8(error.what())); }
        });
        more->addStretch();
        ghostErrors_ = label(""); ghostErrors_->setStyleSheet("color:#ff8a7a;"); ghostErrors_->hide(); p->addWidget(ghostErrors_);
        p->addWidget(label(t("Importing only adds a ghost to this list; it never replaces your active ghost. “Race this ghost next” asks before replacing it and keeps the previous file as bhlt.rc4.bak. Exports use the original bhlt.rc4 format and are checked by decoding them again. In the game, a finish faster than the active ghost replaces it, as in the original.",
                            "İçe aktarma hayalet arabayı yalnızca bu listeye ekler; etkin hayalet arabanızın yerine asla geçmez. “Sonraki yarışta bu hayalete karşı yarış” değiştirmeden önce sorar ve önceki dosyayı bhlt.rc4.bak olarak saklar. Dışa aktarmalar özgün bhlt.rc4 biçimini kullanır ve yeniden çözülerek denetlenir. Oyunda etkin hayalet arabadan hızlı bir yarış, özgün oyundaki gibi onun yerine geçer.")));
        refreshGhosts();
    }
    void createUi() {
        setWindowTitle(t("Citroën C4 Robot • Native Launcher", "Citroën C4 Robot • Yerel Başlatıcı"));
        resize(1050, 790);
        auto *central = new QWidget;
        auto *layout = new QVBoxLayout(central);
        layout->setContentsMargins(18, 16, 18, 16);
        auto *heading = label(t("C4 ROBOT  /  NATIVE LINUX", "C4 ROBOT  /  YEREL LINUX"));
        heading->setStyleSheet("font-size: 23px; font-weight: 600; color: #f2c66d; padding: 6px;");
        layout->addWidget(heading);
        tabs_ = new QTabWidget;
        tabs_->setAccessibleName(t("Launcher sections", "Başlatıcı bölümleri"));
        layout->addWidget(tabs_, 1);
        QVBoxLayout *p;
        page(t("Home", "Ana Sayfa"), p);
        artwork_ = new QLabel;
        artwork_->setAccessibleName(t("Locally imported original C4 Robot title artwork", "Yerel aktarılmış özgün C4 Robot başlık görseli"));
        artwork_->setMaximumHeight(130); artwork_->hide(); p->addWidget(artwork_);
        p->addWidget(label(t("Native reconstruction — original menus and game runtime; compatibility verification is in progress.",
                            "Yerel yeniden oluşturma — özgün menüler ve oyun uygulaması; uyumluluk doğrulaması sürüyor.")));
        p->addWidget(label(t("Import your own installer or original installation directory locally and launch the native Linux game. Neither the original Windows executable, Windows DLLs nor Wine are used at runtime. Original assets are never packaged in native updates.",
                            "Kendi kurulum dosyanızı veya özgün kurulum dizininizi yerel olarak aktarın ve yerel Linux oyununu başlatın. Özgün Windows uygulaması, Windows DLL'leri ve Wine çalışma sırasında kullanılmaz. Özgün varlıklar yerel güncellemelere eklenmez.")));
        assetStatus_ = label(""); p->addWidget(assetStatus_);
        setupGuide_ = label(t("First-time setup: 1) open Installation and choose your original installer or original installation directory (or press “Detect existing installation”); 2) press “Import and validate”; 3) optionally press “Validate assets” for a full native decode report; 4) check Graphics; 5) press Launch.",
                              "İlk kurulum: 1) Kurulum sekmesini açın ve özgün kurulum dosyanızı veya özgün kurulum dizininizi seçin (ya da “Mevcut kurulumu algıla” düğmesine basın); 2) “Aktar ve doğrula” düğmesine basın; 3) tam yerel çözümleme raporu için isteğe bağlı olarak “Varlıkları doğrula” düğmesine basın; 4) Grafikler sekmesini denetleyin; 5) “Yerel oyunu başlat” düğmesine basın."));
        setupGuide_->setAccessibleName(t("First-time setup steps", "İlk kurulum adımları"));
        setupGuide_->setStyleSheet("border:1px solid #866627; padding:8px;");
        p->addWidget(setupGuide_);
        versionStatus_ = label(""); p->addWidget(versionStatus_);
        launch_ = button(t("Launch native game", "Yerel oyunu başlat"), p, [this] { launchGame(); });
        launch_->setMinimumHeight(48);
        p->addStretch();
        page(t("Installation", "Kurulum"), p);
        p->addWidget(label(t("Choose your original installer or original application directory, not the managed destination. Import and repair copy into a fresh versioned directory; original catalog and hash/tree checks must succeed before activation. Originals and previous active assets are preserved.",
                            "Yönetilen hedefi değil, özgün kurulum dosyanızı veya uygulama dizininizi seçin. Aktarma ve onarım yeni sürümlü dizine kopyalar; etkinleştirme için özgün katalog ile özet/dizin denetimleri başarılı olmalıdır. Özgün kaynak ve önceki etkin varlıklar korunur.")));
        auto *form = new QFormLayout; p->addLayout(form);
        sourceKind_ = new QComboBox;
        sourceKind_->addItem(t("Original installer", "Özgün kurulum dosyası"), "installer");
        sourceKind_->addItem(t("Original installation directory", "Özgün kurulum dizini"), "directory");
        sourceKind_->setObjectName("importSource");
        sourceKind_->setAccessibleName(t("Import source", "Aktarma kaynağı"));
        sourceKind_->setCurrentIndex(config_.value("source_kind").toString() == "directory" ? 1 : 0);
        form->addRow(t("Import source", "Aktarma kaynağı"), sourceKind_);
        installer_ = pathField(form, t("Original installer", "Özgün kurulum dosyası"), config_.value("installer").toString(), false, "Installer (*.exe);;All files (*)");
        originalDirectory_ = pathField(form, t("Original installation application directory", "Özgün kurulum uygulama dizini"),
                                       config_.value("source_directory").toString(), true);
        originalDirectory_->setObjectName("originalDirectory");
        originalDirectory_->setToolTip(t("Read-only original source containing C4_Robot.exe and game resources, or its parent containing app/. No native asset manifest is required.",
                                        "C4_Robot.exe ve oyun kaynaklarını içeren salt okunur özgün kaynak veya app/ içeren üst dizini. Yerel varlık bildirimi gerekmez."));
        const auto sourceChanged = [this] {
            const bool directory = sourceKind_->currentData().toString() == "directory";
            installer_->setEnabled(!directory);
            originalDirectory_->setEnabled(directory);
        };
        connect(sourceKind_, &QComboBox::currentIndexChanged, this, sourceChanged);
        sourceChanged();
        managedRoot_ = pathField(form, t("Managed asset root", "Yönetilen varlık kökü"), config_.value("managed_root").toString(), true);
        shortcut_ = checkbox(form, t("Create user application-menu shortcut after validated import", "Doğrulanmış aktarma sonrası kullanıcı menüsü kısayolu oluştur"), "shortcut");
        auto *imports = new QHBoxLayout; p->addLayout(imports);
        import_ = button(t("Import and validate", "Aktar ve doğrula"), imports, [this] { importAssets(); });
        repair_ = button(t("Repair via fresh import", "Yeni aktarma ile onar"), imports, [this] { importAssets(); });
        auto *checks = new QHBoxLayout; p->addLayout(checks);
        validate_ = button(t("Validate assets", "Varlıkları doğrula"), checks, [this] { validateAssetsAction(); });
        validate_->setToolTip(t("Runs the native game's --validate-assets on the active asset directory (or the selected original directory when nothing is imported yet) and shows its real report.",
                                "Yerel oyunun --validate-assets denetimini etkin varlık dizininde (henüz aktarma yoksa seçili özgün dizinde) çalıştırır ve gerçek raporunu gösterir."));
        detect_ = button(t("Detect existing installation", "Mevcut kurulumu algıla"), checks, [this] { detectInstallations(defaultDetectionRoots()); });
        detect_->setToolTip(t("Searches ~/.wine/drive_c, ~/Games, Bottles, ~/Downloads and ~/Desktop for C4_Robot.exe with C4.wrs, and lists previous managed imports.",
                              "~/.wine/drive_c, ~/Games, Bottles, ~/Downloads ve ~/Desktop içinde C4.wrs ile birlikte C4_Robot.exe arar ve önceki yönetilen aktarmaları listeler."));
        detectStatus_ = label(""); p->addWidget(detectStatus_);
        validationReport_ = new QPlainTextEdit; validationReport_->setReadOnly(true);
        validationReport_->setAccessibleName(t("Asset validation report", "Varlık doğrulama raporu"));
        validationReport_->setPlaceholderText(t("No validation run yet. Results come only from the native validator's real report and exit status.",
                                                "Henüz doğrulama yapılmadı. Sonuçlar yalnızca yerel doğrulayıcının gerçek raporu ve çıkış durumundan gelir."));
        p->addWidget(validationReport_, 1);
        p->addWidget(label(t("Release packages include the native extractor, Python runtime and original-file checksum catalog. Only installer input needs innoextract. Directory input validates the supported original catalog without claiming installer provenance. Hash progress is indeterminate, not an invented percentage. Original assets remain local.",
                            "Yayın paketleri yerel çıkarıcı, Python ve özgün dosya özet kataloğunu içerir. Yalnızca kurulum dosyası innoextract gerektirir. Dizin kaynağı kurulum dosyası kökeni iddia etmeden desteklenen özgün kataloğu doğrular. Özet ilerlemesi belirsizdir; uydurma yüzde gösterilmez. Özgün varlıklar yerel kalır.")));
        p->addStretch();
        page(t("Graphics", "Grafikler"), p);
        auto *graphicsScroll = new QScrollArea;
        graphicsScroll->setWidgetResizable(true);
        auto *graphicsContent = new QWidget;
        auto *graphicsLayout = new QVBoxLayout(graphicsContent);
        graphicsScroll->setWidget(graphicsContent);
        p->addWidget(graphicsScroll);
        p = graphicsLayout;
        form = new QFormLayout; p->addLayout(form);
        qualityControls_ = std::make_unique<QualityControls>(*form, config_, turkish_, [this] {
            if (qualityControls_ && game_ && probeGraphics_) probeGraphics();
        });
        resolution_ = new QComboBox;
        resolution_->setObjectName("resolutionPreset");
        resolution_->setAccessibleName(t("Resolution preset", "Çözünürlük ön ayarı"));
        resolution_->addItem(t("Custom", "Özel"), QString());
        {
            QStringList modes;
            for (const auto *screen : QGuiApplication::screens()) {
                const QSize size = screen->size() * screen->devicePixelRatio();
                const QString mode = QString::number(size.width()) + "x" + QString::number(size.height());
                if (!modes.contains(mode)) { modes << mode; resolution_->addItem(mode + t(" (display)", " (ekran)"), mode); }
            }
            for (const auto *mode : {"800x600", "1024x768", "1280x720", "1366x768", "1600x900", "1920x1080", "2560x1440", "3840x2160"})
                if (!modes.contains(mode)) { modes << mode; resolution_->addItem(mode, QString::fromLatin1(mode)); }
        }
        form->addRow(t("Resolution preset", "Çözünürlük ön ayarı"), resolution_);
        width_ = number(form, t("Window width", "Pencere genişliği"), "width", 320, 7680);
        height_ = number(form, t("Window height", "Pencere yüksekliği"), "height", 240, 4320);
        connect(resolution_, &QComboBox::currentIndexChanged, this, [this] {
            const auto parts = resolution_->currentData().toString().split('x');
            if (parts.size() != 2) return;
            width_->setValue(parts[0].toInt()); height_->setValue(parts[1].toInt());
        });
        connect(width_, &QSpinBox::valueChanged, this, [this] { syncResolutionPreset(); });
        connect(height_, &QSpinBox::valueChanged, this, [this] { syncResolutionPreset(); });
        syncResolutionPreset();
        fullscreen_ = checkbox(form, t("Fullscreen", "Tam ekran"), "fullscreen");
        runtimeControls_ = std::make_unique<RuntimeControls>(*form, turkish_);
        connect(fullscreen_, &QCheckBox::toggled, this, [this](bool on) { runtimeControls_->setFullscreen(on); });
        runtimeControls_->setFullscreen(fullscreen_->isChecked());
        vsync_ = checkbox(form, t("VSync (driver/context permitting)", "VSync (sürücü/bağlam izin verirse)"), "vsync");
        limit_ = number(form, t("Frame limit (0 = unlimited)", "Kare sınırı (0 = sınırsız)"), "frame_limit", 0, 1000);
        p->addWidget(label(t("Reported GPU capabilities do NOT mean a renderer is implemented. Qt reports current screen geometry/refresh only, not an exhaustive display-mode list. OpenGL probe availability is not a game-renderer test.",
                            "Bildirilen GPU yetenekleri çizicinin uygulandığı anlamına GELMEZ. Qt yalnızca geçerli ekran boyutu ve yenilemeyi bildirir; tüm ekran kiplerini listelemez. OpenGL yoklaması oyun çizicisi testi değildir.")));
        hardware_ = new QPlainTextEdit; hardware_->setReadOnly(true); hardware_->setAccessibleName(t("Actual hardware capability report", "Gerçek donanım yetenek raporu")); p->addWidget(hardware_, 1);
        button(t("Refresh actual hardware report", "Gerçek donanım raporunu yenile"), p, [this] {
            hardware_->setPlainText(QString::fromUtf8(QJsonDocument(probeHardware()).toJson()));
        });
        probeGraphics_ = button(t("Probe native graphics pipelines", "Yerel grafik işleme hatlarını yokla"), p, [this] { probeGraphics(); });
        page(t("Updates", "Güncellemeler"), p);
        p->addWidget(label(t("Native project files only. Signed manifest verification, package hashes and safe versioned activation are enforced by c4-updater. No repository or signing key is trusted by default. Configure them in Settings.",
                            "Yalnızca yerel proje dosyaları. İmzalı bildirim doğrulaması, paket özetleri ve güvenli sürümlü etkinleştirme c4-updater tarafından uygulanır. Varsayılan güvenilen depo veya anahtar yoktur. Ayarlar'da yapılandırın.")));
        auto *updates = new QHBoxLayout; p->addLayout(updates);
        check_ = button(t("Check signed release", "İmzalı yayını denetle"), updates, [this] { runUpdate("--check"); });
        downloadUpdate_ = button(t("Download signed update", "İmzalı güncellemeyi indir"), updates, [this] { runUpdate("--download"); });
        installUpdate_ = button(t("Install signed update", "İmzalı güncellemeyi yükle"), updates, [this] { runUpdate("--install"); });
        rollback_ = button(t("Rollback native version", "Yerel sürümü geri al"), updates, [this] { runUpdate("--rollback"); });
        repairPacks_ = button(t("Verify and repair Enhanced packs", "Geliştirilmiş paketleri doğrula ve onar"), p,
                              [this] { runUpdate("--install-enhanced"); });
        repairPacks_->setObjectName("repairEnhancedPacks");
        repairPacks_->setToolTip(t("Checks the active updater-managed version's AI-restored UI and world texture packs against its signed release and downloads missing or damaged files.",
                                   "Etkin, güncelleyiciyle yönetilen sürümün yapay zekâyla onarılmış arayüz ve dünya doku paketlerini imzalı yayınına göre denetler; eksik veya bozuk dosyaları indirir."));
        restart_ = button(t("Restart activated launcher", "Etkin başlatıcıyı yeniden başlat"), p, [this] { restartLauncher(); });
        notes_ = new QPlainTextEdit; notes_->setReadOnly(true); notes_->setAccessibleName(t("Release notes", "Sürüm notları"));
        notes_->setPlaceholderText(t("Release notes appear only after a successful real signed release check.", "Sürüm notları yalnızca gerçek imzalı yayın denetimi sonrası görünür.")); p->addWidget(notes_, 1);
        history_ = new QPlainTextEdit; history_->setReadOnly(true); history_->setAccessibleName(t("Update history and installed versions", "Güncelleme geçmişi ve yüklü sürümler")); p->addWidget(history_, 1);
        page(t("Settings", "Ayarlar"), p);
        form = new QFormLayout; p->addLayout(form);
        game_ = pathField(form, t("Native game ELF", "Yerel oyun ELF dosyası"), config_.value("executable").toString());
        connect(game_, &QLineEdit::textChanged, this, [this] { invalidateGraphics(); syncPacks(); });
        preferManaged_ = checkbox(form, t("Prefer activated managed native version", "Etkin yönetilen yerel sürümü tercih et"), "prefer_managed");
        connect(preferManaged_, &QCheckBox::toggled, this, [this] { invalidateGraphics(); syncPacks(); });
        updater_ = pathField(form, t("Native updater ELF", "Yerel güncelleyici ELF dosyası"), config_.value("updater").toString());
        repository_ = new QLineEdit(config_.value("repository").toString());
        repository_->setAccessibleName(t("Release repository owner/repo", "Yayın deposu sahip/depo"));
        form->addRow(t("Release repository (owner/repo)", "Yayın deposu (sahip/depo)"), repository_);
        key_ = pathField(form, t("Pinned Ed25519 public PEM key", "Sabitlenmiş Ed25519 PEM açık anahtarı"), config_.value("trusted_key").toString());
        updateRoot_ = pathField(form, t("Native versioned install root", "Yerel sürümlü kurulum kökü"), config_.value("install_root").toString(), true);
        connect(updateRoot_, &QLineEdit::textChanged, this, [this] { syncPacks(); });
        offlineRelease_ = pathField(form, t("Offline signed release directory", "Çevrimdışı imzalı yayın dizini"),
                                   config_.value("offline_release").toString(), true);
        form->addRow(label(t("Optional offline release uses the same pinned signature, hashes and safe updater activation as HTTPS releases. Leave empty for GitHub.",
                             "Çevrimdışı yayın HTTPS ile aynı sabitlenmiş imza, özet ve güvenli etkinleştirmeyi kullanır. GitHub için boş bırakın.")));
        channel_ = new QComboBox; channel_->addItem(t("Stable", "Kararlı"), "stable"); channel_->addItem(t("Experimental", "Deneysel"), "experimental");
        channel_->setCurrentIndex(config_.value("channel").toString() == "experimental" ? 1 : 0);
        channel_->setAccessibleName(t("Release channel", "Yayın kanalı")); form->addRow(t("Release channel", "Yayın kanalı"), channel_);
        language_ = new QComboBox; language_->addItem("English", "en"); language_->addItem("Türkçe", "tr"); language_->setCurrentIndex(turkish_ ? 1 : 0);
        language_->setAccessibleName(t("Launcher language", "Başlatıcı dili")); form->addRow(t("Launcher language (after restart)", "Başlatıcı dili (yeniden başlatma sonrası)"), language_);
        startup_ = checkbox(form, t("Check updates at startup", "Başlangıçta güncellemeleri denetle"), "startup_check");
        background_ = checkbox(form, t("Check in background every hour while launcher runs", "Başlatıcı açıkken arka planda saatte bir denetle"), "background_check");
        downloads_ = checkbox(form, t("Download available signed updates in background without installing", "Mevcut imzalı güncellemeleri yüklemeden arka planda indir"), "background_downloads");
        notify_ = checkbox(form, t("Notify when signed update is available", "İmzalı güncelleme mevcutken bildir"), "notify_updates");
        automatic_ = checkbox(form, t("Automatically install verified native updates", "Doğrulanmış yerel güncellemeleri otomatik yükle"), "auto_install");
        extraArguments_ = new QLineEdit(config_.value("extra_arguments").toString());
        extraArguments_->setObjectName("extraArguments");
        extraArguments_->setAccessibleName(t("Extra game launch arguments", "Ek oyun başlatma bağımsız değişkenleri"));
        extraArguments_->setPlaceholderText(t("e.g. --audio off   (quoted like a shell; appended after launcher options)",
                                              "örn. --audio off   (kabuk gibi tırnaklanır; başlatıcı seçeneklerinden sonra eklenir)"));
        form->addRow(t("Extra game launch arguments", "Ek oyun başlatma bağımsız değişkenleri"), extraArguments_);
        p->addWidget(label(t("English/Turkish launcher translations. Original Turkish help is confirmed; original English game content is not verified. Settings are separate atomic XDG JSON. No setting enables unimplemented gameplay or rendering.",
                            "İngilizce/Türkçe başlatıcı çevirileri. Özgün Türkçe yardım doğrulandı; özgün İngilizce oyun içeriği doğrulanmadı. Ayarlar ayrı atomik XDG JSON'dur. Hiçbir ayar uygulanmamış oynanış veya çizimi etkinleştirmez.")));
        p->addStretch();
        gamePage_ = page(t("Game", "Oyun"), p);
        {
            auto *scroll = new QScrollArea;
            scroll->setWidgetResizable(true);
            auto *content = new QWidget;
            auto *contentLayout = new QVBoxLayout(content);
            scroll->setWidget(content);
            p->addWidget(scroll);
            form = new QFormLayout; contentLayout->addLayout(form);
            runtimeControls_->addGameControls(*form);
            contentLayout->addStretch();
        }
        const QString restoredSettings = runtimeControls_->restoreNewerSettings();
        runtimeControls_->reload();
        syncPacks();
        createGhostPage();
        page(t("Logs", "Günlükler"), p);
        logDirectory_ = label(t("Log directory: ", "Günlük dizini: ") + launcherLogDirectory()
            + t("\ngame-*.log: output of each game launch (newest 20 kept). launcher.log: this launcher's operation log.",
                "\ngame-*.log: her oyun başlatmasının çıktısı (en yeni 20 tanesi saklanır). launcher.log: bu başlatıcının işlem günlüğü."));
        p->addWidget(logDirectory_);
        auto *logRow = new QHBoxLayout; p->addLayout(logRow);
        logFiles_ = new QComboBox; logFiles_->setObjectName("logFiles");
        logFiles_->setAccessibleName(t("Log file", "Günlük dosyası"));
        logRow->addWidget(logFiles_, 1);
        connect(logFiles_, &QComboBox::currentIndexChanged, this, [this] { showSelectedLog(); });
        button(t("Refresh logs", "Günlükleri yenile"), logRow, [this] { refreshLogs(); });
        button(t("Open log folder", "Günlük klasörünü aç"), logRow, [this] {
            QDir().mkpath(launcherLogDirectory());
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(launcherLogDirectory())))
                failure(t("No file manager could open the log folder.", "Günlük klasörünü açabilecek dosya yöneticisi yok."));
        });
        logView_ = new QPlainTextEdit; logView_->setReadOnly(true);
        logView_->setLineWrapMode(QPlainTextEdit::NoWrap);
        logView_->setAccessibleName(t("Log contents", "Günlük içeriği"));
        p->addWidget(logView_, 1);
        connect(tabs_, &QTabWidget::currentChanged, this, [this, logs = tabs_->widget(tabs_->count() - 1)](int index) {
            if (tabs_->widget(index) == logs) refreshLogs();
            if (tabs_->widget(index) == ghostPage_) refreshGhosts();
        });
        auto *controls = new QHBoxLayout;
        layout->addLayout(controls);
        save_ = button(t("Save settings", "Ayarları kaydet"), controls, [this] {
            if (saveSettings()) append(t("Settings saved. Language changes apply after restart.", "Ayarlar kaydedildi. Dil değişiklikleri yeniden başlatma sonrası uygulanır."));
        });
        cancel_ = button(t("Cancel operation", "İşlemi iptal et"), controls, [this] {
            cancelled_ = true;
            if (importProcess_.state() != QProcess::NotRunning) importProcess_.terminate();
            if (updateProcess_.state() != QProcess::NotRunning) updateProcess_.terminate();
            if (nativeProcess_.state() != QProcess::NotRunning) nativeProcess_.terminate();
            if (restartProcess_.state() != QProcess::NotRunning) restartProcess_.terminate();
            if (graphicsProcess_.state() != QProcess::NotRunning) graphicsProcess_.terminate();
            if (assetValidationProcess_.state() != QProcess::NotRunning) assetValidationProcess_.terminate();
            append(t("Cancellation requested. Validation may finish reading, but activation is suppressed.",
                     "İptal istendi. Doğrulama okumayı tamamlayabilir, ancak etkinleştirme engellenir."));
        });
        cancel_->setEnabled(false);
        progress_ = new QProgressBar; progress_->setRange(0, 1); progress_->setValue(0); progress_->setTextVisible(false);
        progress_->setAccessibleName(t("Operation busy indicator", "İşlem meşgul göstergesi")); controls->addWidget(progress_, 1);
        log_ = new QPlainTextEdit; log_->setReadOnly(true); log_->setMaximumBlockCount(2000); log_->setMaximumHeight(140);
        log_->setAccessibleName(t("Real operation log", "Gerçek işlem günlüğü")); layout->addWidget(log_);
        if (!restoredSettings.isEmpty()) append(restoredSettings);
        setCentralWidget(central);
        setStyleSheet("QMainWindow,QWidget {background:#171c24;color:#e8edf4;} "
                      "QTabWidget::pane {border:1px solid #364150;} QTabBar::tab {padding:11px 18px;background:#222a35;} "
                      "QTabBar::tab:selected {background:#364150;color:#f2c66d;} "
                      "QLineEdit,QSpinBox,QComboBox,QPlainTextEdit {background:#10151c;border:1px solid #455363;padding:5px;selection-background-color:#866627;} "
                      "QPushButton {background:#344252;border:1px solid #586b80;border-radius:4px;padding:8px 14px;} "
                      "QPushButton:hover {background:#455b72;} QPushButton:focus {border:2px solid #f2c66d;} "
                      "QWidget:disabled {color:#8593a3;} QCheckBox {spacing:8px;} "
                      "QProgressBar {background:#10151c;border:1px solid #455363;height:12px;} QProgressBar::chunk {background:#f2c66d;}");
        refreshStatus();
    }
protected:
    void closeEvent(QCloseEvent *event) override {
        if (busy_) {
            QMessageBox::information(this, t("Operation running", "İşlem sürüyor"),
                t("Cancel the operation and wait for it to finish before closing.", "Kapatmadan önce işlemi iptal edin ve bitmesini bekleyin."));
            event->ignore();
        } else event->accept();
    }
public:
    ~Launcher() override {
        graphicsTimeout_.stop(); backgroundTimer_.stop();
        disconnect(&validation_, nullptr, this, nullptr);
        disconnect(&assetHashCheck_, nullptr, this, nullptr);
        disconnect(&detection_, nullptr, this, nullptr);
        for (auto *process : {&importProcess_, &updateProcess_, &nativeProcess_, &restartProcess_, &graphicsProcess_, &assetValidationProcess_})
            disconnect(process, nullptr, this, nullptr);
        if (assetValidationProcess_.state() != QProcess::NotRunning) {
            assetValidationProcess_.kill(); assetValidationProcess_.waitForFinished(3000);
        }
        assetHashCheck_.waitForFinished(); detection_.waitForFinished();
    }
    explicit Launcher(bool smoke = false) {
        readConfig(); turkish_ = config_.value("language").toString() == "tr";
        createUi();
        if (!loadError_.isEmpty()) append(loadError_);
        importProcess_.setProcessChannelMode(QProcess::MergedChannels);
        connect(&importProcess_, &QProcess::readyReadStandardOutput, this, [this] {
            const auto output = importProcess_.readAllStandardOutput();
            if (!output.isEmpty()) setProperty("importPhase", "output");
            append(QString::fromUtf8(output));
        });
        connect(&importProcess_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) { setProperty("importRunning", false); setProperty("importPhase", "idle"); setBusy(false); failure(importProcess_.errorString()); }
        });
        connect(&importProcess_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus status) {
            append(QString::fromUtf8(importProcess_.readAllStandardOutput()));
            setProperty("importRunning", false); setProperty("importPhase", "idle");
            if (cancelled_ || code != 0 || status != QProcess::NormalExit) {
                setBusy(false);
                failure(t("Import failed or was cancelled. Previous assets are unchanged. Any incomplete staged directory is not activated.",
                          "Aktarma başarısız veya iptal edildi. Önceki varlıklar değişmedi. Eksik hazırlık dizini etkinleştirilmez.")); return;
            }
            append(t("Source acquisition complete. Verifying every manifest size/hash and tree completeness…",
                     "Kaynak alma tamamlandı. Her bildirim boyutu/özeti ve dizin bütünlüğü doğrulanıyor…"));
            setProperty("importPhase", "validating");
            validateAsync(stagedAssets_, [this] {
                QJsonObject next = config_; next["assets"] = stagedAssets_;
                const QString error = writeConfig(next);
                setBusy(false);
                setProperty("importPhase", "idle");
                if (!error.isEmpty()) { failure(error); return; }
                config_ = next;
                showValidatedArtwork(stagedAssets_);
                append(t("Assets validated and atomically activated. Previous directories preserved.",
                         "Varlıklar doğrulandı ve atomik etkinleştirildi. Önceki dizinler korundu."));
                refreshStatus(); if (shortcut_->isChecked()) makeShortcut();
            });
        });
        connect(&updateProcess_, &QProcess::readyReadStandardOutput, this, [this] {
            const QByteArray bytes = updateProcess_.readAllStandardOutput();
            if (updateOutput_.size() + bytes.size() > 8 * 1024 * 1024) {
                cancelled_ = true; updateProcess_.terminate(); append(t("Updater output exceeded safety limit.", "Güncelleyici çıktısı güvenlik sınırını aştı."));
            } else updateOutput_ += bytes;
        });
        connect(&updateProcess_, &QProcess::readyReadStandardError, this, [this] { consumeUpdateError(); });
        connect(&updateProcess_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                consumeUpdateError(true); backgroundDownload_ = false;
                setBusy(property("nativeRunning").toBool()); failure(updateProcess_.errorString(), quietUpdate_);
                QTimer::singleShot(0, this, [this] { continueStartup(); });
            }
        });
        connect(&updateProcess_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &Launcher::updateFinished);
        const auto observeChild = [this](QProcess &process, const char *running, const char *code, const char *normal) {
            connect(&process, &QProcess::readyReadStandardError, this, [this, &process] { append(QString::fromUtf8(process.readAllStandardError())); });
            connect(&process, &QProcess::errorOccurred, this, [this, &process, running](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) { setProperty(running, false); setBusy(false); failure(process.errorString()); }
            });
            connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                    [this, running, code, normal](int exitCode, QProcess::ExitStatus status) {
                setProperty(running, false); setProperty(code, exitCode);
                setProperty(normal, status == QProcess::NormalExit); setBusy(false);
                if (exitCode != 0 || status != QProcess::NormalExit)
                    failure(t("Native child failed; inspect the real operation log.", "Yerel alt süreç başarısız; gerçek işlem günlüğünü inceleyin."));
            });
        };
        observeChild(nativeProcess_, "nativeRunning", "nativeExitCode", "nativeNormalExit");
        observeChild(restartProcess_, "restartRunning", "restartExitCode", "restartNormalExit");
        graphicsTimeout_.setSingleShot(true);
        connect(&graphicsTimeout_, &QTimer::timeout, this, [this] {
            graphicsError_ = t("Native graphics initialization timed out.", "Yerel grafik başlatması zaman aşımına uğradı.");
            const unsigned generation = graphicsGeneration_;
            graphicsProcess_.terminate();
            QTimer::singleShot(3000, this, [this, generation] {
                if (graphicsGeneration_ == generation && graphicsProcess_.state() != QProcess::NotRunning) graphicsProcess_.kill();
            });
        });
        connect(&graphicsProcess_, &QProcess::readyReadStandardOutput, this, [this] {
            const auto bytes = graphicsProcess_.readAllStandardOutput();
            if (graphicsOutput_.size() + bytes.size() > 2 * 1024 * 1024) {
                graphicsError_ = t("Native graphics capability output exceeded 2 MiB.",
                                   "Yerel grafik yetenek çıktısı 2 MiB sınırını aştı.");
                graphicsProcess_.terminate();
            } else graphicsOutput_ += bytes;
        });
        connect(&graphicsProcess_, &QProcess::readyReadStandardError, this, [this] {
            append(QString::fromUtf8(graphicsProcess_.readAllStandardError()));
        });
        connect(&graphicsProcess_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                graphicsError_ = graphicsProcess_.errorString();
                graphicsProbeFinished(-1, QProcess::CrashExit);
            }
        });
        connect(&graphicsProcess_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &Launcher::graphicsProbeFinished);
        connect(&backgroundTimer_, &QTimer::timeout, this, [this] { if (!busy_) runUpdate("--check", true); });
        connect(&assetHashCheck_, &QFutureWatcher<QString>::finished, this, [this] {
            assetHashResult_ = assetHashCheck_.result();
            if (cancelled_) { assetValidationFinished(-1, QProcess::NormalExit); return; }
            assetValidationProcess_.start();
        });
        connect(&assetValidationProcess_, &QProcess::readyReadStandardOutput, this, [this] {
            const QByteArray bytes = assetValidationProcess_.readAllStandardOutput();
            if (assetValidationOutput_.size() + bytes.size() > MaxValidationReport) {
                assetValidationOverflow_ = true; assetValidationProcess_.terminate();
            } else assetValidationOutput_ += bytes;
        });
        connect(&assetValidationProcess_, &QProcess::readyReadStandardError, this, [this] {
            assetValidationError_ += assetValidationProcess_.readAllStandardError();
            if (assetValidationError_.size() > 256 * 1024) assetValidationError_ = assetValidationError_.right(128 * 1024);
        });
        connect(&assetValidationProcess_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) assetValidationFinished(-1, QProcess::CrashExit, assetValidationProcess_.errorString());
        });
        connect(&assetValidationProcess_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) { assetValidationFinished(code, status); });
        connect(&detection_, &QFutureWatcher<QStringList>::finished, this, [this] { detectionFinished(); });
        if (!smoke) {
            if (config_.value("assets").toString().isEmpty()) tabs_->setCurrentIndex(1);
            QTimer::singleShot(0, this, [this] { hardware_->setPlainText(QString::fromUtf8(QJsonDocument(probeHardware()).toJson())); });
            if (config_.value("background_check").toBool()) backgroundTimer_.start(60 * 60 * 1000);
            // No user choice for missing packs: the signed release lists them, so they are fetched like the rest of it.
            startupProbe_ = true;
            startupPackRepair_ = managedPacksMissing();
            pendingStartupCheck_ = config_.value("startup_check").toBool();
            QTimer::singleShot(200, this, [this] { continueStartup(); });
        }
    }
    void restartProof(const QString &root) {
        const auto loadedConfig = config_;
        const QString gameField = game_->text();
        const QString selectedGame = QFileInfo(nativeGame()).canonicalFilePath();
        const QString evidenceRoot = root + "/restarted-native";
        if (!QDir().mkpath(evidenceRoot) || !grab().save(root + "/restarted.png", "PNG")) {
            QCoreApplication::exit(1); return;
        }
        setProperty("integrationRoot", evidenceRoot);
        setProperty("integrationFrameCount", 150);
        connect(&nativeProcess_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this, root, loadedConfig, gameField, selectedGame](int code, QProcess::ExitStatus status) {
            const QJsonObject native{{"executable", property("nativeExecutable").toString()},
                {"normal_exit", status == QProcess::NormalExit}, {"exit_code", code},
                {"frames", property("nativeFrames").toInt()},
                {"diagnostics", property("nativeDiagnosticsPath").toString()},
                {"capture", property("nativeCapturePath").toString()}};
            const QString error = saveJson(root + "/restarted.json",
                {{"executable", QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath()},
                 {"loaded_config", loadedConfig}, {"config", config_}, {"game_field", gameField},
                 {"selected_game", selectedGame}, {"native", native}});
            QCoreApplication::exit(code == 0 && status == QProcess::NormalExit && error.isEmpty() ? 0 : 1);
        });
        auto *completion = new QTimer(this);
        connect(completion, &QTimer::timeout, this, [this, completion] {
            if (!property("operationError").toString().isEmpty() && !busy_) {
                completion->stop(); QCoreApplication::exit(1);
            }
        });
        completion->start(10);
        // Use the same restored Home button, ELF guard, validation and child dispatch as ordinary Play.
        launch_->click();
        if (!property("nativeRunning").toBool()) QCoreApplication::exit(1);
    }
    bool smoke(const QString &screenshot) {
        // Exercise actual controls, atomic config and translations without importing or contacting a server.
        for (int index = 0; index < tabs_->count(); ++index) { tabs_->setCurrentIndex(index); QApplication::processEvents(); }
        width_->setValue(1366); height_->setValue(768); limit_->setValue(75); vsync_->setChecked(false);
        if (!saveSettings(false)) return false;
        QFile file(configPath()); if (!file.open(QIODevice::ReadOnly)) return false;
        const auto saved = QJsonDocument::fromJson(file.readAll()).object();
        if (saved.value("width").toInt() != 1366 || saved.value("height").toInt() != 768 || saved.value("vsync").toBool(true) || saved.value("frame_limit").toInt() != 75) return false;
        const QString bundledGame = nativeBinary("citroen-c4-robot"), bundledUpdater = nativeBinary("c4-updater");
        if (!isNativeElf(bundledGame) || !isNativeElf(bundledUpdater) ||
            saved.contains("executable") || saved.contains("updater")) return false;
        QJsonObject legacy = saved;
        const QString obsolete = "/tmp/.mount_C4Obsolete-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + "/usr/bin/";
        legacy["executable"] = obsolete + "citroen-c4-robot"; legacy["updater"] = obsolete + "c4-updater";
        if (!saveJson(configPath(), legacy).isEmpty()) return false;
        Launcher migrated(true);
        if (migrated.game_->text() != bundledGame || migrated.updater_->text() != bundledUpdater ||
            migrated.nativeGame() != bundledGame || !migrated.saveSettings(false)) return false;
        QFile migratedFile(configPath());
        if (!migratedFile.open(QIODevice::ReadOnly)) return false;
        const auto migratedSaved = QJsonDocument::fromJson(migratedFile.readAll()).object();
        if (migratedSaved.contains("executable") || migratedSaved.contains("updater")) return false;
        const QString custom = QCoreApplication::applicationFilePath();
        legacy["executable"] = custom; legacy["updater"] = custom; legacy["prefer_managed"] = false;
        if (!saveJson(configPath(), legacy).isEmpty()) return false;
        Launcher customized(true);
        if (customized.nativeGame() != custom || customized.updater_->text() != custom ||
            !customized.saveSettings(false)) return false;
        QFile customFile(configPath());
        if (!customFile.open(QIODevice::ReadOnly)) return false;
        const auto customSaved = QJsonDocument::fromJson(customFile.readAll()).object();
        if (customSaved.value("executable").toString() != custom || customSaved.value("updater").toString() != custom) return false;
        for (const auto &refused : {obsolete + "custom-game", configPath()}) {
            legacy["executable"] = refused;
            if (!saveJson(configPath(), legacy).isEmpty()) return false;
            Launcher invalid(true);
            invalid.setProperty("integrationRoot", QFileInfo(configPath()).absolutePath());
            if (invalid.nativeGame() != refused) return false;
            invalid.launch_->click();
            if (invalid.property("operationError").toString().isEmpty() || invalid.property("nativeRunning").toBool() ||
                !invalid.property("nativeExecutable").toString().isEmpty()) return false;
        }
        if (!saveSettings(false)) return false;
        if (!isNativeElf(QCoreApplication::applicationFilePath()) || validateAssets(QFileInfo(configPath()).absolutePath()).isEmpty()) return false;
        QTemporaryDir fixture;
        if (!fixture.isValid()) return false;
        const QByteArray payload("native launcher smoke fixture\n");
        QFile payloadFile(fixture.path() + "/payload.bin");
        if (!payloadFile.open(QIODevice::WriteOnly) || payloadFile.write(payload) != payload.size()) return false;
        payloadFile.close();
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        const QJsonObject manifest{{"schema_version", 1}, {"installer_sha256", hash},
            {"installer_size", payload.size()}, {"inno_data_version", "synthetic-smoke-fixture"},
            {"files", QJsonArray{QJsonObject{{"path", "payload.bin"}, {"size", payload.size()}, {"sha256", hash}}}}};
        if (!saveJson(fixture.path() + "/asset-manifest.json", manifest).isEmpty() || !validateAssets(fixture.path()).isEmpty()) return false;
        if (!payloadFile.open(QIODevice::Append) || payloadFile.write("x", 1) != 1) return false;
        payloadFile.close();
        if (validateAssets(fixture.path()).isEmpty()) return false;
        if (!smokeAdditions()) return false;
        if (!smokeGhosts()) return false;
        if (!smokeRuntimeSettings()) return false;
        if (!smokePackRepair()) return false;
        hardware_->setPlainText(QString::fromUtf8(QJsonDocument(probeHardware()).toJson()));
        language_->setCurrentIndex(1); if (!saveSettings(false)) return false;
        Launcher translated(true);
        if (translated.tabs_->tabText(0) != QString::fromUtf8("Ana Sayfa") || translated.width_->value() != 1366) return false;
        tabs_->setCurrentIndex(0); QApplication::processEvents();
        if (!screenshot.isEmpty() && !grab().save(screenshot, "PNG")) return false;
        if (!screenshot.isEmpty()) {
            // One capture per section holding the launcher's newer controls (validation report, logs, arguments).
            QString base = screenshot;
            if (base.endsWith(".png", Qt::CaseInsensitive)) base.chop(4);
            for (int index = 1; index < tabs_->count(); ++index) {
                tabs_->setCurrentIndex(index); QApplication::processEvents();
                if (index == 4) extraArguments_->setFocus();
                if (index == 2)
                    for (QWidget *parent = resolution_; parent; parent = parent->parentWidget())
                        if (auto *scroll = qobject_cast<QScrollArea *>(parent)) scroll->ensureWidgetVisible(height_, 50, 200);
                QApplication::processEvents();
                const QString name = base + "-" + QString::number(index) + ".png";
                if (!grab().save(name, "PNG")) return false;
            }
            tabs_->setCurrentIndex(0);
            if (!translated.grab().save(base + "-tr.png", "PNG")) return false;
            translated.tabs_->setCurrentIndex(1); QApplication::processEvents();
            if (!translated.grab().save(base + "-tr-1.png", "PNG")) return false;
            translated.tabs_->setCurrentWidget(translated.ghostPage_); QApplication::processEvents();
            if (!translated.grab().save(base + "-tr-ghosts.png", "PNG")) return false;
            translated.tabs_->setCurrentWidget(translated.gamePage_); QApplication::processEvents();
            if (!translated.grab().save(base + "-tr-game.png", "PNG")) return false;
            translated.tabs_->setCurrentIndex(2); QApplication::processEvents();
            for (QWidget *parent = translated.fullscreen_; parent; parent = parent->parentWidget())
                if (auto *scroll = qobject_cast<QScrollArea *>(parent)) scroll->ensureWidgetVisible(translated.fullscreen_, 50, 300);
            QApplication::processEvents();
            if (!translated.grab().save(base + "-tr-2.png", "PNG")) return false;
        }
        return true;
    }
    bool waitUntil(const std::function<bool()> &done, int milliseconds) {
        QElapsedTimer timer; timer.start();
        while (!done()) {
            if (timer.elapsed() > milliseconds) return false;
            QEventLoop loop;
            QTimer::singleShot(20, &loop, &QEventLoop::quit);
            loop.exec();
        }
        return true;
    }
    bool smokeFail(const char *what) {
        std::fprintf(stderr, "launcher smoke: %s\n", what);
        return false;
    }
    bool smokeGhosts() {
        // Ghost list, export/import and activation against the smoke's private XDG data directory.
        using c4::physics::Var;
        auto track = [](const char *name, double ticks) {
            c4::game::GhostTrack value;
            value.name = name;
            value.record_ticks = Var::literal(ticks);
            value.records = {{Var{}, {}, {}, 0, Var{}, 0}, {Var::literal(ticks), {}, {}, 0, Var{}, 0}};
            return value;
        };
        QTemporaryDir outside;
        if (!outside.isValid()) return smokeFail("ghost temp dir");
        try {
            c4::game::record_finished_race(track("Smoke", 3000), 3, 1, 1700000000);
            c4::game::record_finished_race(track("Smoke", 2000), 0, 0, 1700000600);
        } catch (const std::exception &) { return smokeFail("ghost fixture races"); }
        tabs_->setCurrentWidget(ghostPage_); QApplication::processEvents();
        if (ghostTable_->rowCount() != 2 || ghostTable_->item(0, 1)->text() != "02:05.000") return smokeFail("ghost list");
        const QString best = ghostTable_->item(0, 0)->data(Qt::UserRole).toString();
        const QString exported = outside.path() + "/exported.rc4";
        if (best.isEmpty() || !exportGhost(best, exported, false)) return smokeFail("ghost export");
        QFile exportedFile(exported), bestFile(best);
        if (!exportedFile.open(QIODevice::ReadOnly) || !bestFile.open(QIODevice::ReadOnly) ||
            exportedFile.readAll() != bestFile.readAll()) return smokeFail("ghost export bytes");
        const QString bad = outside.path() + "/bad.rc4";
        QFile badFile(bad);
        if (!badFile.open(QIODevice::WriteOnly) || badFile.write("not a ghost~") <= 0) return smokeFail("bad ghost fixture");
        badFile.close();
        if (importGhost(bad, false) || ghostTable_->rowCount() != 2) return smokeFail("invalid ghost imported");
        setProperty("operationError", QVariant());
        const QString friendPath = outside.path() + "/friend.rc4";
        QFile friendFile(friendPath);
        const auto friendBytes = QByteArray::fromStdString(c4::game::serialize_ghost(track("Friend", 2500)));
        if (!friendFile.open(QIODevice::WriteOnly) || friendFile.write(friendBytes) != friendBytes.size()) return smokeFail("friend ghost fixture");
        friendFile.close();
        if (!importGhost(friendPath, false) || ghostTable_->rowCount() != 3) return smokeFail("ghost import");
        const QString imported = ghostTable_->item(2, 0)->data(Qt::UserRole).toString();
        if (!activateGhost(imported, false) || ghostTable_->item(2, 7)->text().isEmpty()) return smokeFail("ghost activation");
        QFile active(displayPath(c4::game::local_ghost_path()));
        if (!active.open(QIODevice::ReadOnly) || active.readAll() != friendBytes) return smokeFail("active ghost bytes");
        if (!activateGhost(best, false)) return smokeFail("ghost reactivation");
        QFile backup(displayPath(c4::game::local_ghost_backup_path()));
        if (!backup.open(QIODevice::ReadOnly) || backup.readAll() != friendBytes) return smokeFail("active ghost backup");
        // With real original files, the historical server #1 copy is listed but never made active.
        if (const QString assets = qEnvironmentVariable("C4_LAUNCHER_SMOKE_ASSETS"); !assets.isEmpty()) {
            if (!addShippedServerGhost(false, assets) || ghostTable_->rowCount() != 4 ||
                !ghostTable_->item(2, 6)->text().startsWith(t("Historical server #1", "Geçmiş sunucu 1.")) ||
                !ghostTable_->item(2, 7)->text().isEmpty() || ghostTable_->item(0, 7)->text().isEmpty())
                return smokeFail("historical server ghost");
        }
        ghostTable_->selectRow(0);
        return true;
    }
    // Automatic pack repair: a step that cannot start never stalls the startup chain; a running repair uses the
    // launcher's own updater (never one under the managed tree) in the background, so Play stays available.
    bool smokePackRepair() {
        QTemporaryDir work;
        const QString updater = QStandardPaths::findExecutable("true");
        if (!work.isValid() || !isNativeElf(updater)) return smokeFail("pack repair fixture");
        Launcher packs(true);
        packs.repository_->clear();
        packs.startupPackRepair_ = packs.pendingStartupCheck_ = true;
        packs.continueStartup();
        if (packs.startupPackRepair_ || packs.pendingStartupCheck_ || packs.busy_) return smokeFail("unstartable pack repair stalls startup");
        // A managed tree whose own updater must never be run before the trusted one authenticated it.
        const QString root = work.path() + "/root";
        QFile key(work.path() + "/key.pem");
        if (!QDir().mkpath(root + "/versions/9.9.9/bin") || !QFile::copy(updater, root + "/versions/9.9.9/bin/c4-updater")
            || !QFile::link("versions/9.9.9", root + "/current") || !key.open(QIODevice::WriteOnly)) return smokeFail("pack repair tree");
        key.close();
        packs.repository_->setText("owner/repo"); packs.key_->setText(key.fileName());
        packs.updateRoot_->setText(root); packs.updater_->setText(updater);
        packs.pendingStartupCheck_ = true;
        packs.runUpdate("--install-enhanced", true);
        if (packs.updateProcess_.program() != updater || packs.updateProcess_.arguments().value(2) != "--install-enhanced")
            return smokeFail("pack repair does not use the launcher's own updater");
        if (!packs.busy_ || !packs.backgroundDownload_ || !packs.launch_->isEnabled()) return smokeFail("pack repair blocks Play");
        if (!packs.updateProcess_.waitForFinished(10000)) return smokeFail("pack repair fixture hung");
        QApplication::processEvents();
        if (packs.pendingStartupCheck_ || packs.updateAction_ != "--check") return smokeFail("startup check does not follow pack repair");
        packs.updateProcess_.waitForFinished(10000);
        QApplication::processEvents();
        return true;
    }
    bool smokeRuntimeSettings() {
        // The game's runtime.conf (v2): launcher round-trips every key, edits only its own, matches v1 upgrade/refusal.
        const auto conf = c4::config_path();
        const QString confPath = QFile::decodeName(QByteArray::fromStdString(conf.native()));
        const auto readConf = [&] { QFile file(confPath); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); };
        const auto writeConf = [&](const QByteArray &bytes) {
            QDir().mkpath(QFileInfo(confPath).absolutePath());
            QSaveFile file(confPath);
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
        };
        QTemporaryDir work;
        if (!work.isValid() || !QDir().mkpath(work.path() + "/good") || !QDir().mkpath(work.path() + "/empty")
            || !QDir().mkpath(work.path() + "/world")) return smokeFail("runtime fixture dirs");
        const QString goodPack = work.path() + "/good", emptyPack = work.path() + "/empty", worldPack = work.path() + "/world";
        if (!saveJson(goodPack + "/manifest.json", {{"format", "c4-ui-pack"}, {"version", 1}, {"entries", QJsonArray{}}}).isEmpty()
            || !saveJson(worldPack + "/manifest.json", {{"format", "c4-ui-pack"}, {"version", 1}, {"kind", "world"},
                                                         {"entries", QJsonArray{}}}).isEmpty())
            return smokeFail("pack fixtures");
        // Canonical game-written expectation for SETTINGS (same writer the game uses).
        const auto canonical = [&](const c4::Settings &settings) {
            const auto path = std::filesystem::path(QFile::encodeName(work.path() + "/expected.conf").toStdString());
            try { c4::save_settings(path, settings); } catch (const std::exception &) { return QByteArray(); }
            QFile file(work.path() + "/expected.conf");
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        using namespace c4::rendering::quality;
        c4::Settings full;
        full.game_dir = "/games/c4 \"robot\""; full.renderer = "vulkan"; full.rt_effects = 5;
        full.width = 1920; full.height = 1080; full.fullscreen = true; full.vsync = false; full.frame_limit = 144;
        full.graphics.preset = Preset::Custom; full.graphics.backend_override = true;
        full.graphics.samples = 4u; full.graphics.post_aa = PostAA::Fxaa; full.graphics.ssao = true;
        full.graphics.shadows = ShadowQuality::High; full.graphics.pbr = true; full.graphics.internal_hdr = true;
        full.graphics.bloom = false; full.graphics.exposure_ev = 1.25f; full.graphics.tone_mapping = ToneMapping::Neutral;
        full.graphics.texture_filtering = TextureFiltering::Anisotropic; full.graphics.denoising = Denoising::High;
        full.graphics.material_overrides = {{"Body Paint", 0.25f, 0.5f, 0.125f}, {"glass", 0.1f, 0.2f, std::nullopt}};
        full.graphics.soft_particles = true; full.graphics.particle_glow = false;
        full.graphics.depth_of_field = true; full.graphics.sharpen = 35u; full.hud_layout = c4::HudLayout::Edges;
        full.graphics.fresnel_reflections = true; full.graphics.specular_aa = false; full.graphics.enhanced_water = true;
        full.graphics.rt_ray_budget = 4u; full.graphics.rt_resolution_scale = 75u;
        // Explicit zero selectors (cgm, atq) are written only because they are explicit; they must survive too.
        full.source_profile = {0, 1, 3, 0, 2, 1, 1}; full.source_cgm_explicit = true; full.source_atq_explicit = true;
        full.fullscreen_mode = c4::FullscreenMode::Exclusive; full.refresh_rate = 144; full.language = "tr";
        full.music_volume = 40; full.effects_volume = 70; full.gamepad = false; full.gamepad_deadzone = 30;
        full.vibration = true; full.frame_interpolation = c4::FrameInterpolation::On;
        full.ui_pack = QFile::encodeName(goodPack).toStdString(); full.ui_pack_mode = c4::PackMode::Off;
        full.key_bindings = {82, 81, 80, 79, 9, 22, 44, 6}; // custom: F transforms
        full.world_texture_pack = QFile::encodeName(worldPack).toStdString();
        full.world_texture_pack_enabled = c4::PackMode::On;
        const QByteArray fullBytes = canonical(full);
        if (fullBytes.isEmpty() || !writeConf(fullBytes)) return smokeFail("runtime full fixture");
        for (const char *key : {"fullscreen_mode", "refresh_rate", "language", "music_volume", "effects_volume", "gamepad ",
                                "gamepad_deadzone", "vibration", "frame_interpolation", "ui_pack ", "ui_pack_enabled", "ui_pack_mode",
                                "bind_transform", "material_override", "source_cgm", "source_atq", "exposure_ev", "world_texture_pack ",
                                "world_texture_pack_enabled", "soft_particles", "particle_glow", "hud_layout", "sharpen", "dof "})
            if (!fullBytes.contains(key)) return smokeFail("runtime fixture lacks a key");
        {
            Launcher loaded(true);
            auto &runtime = *loaded.runtimeControls_;
            if (!runtime.loadError().isEmpty() || !runtimeOwnedFieldsEqual(runtime.requested(), full))
                return smokeFail("runtime.conf values not shown");
            auto *controls = loaded.findChild<QComboBox *>("runtimeControlsPreset");
            if (!controls || controls->currentIndex() != 2) return smokeFail("custom key bindings not shown");
            // The launcher's --quality resets graphics, so every persisted graphics field it has no control for is
            // re-sent. Proof through the game's own parser: --quality plus those arguments rebuild them exactly.
            QString argumentsError;
            const QStringList forwarded = runtime.arguments(argumentsError);
            if (!argumentsError.isEmpty() || !forwarded.contains("--material-override") || !forwarded.contains("--fresnel-reflections"))
                return smokeFail("persisted graphics arguments");
            for (const char *owned : {"--msaa", "--post-aa", "--tone-map", "--denoising", "--exposure-ev"})
                if (forwarded.contains(owned)) return smokeFail("launcher-owned graphics argument forwarded twice");
            // --pbr stands in for the launcher's own Graphics arguments (material options build on PBR).
            std::vector<std::string> words{"c4-launcher-smoke", "--quality", "custom", "--pbr", "on"};
            for (const auto &word : forwarded) words.push_back(word.toStdString());
            std::vector<char *> argv;
            for (auto &word : words) argv.push_back(word.data());
            c4::Settings rebuilt;
            try { rebuilt = c4::parse_arguments(static_cast<int>(argv.size()), argv.data()).settings; }
            catch (const std::exception &error) {
                std::fprintf(stderr, "%s\n", error.what()); return smokeFail("game refuses forwarded graphics arguments");
            }
            c4::Settings unowned = full;
            auto &graphics = unowned.graphics;
            graphics.backend_override = false;
            graphics.samples.reset(); graphics.post_aa.reset(); graphics.ssao.reset(); graphics.shadows.reset();
            graphics.internal_hdr.reset(); graphics.bloom.reset(); graphics.exposure_ev.reset();
            graphics.tone_mapping.reset(); graphics.texture_filtering.reset(); graphics.denoising.reset();
            // Compare graphics only, through the game's writer.
            c4::Settings rebuiltOnly = full, expectedOnly = full;
            rebuiltOnly.graphics = rebuilt.graphics; expectedOnly.graphics = unowned.graphics;
            if (canonical(rebuiltOnly).isEmpty() || canonical(rebuiltOnly) != canonical(expectedOnly))
                return smokeFail("forwarded graphics arguments do not rebuild runtime.conf graphics");
            if (!loaded.saveSettings(false) || readConf() != fullBytes) return smokeFail("untouched runtime.conf rewritten");

            // A change made in the game while the launcher is open survives a launcher edit of another key.
            c4::Settings inGame = full;
            inGame.effects_volume = 55;
            if (!writeConf(canonical(inGame))) return smokeFail("in-game change fixture");
            auto *music = loaded.findChild<QSpinBox *>("runtimeMusicVolume");
            auto *effects = loaded.findChild<QSpinBox *>("runtimeEffectsVolume");
            if (!music || !effects) return smokeFail("audio controls missing");
            music->setValue(41);
            if (!loaded.saveSettings(false)) return smokeFail("music volume not saved");
            c4::Settings expected = inGame;
            expected.music_volume = 41;
            if (readConf() != canonical(expected) || effects->value() != 55) return smokeFail("runtime merge lost a key");

            // New launcher controls write the same keys and ranges as the in-game Settings panel.
            auto *deadzone = loaded.findChild<QSpinBox *>("runtimeGamepadDeadzone");
            auto *refresh = loaded.findChild<QSpinBox *>("runtimeRefreshRate");
            auto *mode = loaded.findChild<QComboBox *>("runtimeFullscreenMode");
            auto *interpolation = loaded.findChild<QComboBox *>("runtimeFrameInterpolation");
            auto *language = loaded.findChild<QComboBox *>("runtimeLanguage");
            auto *gamepad = loaded.findChild<QCheckBox *>("runtimeGamepad");
            auto *vibration = loaded.findChild<QCheckBox *>("runtimeVibration");
            auto *pack = loaded.findChild<QLineEdit *>("runtimeUiPack");
            auto *packMode = loaded.findChild<QComboBox *>("runtimeUiPackMode");
            auto *world = loaded.findChild<QLineEdit *>("runtimeWorldTexturePack");
            auto *worldMode = loaded.findChild<QComboBox *>("runtimeWorldTexturePackMode");
            if (!deadzone || !refresh || !mode || !interpolation || !language || !gamepad || !vibration || !pack || !packMode
                || !world || !worldMode) return smokeFail("runtime controls missing");
            if (world->text() != worldPack || worldMode->currentIndex() != 2) return smokeFail("world texture pack not shown");
            if (packMode->currentIndex() != 1 || !packMode->isEnabled()) return smokeFail("custom UI pack switch not shown");
            if (deadzone->minimum() != 5 || deadzone->maximum() != 90 || music->minimum() != 0 || music->maximum() != 100
                || effects->maximum() != 100 || refresh->minimum() != 0 || refresh->maximum() != 1000)
                return smokeFail("runtime control ranges differ from the game");
            if (mode->isEnabled() || refresh->isEnabled()) return smokeFail("fullscreen mode editable while windowed");
            loaded.fullscreen_->setChecked(true);
            if (!refresh->isEnabled() || !mode->isEnabled()) return smokeFail("fullscreen mode locked while fullscreen");
            gamepad->setChecked(true);
            if (!deadzone->isEnabled()) return smokeFail("deadzone locked with gamepad on");
            auto *hud = loaded.findChild<QComboBox *>("runtimeHudLayout");
            if (!hud || hud->currentIndex() != 2) return smokeFail("hud layout not shown");
            hud->setCurrentIndex(1);
            controls->setCurrentIndex(1); mode->setCurrentIndex(0); refresh->setValue(75);
            interpolation->setCurrentIndex(1); language->setCurrentIndex(0); deadzone->setValue(90); vibration->setChecked(false);
            pack->setText(emptyPack); packMode->setCurrentIndex(2);
            if (loaded.saveSettings(false) || readConf() != canonical(expected)) return smokeFail("pack without manifest.json accepted");
            pack->setText(worldPack);
            if (loaded.saveSettings(false) || readConf() != canonical(expected)) return smokeFail("world pack accepted as UI pack");
            pack->setText(goodPack); world->setText(goodPack);
            if (loaded.saveSettings(false) || readConf() != canonical(expected)) return smokeFail("UI pack accepted as world pack");
            worldMode->setCurrentIndex(1);
            if (!loaded.saveSettings(false)) return smokeFail("valid ui pack refused");
            expected.world_texture_pack = QFile::encodeName(goodPack).toStdString();
            expected.world_texture_pack_enabled = c4::PackMode::Off;
            expected.hud_layout = c4::HudLayout::Centered;
            expected.key_bindings = c4::wasd_key_bindings; expected.fullscreen_mode = c4::FullscreenMode::Borderless;
            expected.refresh_rate = 75; expected.frame_interpolation = c4::FrameInterpolation::Off; expected.language = "en";
            expected.gamepad = true; expected.gamepad_deadzone = 90; expected.vibration = false; expected.ui_pack_mode = c4::PackMode::On;
            if (readConf() != canonical(expected)) return smokeFail("new runtime controls not persisted exactly");
            if (controls->model()->flags(controls->model()->index(2, 0)) & Qt::ItemIsEnabled)
                return smokeFail("custom key preset selectable without custom bindings");
        }
        // Version 1 upgrades like the game: defaults shown, file untouched until a launcher edit writes version 2.
        const QByteArray v1("version 1\ngame_dir \"/g\"\nrenderer \"opengl\"\nwidth 800\nheight 600\nfullscreen off\n"
                            "vsync on\nframe_limit 60\nrt_effects 0\nquality original\nsource_stq 2\n");
        if (!writeConf(v1)) return smokeFail("v1 fixture");
        {
            Launcher upgraded(true);
            if (!upgraded.runtimeControls_->loadError().isEmpty() || !runtimeOwnedFieldsEqual(upgraded.runtimeControls_->requested(), {}))
                return smokeFail("v1 runtime.conf not upgraded to defaults");
            if (!upgraded.saveSettings(false) || readConf() != v1) return smokeFail("untouched v1 rewritten");
            upgraded.findChild<QSpinBox *>("runtimeMusicVolume")->setValue(50);
            if (!upgraded.saveSettings(false)) return smokeFail("v1 edit not saved");
            c4::Settings expected;
            expected.game_dir = "/g"; expected.width = 800; expected.height = 600; expected.source_profile.stq = 2;
            expected.music_volume = 50;
            if (!readConf().startsWith("version 3\n") || readConf() != canonical(expected)) return smokeFail("v1 upgrade write");
            // 0.1.4 reads only version 1: its file is kept for a rollback.
            QFile v1Snapshot(confPath + ".v1.bak");
            if (!v1Snapshot.open(QIODevice::ReadOnly) || v1Snapshot.readAll() != v1) return smokeFail("v1 snapshot not kept");
        }
        // A later release's runtime.conf (newer version, extra fields) loads; its fields survive an edit byte-for-byte.
        const QByteArray future("version 4\nwidth 1024\nnext_gen_field  \"a b\" 2\n");
        if (!writeConf(future)) return smokeFail("future fixture");
        {
            Launcher later(true);
            if (!later.runtimeControls_->loadError().isEmpty()) return smokeFail("newer runtime.conf refused");
            later.findChild<QSpinBox *>("runtimeMusicVolume")->setValue(60);
            if (!later.saveSettings(false)) return smokeFail("newer runtime.conf edit not saved");
            const QByteArray saved = readConf();
            if (!saved.startsWith("version 4\n") || !saved.contains("\nwidth 1024\n") || !saved.contains("\nmusic_volume 60\n")
                || !saved.endsWith("next_gen_field  \"a b\" 2\n")) return smokeFail("newer runtime.conf fields not preserved");
        }
        // Forward again after a rollback to 0.1.4: launcher start brings the kept newer settings back.
        {
            c4::Settings newer;
            newer.music_volume = 25;
            const QByteArray newerBytes = canonical(newer), olderBytes("version 1\nwidth 800\nheight 600\n");
            QFile snapshot(confPath + ".v3.bak");
            if (newerBytes.isEmpty() || !writeConf(olderBytes) || !snapshot.open(QIODevice::WriteOnly)
                || snapshot.write(newerBytes) != newerBytes.size() || !snapshot.flush()) return smokeFail("rollback snapshot fixture");
            snapshot.close();
            Launcher forward(true);
            QFile kept(confPath + ".v1.bak");
            if (readConf() != newerBytes || QFileInfo::exists(snapshot.fileName()) || !kept.open(QIODevice::ReadOnly)
                || kept.readAll() != olderBytes || !forward.log_->toPlainText().contains(snapshot.fileName()))
                return smokeFail("newer settings not restored at launcher start");
            if (forward.runtimeControls_->requested().music_volume != 25) return smokeFail("restored settings not shown");
            // Rolled back to 0.1.4 in this launcher: it may neither write the newer format nor start the older game.
            const QString moved = runtimeConfSwitchMessage({{"action", "restored"}, {"legacy_reader", true}, {"path", confPath},
                                                            {"kept", snapshot.fileName()}, {"kept_schema", 3}, {"restored_schema", 1}},
                                                           "0.1.4", false);
            if (!moved.contains("0.1.4") || !moved.contains(snapshot.fileName()) || !moved.contains(confPath)
                || !runtimeConfSwitchMessage({{"action", "unchanged"}, {"legacy_reader", true}}, "0.1.4", false).isEmpty())
                return smokeFail("rollback settings message");
            forward.setProperty("integrationRoot", work.path());
            forward.runtimeControls_->setOlderRelease("0.1.4");
            auto *music = forward.findChild<QSpinBox *>("runtimeMusicVolume");
            auto *status = forward.findChild<QLabel *>("runtimeLoadStatus");
            if (!music || music->isEnabled() || !status || !status->text().contains("Restart activated launcher"))
                return smokeFail("older release does not lock runtime controls");
            music->setValue(90);
            if (!forward.saveSettings(false) || readConf() != newerBytes) return smokeFail("newer launcher wrote runtime.conf for 0.1.4");
            forward.launch_->click();
            if (!forward.property("operationError").toString().contains("0.1.4") || forward.property("nativeRunning").toBool())
                return smokeFail("newer launcher started the 0.1.4 game");
            forward.runtimeControls_->setOlderRelease({});
            if (!music->isEnabled()) return smokeFail("runtime controls stay locked after forward activation");
            QFile::remove(kept.fileName());
        }
        // Files the game refuses lock the controls, are never rewritten, and block Play with the game's reason.
        for (const QByteArray refused : {QByteArray("version 1\nlanguage tr\n"), QByteArray("version 3\nwidth wide\n"),
                                        QByteArray("version 2\nbogus 1\n"), QByteArray("version 2\nmusic_volume 101\n"),
                                        QByteArray("version 2\nbind_jump 82\n")}) {
            if (!writeConf(refused)) return smokeFail("refused fixture");
            Launcher invalid(true);
            invalid.setProperty("integrationRoot", work.path());
            auto *language = invalid.findChild<QComboBox *>("runtimeLanguage");
            if (invalid.runtimeControls_->loadError().isEmpty() || !language || language->isEnabled())
                return smokeFail("refused runtime.conf accepted");
            if (!invalid.saveSettings(false) || readConf() != refused) return smokeFail("refused runtime.conf rewritten");
            invalid.launch_->click();
            if (!invalid.property("operationError").toString().contains("runtime.conf") || invalid.property("nativeRunning").toBool())
                return smokeFail("Play not blocked by refused runtime.conf");
            if (refused.startsWith("version 3")) {
                // Removing the file outside the launcher unlocks it on the next save.
                QFile::remove(confPath);
                if (!invalid.saveSettings(false) || !invalid.runtimeControls_->loadError().isEmpty() || !language->isEnabled())
                    return smokeFail("fixed runtime.conf stays locked");
            }
        }
        QFile::remove(confPath);
        return true;
    }
    bool smokeAdditions() {
        // Extra arguments: persisted verbatim, shell-quoted split, --game-dir refused.
        extraArguments_->setText("--audio off --material-override \"a b\"");
        if (!saveSettings(false)) return smokeFail("extra arguments not saved");
        QFile file(configPath());
        if (!file.open(QIODevice::ReadOnly) ||
            QJsonDocument::fromJson(file.readAll()).object().value("extra_arguments").toString() != extraArguments_->text())
            return smokeFail("extra arguments not persisted");
        QString error;
        if (splitLaunchArguments(extraArguments_->text(), error) != QStringList{"--audio", "off", "--material-override", "a b"} || !error.isEmpty())
            return smokeFail("extra argument split");
        extraArguments_->setText("--game-dir=/tmp/elsewhere");
        if (saveSettings(false)) return smokeFail("--game-dir extra argument accepted");
        extraArguments_->clear();
        if (!saveSettings(false)) return smokeFail("cleared extra arguments not saved");

        // Resolution presets drive and follow the width/height fields.
        const int preset = resolution_->findData("1600x900");
        if (preset < 0) return smokeFail("resolution preset missing");
        resolution_->setCurrentIndex(preset);
        if (width_->value() != 1600 || height_->value() != 900) return smokeFail("resolution preset not applied");
        width_->setValue(1601);
        if (!resolution_->currentData().toString().isEmpty()) return smokeFail("custom resolution not detected");
        width_->setValue(1366); height_->setValue(768);
        if (resolution_->currentData().toString() != "1366x768") return smokeFail("resolution preset not synced");

        // Per-launch game logs rotate to the newest 20; the launcher log records operations.
        for (int index = 0; index < 25; ++index)
            if (newGameLogPath(error).isEmpty()) return smokeFail("cannot create game log");
        if (QDir(launcherLogDirectory()).entryList({"game-*.log"}, QDir::Files).size() != 20) return smokeFail("game log rotation");
        append("smoke log line");
        refreshLogs();
        if (logFiles_->findData(launcherLogDirectory() + "/launcher.log") < 0) return smokeFail("launcher.log not listed");
        logFiles_->setCurrentIndex(logFiles_->findData(launcherLogDirectory() + "/launcher.log"));
        if (!logView_->toPlainText().contains("smoke log line")) return smokeFail("log viewer content");
        if (!readLogTail(launcherLogDirectory() + "/launcher.log", 8).startsWith("[… first")) return smokeFail("log tail truncation");

        // Detection finds a real-looking install (exe + C4.wrs) and ignores a lone exe.
        QTemporaryDir search;
        if (!search.isValid() || !QDir().mkpath(search.path() + "/prefix/drive_c/Program Files/C4/app")
            || !QDir().mkpath(search.path() + "/decoy")) return smokeFail("detection fixture");
        for (const auto &name : {"/prefix/drive_c/Program Files/C4/app/C4_Robot.exe", "/prefix/drive_c/Program Files/C4/app/C4.wrs", "/decoy/C4_Robot.exe"}) {
            QFile touch(search.path() + name);
            if (!touch.open(QIODevice::WriteOnly)) return smokeFail("detection fixture file");
        }
        const QString expected = QFileInfo(search.path() + "/prefix/drive_c/Program Files/C4/app").canonicalFilePath();
        originalDirectory_->clear();
        detectInstallations({search.path()});
        if (!waitUntil([this] { return !property("detectionRunning").toBool(); }, 30000)) return smokeFail("detection timeout");
        if (property("detectedInstallations").toStringList() != QStringList{expected} || originalDirectory_->text() != expected
            || sourceKind_->currentData().toString() != "directory") return smokeFail("detection result");

        // Report parsing: only the validator's own report counts; garbage is never a pass.
        if (parseValidationReport("not json").parsed || parseValidationReport("{\"passed\":true}").parsed)
            return smokeFail("invalid report accepted");
        const auto failing = parseValidationReport(R"({"tool":"validate-assets","passed":false,"missing":1,"malformed":1,
            "manifest":{"found":true,"expected_files":2,"verified_files":1,"missing":["a.wrs"],"size_mismatch":[],"hash_mismatch":[]},
            "decode":{"totals":{"assets":3,"loaded":1,"unsupported":1,"malformed":1},
                      "items":[{"path":"b.mdl","kind":"mdl","status":"malformed","error":"bad header"}]}})");
        if (!failing.parsed || failing.passed || failing.assets != 3 || failing.loaded != 1 || failing.unsupported != 1
            || failing.malformed != 1 || failing.missing != 1 || failing.verifiedFiles != 1
            || failing.problems != QStringList{"malformed: b.mdl: bad header", "missing: a.wrs"}) return smokeFail("report parse");

        // Real native validator through the button: an empty directory must be reported as a failure.
        QTemporaryDir empty;
        if (!empty.isValid()) return smokeFail("empty fixture");
        originalDirectory_->setText(empty.path());
        if (!runValidation()) return false;
        if (property("assetValidationPassed").toBool() || property("assetValidationExitCode").toInt() == 0
            || !validationReport_->toPlainText().startsWith("Asset validation FAILED")) return smokeFail("empty directory not reported as failure");
        const QString realAssets = qEnvironmentVariable("C4_LAUNCHER_SMOKE_ASSETS");
        if (!realAssets.isEmpty()) {
            originalDirectory_->setText(realAssets);
            if (!runValidation()) return false;
            const QString report = property("assetValidationReport").toString();
            const bool passed = property("assetValidationPassed").toBool();
            const QVariant code = property("assetValidationExitCode");
            std::fprintf(stderr, "%s\n", qPrintable(report));
            if (!code.isValid() || passed != (code.toInt() == 0) || !report.contains("Decoded assets: ")
                || report.contains("Decoded assets: 0 ")) return smokeFail("real asset validation report");
        }
        return true;
    }
    bool runValidation() {
        // Uses the visible button so the same guards (busy state, ELF check, saved settings) apply.
        validate_->click();
        if (!property("assetValidationRunning").toBool()) return smokeFail("validation did not start");
        if (!waitUntil([this] { return !property("assetValidationRunning").toBool(); }, 540000)) return smokeFail("validation timeout");
        return true;
    }
};

int main(int argc, char **argv) {
    bool smoke = false, diagnostics = false, missingValue = false;
    QString screenshot, restartRoot;
    IntegrationOptions integration;
    for (int index = 1; index < argc; ++index) {
        const QByteArray argument(argv[index]);
        const auto value = [&]() -> QString {
            if (index + 1 >= argc || argv[index + 1][0] == '-') { missingValue = true; return {}; }
            return QString::fromLocal8Bit(argv[++index]);
        };
        if (argument == "--smoke") {
            smoke = true;
            if (index + 1 < argc && argv[index + 1][0] != '-') screenshot = value();
        } else if (argument == "--diagnostics") diagnostics = true;
        else if (argument == "--integration") integration.root = value();
        else if (argument == "--installer") integration.installer = value();
        else if (argument == "--directory") integration.directory = value();
        else if (argument == "--first-release") integration.firstRelease = value();
        else if (argument == "--second-release") integration.secondRelease = value();
        else if (argument == "--trusted-key") integration.key = value();
        else if (argument == "--integration-restart") restartRoot = value();
        else if (argument == "--help") {
            std::puts("c4-launcher [--diagnostics | --smoke [PNG_PATH]]\n"
                      "c4-launcher --integration /tmp/c4-launcher-integration-NAME (--installer ORIGINAL_EXE | --directory ORIGINAL_APP_DIR)\n"
                      "  [--first-release SIGNED_DIR --second-release NEWER_SIGNED_DIR --trusted-key PEM]\n"
                      "Integration requires a fresh guarded temp root and a real display (private Xvfb is supported).\n"
                      "Artifacts are retained in ROOT; signed update/restart checks require all three release options.\n"
                      "--smoke: isolated offscreen widget/config check, not proof of a live desktop.");
            return 0;
        } else { std::fprintf(stderr, "Unknown argument: %s\n", argv[index]); return 2; }
    }
    if (missingValue) { std::fputs("Missing launcher option value; see --help.\n", stderr); return 2; }
    const bool integrationMode = !integration.root.isEmpty();
    const bool restartMode = !restartRoot.isEmpty();
    const bool anyRelease = !integration.firstRelease.isEmpty() || !integration.secondRelease.isEmpty() || !integration.key.isEmpty();
    const bool anySource = !integration.installer.isEmpty() || !integration.directory.isEmpty();
    const bool oneSource = integration.installer.isEmpty() != integration.directory.isEmpty();
    if ((integrationMode && (smoke || diagnostics || restartMode || !oneSource)) ||
        (restartMode && (smoke || diagnostics)) ||
        (anyRelease && (!integrationMode || integration.firstRelease.isEmpty() || integration.secondRelease.isEmpty() || integration.key.isEmpty())) ||
        (!integrationMode && anySource)) {
        std::fputs("Choose one launcher mode; integration requires exactly one installer/directory source and either zero or all three signed-release options.\n", stderr); return 2;
    }
    if (integrationMode || restartMode) {
        QString &root = integrationMode ? integration.root : restartRoot;
        const QString temp = QFileInfo(QDir::tempPath()).canonicalFilePath();
        const QString prefix = temp + "/c4-launcher-integration-";
        root = QDir::cleanPath(root);
        if (!QDir::isAbsolutePath(root) || !root.startsWith(prefix) || root.size() <= prefix.size() ||
            root.mid(prefix.size()).contains('/') || QFileInfo(root).isSymLink()) {
            std::fputs("Integration root must be a direct, non-symlink c4-launcher-integration-NAME child of the system temp directory.\n", stderr); return 2;
        }
        if (integrationMode) {
            if (QFileInfo::exists(root) || !QDir().mkdir(root) ||
                !QFile::setPermissions(root, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner) ||
                !saveJson(root + "/scenario-owner.json", {{"schema", 1}, {"root", root}}).isEmpty()) {
                std::fputs("Integration root must not already exist and must be writable.\n", stderr); return 2;
            }
        } else {
            const QString expected = root + "/config";
            if (!QFileInfo(root + "/scenario-owner.json").isFile() ||
                qEnvironmentVariable("XDG_CONFIG_HOME") != expected ||
                qEnvironmentVariable("XDG_DATA_HOME") != root + "/data" ||
                qEnvironmentVariable("HOME") != root + "/home") {
                std::fputs("Integration restart requires the originating isolated environment and marker.\n", stderr); return 2;
            }
        }
        for (const auto &directory : {"home", "config", "data", "cache", "state"})
            if (!QDir().mkpath(root + "/" + directory)) { std::fputs("Cannot create isolated XDG roots.\n", stderr); return 2; }
        qputenv("HOME", (root + "/home").toUtf8());
        qputenv("XDG_STATE_HOME", (root + "/state").toUtf8());
        qputenv("XDG_CONFIG_HOME", (root + "/config").toUtf8());
        qputenv("XDG_DATA_HOME", (root + "/data").toUtf8());
        qputenv("XDG_CACHE_HOME", (root + "/cache").toUtf8());
        if (qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
            std::fputs("Real shown-widget integration needs a display. Run under xvfb-run; offscreen smoke is not this scenario.\n", stderr); return 2;
        }
        if (qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen") {
            std::fputs("Integration refuses offscreen: use a private Xvfb display and QT_QPA_PLATFORM=xcb.\n", stderr); return 2;
        }
    }
    QTemporaryDir temporary;
    if (smoke) {
        if (!temporary.isValid()) { std::fputs("Cannot create isolated smoke directory\n", stderr); return 1; }
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("XDG_CONFIG_HOME", (temporary.path() + "/config").toUtf8());
        qputenv("XDG_DATA_HOME", (temporary.path() + "/data").toUtf8());
        qputenv("XDG_STATE_HOME", (temporary.path() + "/state").toUtf8());
    }
    if (diagnostics && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") &&
        qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication application(argc, argv);
    application.setOrganizationName("CitroenC4Robot");
    application.setApplicationName("c4-launcher");
    if (diagnostics) {
        const auto bytes = QJsonDocument(probeHardware()).toJson();
        std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout); return 0;
    }
    Launcher launcher(smoke || integrationMode || restartMode);
    if (integrationMode) launcher.setProperty("integrationRoot", integration.root);
    launcher.show();
    if (integrationMode) QTimer::singleShot(100, &launcher, [&] { startIntegration(launcher, integration); });
    else if (restartMode) QTimer::singleShot(100, &launcher, [&] {
        launcher.restartProof(restartRoot);
    });
    else if (smoke) QTimer::singleShot(50, &launcher, [&] {
        const bool success = launcher.smoke(screenshot);
        std::puts(success ? "launcher smoke passed: real offscreen widgets/config/localization; no live-desktop claim" : "launcher smoke failed");
        application.exit(success ? 0 : 1);
    });
    return application.exec();
}
