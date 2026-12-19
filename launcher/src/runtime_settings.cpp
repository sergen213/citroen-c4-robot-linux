#include "runtime_settings.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <array>
#include <exception>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <iomanip>
#include <limits>
#include <sstream>

namespace {
QLabel* note(const QString& value, const QString& name) {
    auto* label = new QLabel(value);
    label->setObjectName(name);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    return label;
}

// Long descriptive choices must not widen the form past the window (and force horizontal scrolling).
QComboBox* compactCombo() {
    auto* combo = new QComboBox;
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(16);
    return combo;
}

QString displayPath(const std::filesystem::path& path) { return QFile::decodeName(QByteArray::fromStdString(path.native())); }
std::filesystem::path nativePath(const QString& path) { return QFile::encodeName(path).toStdString(); }

enum ControlsPreset { OriginalKeys, WasdKeys, CustomKeys };
} // namespace

c4::Settings mergeRuntimeSettings(c4::Settings fresh, const c4::Settings& baseline, const c4::Settings& requested) {
    const auto take = [&](auto member) {
        if (requested.*member != baseline.*member) fresh.*member = requested.*member;
    };
    take(&c4::Settings::fullscreen_mode);
    take(&c4::Settings::refresh_rate);
    take(&c4::Settings::frame_interpolation);
    take(&c4::Settings::language);
    take(&c4::Settings::music_volume);
    take(&c4::Settings::effects_volume);
    take(&c4::Settings::gamepad);
    take(&c4::Settings::gamepad_deadzone);
    take(&c4::Settings::vibration);
    take(&c4::Settings::key_bindings);
    take(&c4::Settings::ui_pack);
    take(&c4::Settings::ui_pack_enabled);
    take(&c4::Settings::world_texture_pack);
    take(&c4::Settings::world_texture_pack_enabled);
    take(&c4::Settings::hud_layout);
    return fresh;
}

bool runtimeOwnedFieldsEqual(const c4::Settings& a, const c4::Settings& b) {
    return a.fullscreen_mode == b.fullscreen_mode && a.refresh_rate == b.refresh_rate &&
        a.frame_interpolation == b.frame_interpolation && a.language == b.language &&
        a.music_volume == b.music_volume && a.effects_volume == b.effects_volume && a.gamepad == b.gamepad &&
        a.gamepad_deadzone == b.gamepad_deadzone && a.vibration == b.vibration &&
        a.key_bindings == b.key_bindings && a.ui_pack == b.ui_pack && a.ui_pack_enabled == b.ui_pack_enabled &&
        a.world_texture_pack == b.world_texture_pack && a.world_texture_pack_enabled == b.world_texture_pack_enabled &&
        a.hud_layout == b.hud_layout;
}

QString packError(const QString& directory, bool world, bool turkish) {
    const auto text = [turkish](const char* english, const char* turkishText) {
        return QString::fromUtf8(turkish ? turkishText : english);
    };
    const QString name = world ? text("Enhanced world texture pack", "Geliştirilmiş dünya doku paketi")
                               : text("Enhanced UI pack", "Geliştirilmiş arayüz paketi");
    if (!QDir::isAbsolutePath(directory))
        return name + text(" must be an absolute folder path.", " mutlak bir klasör yolu olmalıdır.");
    if (!QFileInfo(directory).isDir())
        return name + text(" folder does not exist: ", " klasörü yok: ") + directory;
    QFile manifest(directory + "/manifest.json");
    if (!QFileInfo(manifest.fileName()).isFile())
        return name + text(" folder has no manifest.json: ", " klasöründe manifest.json yok: ") + directory;
    if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 16 * 1024 * 1024)
        return name + text(": cannot read manifest.json (or it exceeds 16 MiB).", ": manifest.json okunamıyor (veya 16 MiB'den büyük).");
    const auto root = QJsonDocument::fromJson(manifest.readAll()).object();
    if (root.value("format").toString() != "c4-ui-pack" || !root.value("version").isDouble() ||
        root.value("version").toDouble() != 1 || !root.value("entries").isArray())
        return name + text(": manifest.json is not a c4-ui-pack version 1 manifest.", ": manifest.json, c4-ui-pack sürüm 1 bildirimi değil.");
    if ((root.value("kind").toString() == "world") != world)
        return world ? text("This is an interface pack, not a world texture pack (manifest.json lacks \"kind\": \"world\").",
                            "Bu bir arayüz paketi, dünya doku paketi değil (manifest.json içinde \"kind\": \"world\" yok).")
                     : text("This is a world texture pack, not an interface pack (manifest.json has \"kind\": \"world\").",
                            "Bu bir dünya doku paketi, arayüz paketi değil (manifest.json içinde \"kind\": \"world\" var).");
    return {};
}

QString runtimeConfSwitchMessage(const QJsonObject& change, const QString& version, bool turkish) {
    const auto text = [turkish](const char* english, const char* turkishText) {
        return QString::fromUtf8(turkish ? turkishText : english);
    };
    const QString action = change.value("action").toString();
    if (action != "restored" && action != "reset") return {};
    const QString kept = change.value("kept").toString(), path = change.value("path").toString();
    if (!change.value("legacy_reader").toBool())
        return text("Your settings saved before the rollback are back in ", "Geri almadan önce kaydedilen ayarlarınız geri yüklendi: ")
            + path + text("; the settings changed in the older version are kept in ", "; eski sürümde değiştirilen ayarlar şurada saklandı: ")
            + kept + ".";
    return version + text(" reads only the older runtime.conf format. Your newer settings are kept in ",
                          " yalnızca eski runtime.conf biçimini okur. Daha yeni ayarlarınız şurada saklandı: ") + kept
        + (action == "restored"
               ? text("; the settings you last used with that format are back in ", "; bu biçimle en son kullandığınız ayarlar geri yüklendi: ") + path + "."
               : text("; it starts with its default settings.", "; bu sürüm varsayılan ayarlarla başlar."))
        + text(" The launcher of version 0.1.5 or newer puts the newer settings back when it starts.",
               " 0.1.5 veya daha yeni bir sürümün başlatıcısı açıldığında daha yeni ayarları geri yükler.");
}

QString RuntimeControls::text(const char* english, const char* turkish) const {
    return QString::fromUtf8(turkish_ ? turkish : english);
}

RuntimeControls::RuntimeControls(QFormLayout& display, bool turkish) : turkish_(turkish) {
    fullscreenMode_ = compactCombo();
    fullscreenMode_->setObjectName("runtimeFullscreenMode");
    fullscreenMode_->addItem(text("Borderless (desktop size)", "Kenarlıksız (masaüstü boyutu)"), "borderless");
    fullscreenMode_->addItem(text("Exclusive (window size at the refresh rate below)", "Özel (aşağıdaki yenileme hızında pencere boyutu)"), "exclusive");
    fullscreenMode_->setAccessibleName(text("Fullscreen mode", "Tam ekran kipi"));
    display.addRow(text("Fullscreen mode", "Tam ekran kipi"), fullscreenMode_);
    refreshRate_ = new QSpinBox;
    refreshRate_->setObjectName("runtimeRefreshRate");
    refreshRate_->setRange(0, 1000);
    refreshRate_->setSuffix(" Hz");
    refreshRate_->setSpecialValueText(text("Desktop rate", "Masaüstü hızı"));
    refreshRate_->setAccessibleName(text("Exclusive fullscreen refresh rate", "Özel tam ekran yenileme hızı"));
    display.addRow(text("Exclusive refresh rate", "Özel yenileme hızı"), refreshRate_);
    frameInterpolation_ = compactCombo();
    frameInterpolation_->setObjectName("runtimeFrameInterpolation");
    frameInterpolation_->addItem(text("Auto (off for Original, on otherwise)", "Otomatik (Orijinal'de kapalı, diğerlerinde açık)"), "auto");
    frameInterpolation_->addItem(text("Off (original 32 Hz steps)", "Kapalı (özgün 32 Hz adımlar)"), "off");
    frameInterpolation_->addItem(text("On", "Açık"), "on");
    frameInterpolation_->setAccessibleName(text("Frame interpolation", "Kare ara değerleme"));
    display.addRow(text("Frame interpolation", "Kare ara değerleme"), frameInterpolation_);
    display.addRow(note(text("Frame interpolation blends presentation between the game's 32 Hz ticks; gameplay timing is unchanged. Exclusive fullscreen needs a display mode matching the window width, height and refresh rate.",
                             "Kare ara değerleme, oyunun 32 Hz adımları arasındaki görüntüyü harmanlar; oynanış zamanlaması değişmez. Özel tam ekran, pencere genişliği, yüksekliği ve yenileme hızıyla eşleşen bir ekran kipi gerektirir."),
                        "runtimeDisplayDescription"));
    connect(fullscreenMode_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updateAvailability(); });
}

void RuntimeControls::addGameControls(QFormLayout& form) {
    gamePage_ = form.parentWidget();
    loadStatus_ = note({}, "runtimeLoadStatus");
    form.addRow(loadStatus_);
    language_ = compactCombo();
    language_->setObjectName("runtimeLanguage");
    language_->addItem("English", "en");
    language_->addItem("Türkçe", "tr");
    language_->setAccessibleName(text("Game language", "Oyun dili"));
    form.addRow(text("Game language (settings and help text)", "Oyun dili (ayarlar ve yardım metni)"), language_);
    hudLayout_ = compactCombo();
    hudLayout_->setObjectName("runtimeHudLayout");
    hudLayout_->addItem(text("Auto (centered for Original, screen edges otherwise)", "Otomatik (Orijinal'de ortalanmış, diğerlerinde ekran kenarları)"), "auto");
    hudLayout_->addItem(text("Centered (original 4:3 panels)", "Ortalanmış (özgün 4:3 paneller)"), "centered");
    hudLayout_->addItem(text("Screen edges", "Ekran kenarları"), "edges");
    hudLayout_->setAccessibleName(text("HUD layout", "Gösterge düzeni"));
    form.addRow(text("HUD layout", "Gösterge düzeni"), hudLayout_);
    const auto volume = [&](const char* name, const QString& title) {
        auto* box = new QSpinBox;
        box->setObjectName(name);
        box->setRange(0, 100);
        box->setSuffix(" %");
        box->setAccessibleName(title);
        form.addRow(title, box);
        return box;
    };
    musicVolume_ = volume("runtimeMusicVolume", text("Music volume", "Müzik sesi"));
    effectsVolume_ = volume("runtimeEffectsVolume", text("Effects volume", "Efekt sesi"));
    gamepad_ = new QCheckBox(text("Gamepad input", "Oyun kumandası girişi"));
    gamepad_->setObjectName("runtimeGamepad");
    gamepad_->setAccessibleName(gamepad_->text());
    form.addRow(gamepad_);
    deadzone_ = new QSpinBox;
    deadzone_->setObjectName("runtimeGamepadDeadzone");
    deadzone_->setRange(5, 90);
    deadzone_->setSuffix(" %");
    deadzone_->setAccessibleName(text("Gamepad deadzone", "Kumanda ölü bölgesi"));
    form.addRow(text("Stick and trigger deadzone", "Çubuk ve tetik ölü bölgesi"), deadzone_);
    vibration_ = new QCheckBox(text("Gamepad vibration", "Kumanda titreşimi"));
    vibration_->setObjectName("runtimeVibration");
    vibration_->setAccessibleName(vibration_->text());
    form.addRow(vibration_);
    controls_ = compactCombo();
    controls_->setObjectName("runtimeControlsPreset");
    controls_->addItem(text("Original (arrows, D car/robot, S jump, Space brake, C camera)",
                            "Orijinal (oklar, D araba/robot, S zıplama, Boşluk fren, C kamera)"), OriginalKeys);
    controls_->addItem(text("WASD (W/A/S/D drive, E car/robot, Q jump; arrows still work)",
                            "WASD (W/A/S/D sürüş, E araba/robot, Q zıplama; oklar da çalışır)"), WasdKeys);
    controls_->addItem(text("Custom (keys rebound in the game)", "Özel (oyunda yeniden atanmış tuşlar)"), CustomKeys);
    controls_->setAccessibleName(text("Keyboard controls preset", "Klavye kontrol ön ayarı"));
    form.addRow(text("Keyboard controls", "Klavye kontrolleri"), controls_);

    const auto folder = [&](const char* name, const QString& title, const QString& placeholder) {
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* edit = new QLineEdit;
        edit->setObjectName(name);
        edit->setAccessibleName(title);
        edit->setPlaceholderText(placeholder);
        layout->addWidget(edit);
        auto* browse = new QPushButton(text("Browse…", "Gözat…"));
        browse->setAccessibleName(text("Browse: ", "Gözat: ") + title);
        layout->addWidget(browse);
        connect(browse, &QPushButton::clicked, this, [edit] {
            const QString chosen = QFileDialog::getExistingDirectory(edit->window(), edit->accessibleName(), edit->text());
            if (!chosen.isEmpty()) edit->setText(chosen);
        });
        form.addRow(title, row);
        connect(edit, &QLineEdit::textChanged, this, [this] { updatePackStatus(); });
        return edit;
    };
    uiPack_ = folder("runtimeUiPack", text("Enhanced UI pack folder", "Geliştirilmiş arayüz paketi klasörü"),
                     text("Empty: original interface art", "Boş: özgün arayüz görselleri"));
    uiPackEnabled_ = new QCheckBox(text("Use the Enhanced UI pack", "Geliştirilmiş arayüz paketini kullan"));
    uiPackEnabled_->setObjectName("runtimeUiPackEnabled");
    uiPackEnabled_->setAccessibleName(uiPackEnabled_->text());
    form.addRow(uiPackEnabled_);
    uiPackStatus_ = note({}, "runtimeUiPackStatus");
    form.addRow(uiPackStatus_);
    worldPack_ = folder("runtimeWorldTexturePack", text("Enhanced world texture pack folder", "Geliştirilmiş dünya doku paketi klasörü"),
                        text("Empty: original world textures", "Boş: özgün dünya dokuları"));
    worldPackMode_ = compactCombo();
    worldPackMode_->setObjectName("runtimeWorldTexturePackMode");
    worldPackMode_->addItem(text("Auto (off for Original, on otherwise)", "Otomatik (Orijinal'de kapalı, diğerlerinde açık)"), "auto");
    worldPackMode_->addItem(text("Off", "Kapalı"), "off");
    worldPackMode_->addItem(text("On", "Açık"), "on");
    worldPackMode_->setAccessibleName(text("Use the world texture pack", "Dünya doku paketini kullan"));
    form.addRow(text("Use the world texture pack", "Dünya doku paketini kullan"), worldPackMode_);
    worldPackStatus_ = note({}, "runtimeWorldTexturePackStatus");
    form.addRow(worldPackStatus_);
    form.addRow(note(text("These options are stored in the game's own runtime.conf and match its in-game Settings; changes made in the game show up here. A pack folder must contain a c4-ui-pack manifest.json (world packs add \"kind\": \"world\"). The C4_UI_PACK and C4_WORLD_TEXTURE_PACK environment variables override the folders chosen here.",
                          "Bu seçenekler oyunun kendi runtime.conf dosyasında saklanır ve oyun içi Ayarlar ile aynıdır; oyunda yapılan değişiklikler burada görünür. Paket klasörü c4-ui-pack manifest.json içermelidir (dünya paketleri \"kind\": \"world\" ekler). C4_UI_PACK ve C4_WORLD_TEXTURE_PACK ortam değişkenleri burada seçilen klasörleri geçersiz kılar."),
                     "runtimeGameDescription"));
    connect(gamepad_, &QCheckBox::toggled, this, [this] { updateAvailability(); });
    connect(uiPackEnabled_, &QCheckBox::toggled, this, [this] { updatePackStatus(); });
    connect(worldPackMode_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updatePackStatus(); });
}

void RuntimeControls::setFullscreen(bool fullscreen) {
    fullscreen_ = fullscreen;
    updateAvailability();
}

void RuntimeControls::show(const c4::Settings& settings) {
    fullscreenMode_->setCurrentIndex(settings.fullscreen_mode == c4::FullscreenMode::Exclusive ? 1 : 0);
    refreshRate_->setValue(settings.refresh_rate);
    frameInterpolation_->setCurrentIndex(settings.frame_interpolation == c4::FrameInterpolation::Off ? 1
                                         : settings.frame_interpolation == c4::FrameInterpolation::On ? 2 : 0);
    if (!gamePage_) return;
    language_->setCurrentIndex(settings.language == "tr" ? 1 : 0);
    hudLayout_->setCurrentIndex(settings.hud_layout == c4::HudLayout::Centered ? 1 : settings.hud_layout == c4::HudLayout::Edges ? 2 : 0);
    musicVolume_->setValue(settings.music_volume);
    effectsVolume_->setValue(settings.effects_volume);
    gamepad_->setChecked(settings.gamepad);
    deadzone_->setValue(settings.gamepad_deadzone);
    vibration_->setChecked(settings.vibration);
    const bool original = settings.key_bindings == c4::original_key_bindings;
    const bool wasd = settings.key_bindings == c4::wasd_key_bindings;
    // Custom names the current in-game bindings; it is selectable only while they are in use.
    static_cast<QStandardItemModel*>(controls_->model())->item(CustomKeys)->setEnabled(!original && !wasd);
    controls_->setCurrentIndex(original ? OriginalKeys : wasd ? WasdKeys : CustomKeys);
    uiPack_->setText(displayPath(settings.ui_pack));
    uiPackEnabled_->setChecked(settings.ui_pack_enabled);
    worldPack_->setText(displayPath(settings.world_texture_pack));
    worldPackMode_->setCurrentIndex(settings.world_texture_pack_enabled == c4::WorldTexturePackMode::Off ? 1
                                    : settings.world_texture_pack_enabled == c4::WorldTexturePackMode::On ? 2 : 0);
    updatePackStatus();
}

void RuntimeControls::updateAvailability() {
    const bool loaded = loadError_.isEmpty() && olderReleaseLock_.isEmpty();
    fullscreenMode_->setEnabled(loaded && fullscreen_);
    refreshRate_->setEnabled(loaded && fullscreen_ && fullscreenMode_->currentIndex() == 1);
    frameInterpolation_->setEnabled(loaded);
    if (!gamePage_) return;
    for (QWidget* control : std::initializer_list<QWidget*>{language_, hudLayout_, musicVolume_, effectsVolume_, gamepad_, controls_,
                                                           uiPack_, uiPackEnabled_, worldPack_, worldPackMode_})
        control->setEnabled(loaded);
    deadzone_->setEnabled(loaded && gamepad_->isChecked());
    vibration_->setEnabled(loaded && gamepad_->isChecked());
    loadStatus_->setText(loaded ? QString() : !olderReleaseLock_.isEmpty() ? olderReleaseLock_
        : text("The game's runtime.conf is invalid, so these options are locked and the game cannot start. The game reports: ",
               "Oyunun runtime.conf dosyası geçersiz; bu seçenekler kilitlendi ve oyun başlatılamaz. Oyunun bildirdiği: ") + loadError_);
    loadStatus_->setVisible(!loaded);
}

void RuntimeControls::updatePackStatus() {
    const auto status = [this](const QString& folder, bool world, bool off) {
        if (folder.isEmpty())
            return world ? text("No pack selected: the game uses its original world textures.", "Paket seçilmedi: oyun özgün dünya dokularını kullanır.")
                         : text("No pack selected: the game uses its original interface art.", "Paket seçilmedi: oyun özgün arayüz görsellerini kullanır.");
        if (const QString error = packError(folder, world, turkish_); !error.isEmpty()) return error;
        return off ? text("Valid pack, currently turned off.", "Geçerli paket, şu anda kapalı.")
                   : text("Valid c4-ui-pack manifest found.", "Geçerli c4-ui-pack bildirimi bulundu.");
    };
    uiPackStatus_->setText(status(uiPack_->text().trimmed(), false, !uiPackEnabled_->isChecked()));
    worldPackStatus_->setText(status(worldPack_->text().trimmed(), true, worldPackMode_->currentIndex() == 1));
}

c4::Settings RuntimeControls::requested() const {
    c4::Settings result = baseline_;
    result.fullscreen_mode = fullscreenMode_->currentIndex() == 1 ? c4::FullscreenMode::Exclusive : c4::FullscreenMode::Borderless;
    result.refresh_rate = refreshRate_->value();
    const QString interpolation = frameInterpolation_->currentData().toString();
    result.frame_interpolation = interpolation == "on" ? c4::FrameInterpolation::On
        : interpolation == "off" ? c4::FrameInterpolation::Off : c4::FrameInterpolation::Auto;
    if (!gamePage_) return result;
    result.language = language_->currentData().toString().toStdString();
    const QString hud = hudLayout_->currentData().toString();
    result.hud_layout = hud == "centered" ? c4::HudLayout::Centered : hud == "edges" ? c4::HudLayout::Edges : c4::HudLayout::Auto;
    result.music_volume = musicVolume_->value();
    result.effects_volume = effectsVolume_->value();
    result.gamepad = gamepad_->isChecked();
    result.gamepad_deadzone = deadzone_->value();
    result.vibration = vibration_->isChecked();
    const int preset = controls_->currentData().toInt();
    if (preset == OriginalKeys) result.key_bindings = c4::original_key_bindings;
    else if (preset == WasdKeys) result.key_bindings = c4::wasd_key_bindings;
    result.ui_pack = nativePath(uiPack_->text().trimmed());
    result.ui_pack_enabled = uiPackEnabled_->isChecked();
    result.world_texture_pack = nativePath(worldPack_->text().trimmed());
    const QString worldMode = worldPackMode_->currentData().toString();
    result.world_texture_pack_enabled = worldMode == "on" ? c4::WorldTexturePackMode::On
        : worldMode == "off" ? c4::WorldTexturePackMode::Off : c4::WorldTexturePackMode::Auto;
    return result;
}

QString RuntimeControls::reload() {
    try {
        baseline_ = c4::load_settings(c4::config_path());
        loadError_.clear();
    } catch (const std::exception& error) {
        baseline_ = {};
        loadError_ = QString::fromLocal8Bit(error.what());
    }
    show(baseline_);
    updateAvailability();
    return loadError_;
}

QString RuntimeControls::restoreNewerSettings() {
    try {
        const auto path = c4::config_path();
        const auto change = c4::select_runtime_conf(path, false);
        if (change.action == c4::RuntimeConfSwitch::Action::Unchanged) return {};
        return text("Restored your newer settings from ", "Daha yeni ayarlarınız şuradan geri yüklendi: ")
            + displayPath(c4::runtime_conf_snapshot(path, change.restored_schema))
            + text(" (kept there while an older version was active). The settings that version used are kept in ",
                   " (eski bir sürüm etkinken orada saklanmıştı). O sürümün kullandığı ayarlar şurada saklandı: ")
            + displayPath(change.kept) + ".";
    } catch (const std::exception& error) {
        return text("Cannot restore newer settings: ", "Daha yeni ayarlar geri yüklenemiyor: ") + QString::fromLocal8Bit(error.what());
    }
}

void RuntimeControls::setOlderRelease(const QString& version) {
    olderReleaseLock_ = version.isEmpty() ? QString()
        : version + text(" is active and reads only the older runtime.conf format, so this newer launcher no longer edits its settings or starts it. To continue with the ",
                         " etkin ve yalnızca eski runtime.conf biçimini okur; bu yeni başlatıcı artık ayarlarını düzenlemez ve oyunu başlatmaz. ")
            + version + text(" launcher, click \"Restart activated launcher\" in Updates.",
                             " başlatıcısıyla devam etmek için Güncellemeler'de \"Etkin başlatıcıyı yeniden başlat\" düğmesine tıklayın.");
    updateAvailability();
}

QString RuntimeControls::save() {
    // The active older release reads only schema 1: this launcher must not write its newer schema.
    if (!olderReleaseLock_.isEmpty()) return {};
    // A file fixed or removed outside the launcher unlocks the controls with its current values.
    if (!loadError_.isEmpty() && !reload().isEmpty()) return {};
    const c4::Settings wanted = requested();
    if (wanted.ui_pack_enabled && !wanted.ui_pack.empty())
        if (const QString error = packError(displayPath(wanted.ui_pack), false, turkish_); !error.isEmpty()) return error;
    if (wanted.world_texture_pack_enabled != c4::WorldTexturePackMode::Off && !wanted.world_texture_pack.empty())
        if (const QString error = packError(displayPath(wanted.world_texture_pack), true, turkish_); !error.isEmpty()) return error;
    try {
        const auto path = c4::config_path();
        c4::Settings fresh;
        try {
            fresh = c4::load_settings(path);
        } catch (const std::exception& error) {
            loadError_ = QString::fromLocal8Bit(error.what());
            updateAvailability();
            return {};
        }
        const c4::Settings merged = mergeRuntimeSettings(fresh, baseline_, wanted);
        // Unchanged files are never rewritten, so hand-edited or game-written bytes stay exactly as they are.
        if (!runtimeOwnedFieldsEqual(merged, fresh)) c4::save_settings(path, merged);
        baseline_ = merged;
    } catch (const std::exception& error) {
        return text("Cannot save the game's runtime.conf: ", "Oyunun runtime.conf dosyası kaydedilemiyor: ") + QString::fromLocal8Bit(error.what());
    }
    show(baseline_);
    return {};
}

QStringList RuntimeControls::arguments(QString& error) const {
    // The persisted graphics lines are exactly those the game's own writer adds for baseline_.graphics over a
    // bare preset, so every graphics key c4_settings knows (today's and future ones) is found without a copy
    // of its key table. runtime.conf graphics keys and their command-line options share names (--key-name).
    QTemporaryDir directory;
    const auto written = [&](const c4::Settings& settings, const char* name) {
        const QString path = directory.path() + "/" + name;
        c4::save_settings(QFile::encodeName(path).toStdString(), settings);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error(file.errorString().toStdString());
        return file.readAll().split('\n');
    };
    QStringList result;
    try {
        if (!directory.isValid()) throw std::runtime_error(directory.errorString().toStdString());
        c4::Settings bare = baseline_;
        bare.graphics = {};
        bare.graphics.preset = baseline_.graphics.preset;
        bare.graphics.backend_override = baseline_.graphics.backend_override;
        auto unchanged = written(bare, "bare.conf");
        for (const QByteArray& line : written(baseline_, "persisted.conf")) {
            if (const auto index = unchanged.indexOf(line); index >= 0) { unchanged.removeAt(index); continue; }
            std::istringstream fields(line.toStdString());
            std::string key, value;
            fields >> key >> std::ws;
            if (fields.peek() == '"') fields >> std::quoted(value);
            else std::getline(fields, value);
            // The launcher's own Graphics controls (QualityControls::arguments) already pass these.
            static constexpr std::array<std::string_view, 11> launcherOwned{
                "msaa", "post_aa", "ssao", "shadows", "pbr", "internal_hdr", "bloom", "exposure_ev", "tone_map",
                "texture_filter", "denoising"};
            if (std::find(launcherOwned.begin(), launcherOwned.end(), key) != launcherOwned.end()) continue;
            result << "--" + QString::fromStdString(key).replace('_', '-') << QString::fromStdString(value);
        }
    } catch (const std::exception& failure) {
        error = text("Cannot read the graphics settings stored in runtime.conf: ",
                     "runtime.conf içindeki grafik ayarları okunamıyor: ") + QString::fromLocal8Bit(failure.what());
        return {};
    }
    return result;
}
