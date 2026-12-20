#pragma once

#include "core/settings.hpp"

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QSpinBox;
class QWidget;

// runtime.conf fields the game owns and the launcher edits before launch (window mode, refresh,
// frame interpolation, language, HUD layout, audio, gamepad, key preset, Enhanced UI and world texture packs). Reading and writing go
// through the game's own load_settings/save_settings, so schema, ranges and v1 upgrade/refusal match it.
// The other runtime.conf keys keep their game-written values; the launcher passes width, height, vsync,
// frame limit, fullscreen, renderer and graphics as command-line options.

// Copies each launcher-owned field the user changed (requested differs from baseline) onto fresh.
// Untouched fields keep fresh's value, so settings changed in-game since the launcher loaded survive.
c4::Settings mergeRuntimeSettings(c4::Settings fresh, const c4::Settings& baseline, const c4::Settings& requested);
bool runtimeOwnedFieldsEqual(const c4::Settings& a, const c4::Settings& b);
// Empty when DIRECTORY holds a c4-ui-pack v1 manifest.json of the requested kind (world texture pack:
// "kind":"world"; Enhanced UI pack: any other kind); otherwise the reason (English, Turkish).
QString packError(const QString& directory, bool world, bool turkish);
// What the updater did to runtime.conf while activating VERSION (its "runtime_conf" response); empty when nothing moved.
QString runtimeConfSwitchMessage(const QJsonObject& change, const QString& version, bool turkish);

class RuntimeControls final : public QObject {
public:
    RuntimeControls(QFormLayout& display, bool turkish);
    void addGameControls(QFormLayout& game);
    // Reloads runtime.conf into the controls; returns the game's load error (controls disabled) or empty.
    QString reload();
    // Brings back the newest newer-schema snapshot over an older-schema runtime.conf (c4::select_runtime_conf for
    // this release); returns what moved, a failure, or empty. Run once at launcher start, before reload().
    QString restoreNewerSettings();
    // VERSION non-empty: the active release reads only the older runtime.conf schema, so these controls lock,
    // save() writes nothing and olderReleaseLock() names the reason. Empty VERSION unlocks.
    void setOlderRelease(const QString& version);
    QString olderReleaseLock() const { return olderReleaseLock_; }
    // Validates the controls, merges changes into a fresh runtime.conf and writes it only when it changes.
    // An invalid runtime.conf is never written; its error is returned by loadError() instead.
    QString save();
    QString loadError() const { return loadError_; }
    // Re-emits every persisted graphics field the launcher has no control for (materials and the enhanced
    // options), derived from the game's own writer: the launcher's --quality resets the game's graphics state.
    QStringList arguments(QString& error) const;
    void setFullscreen(bool fullscreen);
    // Game executable the next launch starts: its bundled packs decide whether the pack switches are usable.
    void setGameExecutable(const QString& executable);
    c4::Settings requested() const;

private:
    QString text(const char* english, const char* turkish) const;
    void show(const c4::Settings& settings);
    void updateAvailability();
    void updatePackStatus();

    bool turkish_;
    bool fullscreen_ = false;
    QString loadError_;
    QString olderReleaseLock_;
    c4::Settings baseline_;
    QLabel* loadStatus_{};
    QComboBox* fullscreenMode_{};
    QSpinBox* refreshRate_{};
    QComboBox* frameInterpolation_{};
    QWidget* gamePage_{};
    QComboBox* language_{};
    QComboBox* hudLayout_{};
    QSpinBox* musicVolume_{};
    QSpinBox* effectsVolume_{};
    QCheckBox* gamepad_{};
    QSpinBox* deadzone_{};
    QCheckBox* vibration_{};
    QComboBox* controls_{};
    QString gameExecutable_;
    QComboBox* uiPackMode_{};
    QLabel* uiPackStatus_{};
    QComboBox* worldPackMode_{};
    QLabel* worldPackStatus_{};
    QLineEdit* uiPack_{};
    QLineEdit* worldPack_{};
};
