// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QObject>
#include "GameKeysConfig.h"
#include "GameMode.h"
#include "GameArtworkResolver.h"
#include "GameCapture.h"
#include "FpsSetup.h"
#include <QTimer>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QNetworkAccessManager>
#include <QProcess>
#include <optional>
namespace galleond {
// Shared by Bosun and the daemon; an atomic file transfers edits across processes.
class HomeWidgets : public QObject {
    Q_OBJECT
    Q_PROPERTY(galleond::FpsSetup* fpsSetup READ fpsSetup CONSTANT)
    Q_PROPERTY(QVariantList layout READ layout NOTIFY changed)
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QVariantMap location READ location NOTIFY changed)
    Q_PROPERTY(QString recommendedFpsFolder READ recommendedFpsFolder CONSTANT)
    Q_PROPERTY(QString steamLaunchOptions READ steamLaunchOptions CONSTANT)
    Q_PROPERTY(QVariantMap fpsConfig READ fpsConfig NOTIFY changed)
    Q_PROPERTY(QVariantMap gameState READ gameState NOTIFY changed)
    Q_PROPERTY(QVariantMap gameConfig READ gameConfig NOTIFY changed)
    Q_PROPERTY(bool steamGridDbConfigured READ steamGridDbConfigured NOTIFY changed)
    Q_PROPERTY(bool firmwareSimulation READ firmwareSimulation NOTIFY changed)
    Q_PROPERTY(QString firmwareVersion READ firmwareVersion NOTIFY changed)
    Q_PROPERTY(bool firmwareWarning READ firmwareWarning NOTIFY changed)
    Q_PROPERTY(QVariantMap captureStatus READ captureStatus NOTIFY changed)
    Q_PROPERTY(bool windowsCapture READ windowsCapture CONSTANT)
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit HomeWidgets(QObject *parent = nullptr, QString file = {}, bool draftMode = false);
    [[nodiscard]] FpsSetup *fpsSetup() { return &m_fpsSetup; }
    [[nodiscard]] QVariantList layout() const { return m_layout; }
    [[nodiscard]] QVariantMap values() const {
        auto result = m_values;
        const auto city = m_location.value(QStringLiteral("city")).toString().trimmed().left(80);
        if (!city.isEmpty()) result.insert(QStringLiteral("weatherCity"), city);
        return result;
    }
    [[nodiscard]] QVariantMap location() const { return m_location; }
    [[nodiscard]] QString recommendedFpsFolder() const;
    [[nodiscard]] QString steamLaunchOptions() const;
    Q_INVOKABLE bool prepareFpsFolder();
    Q_INVOKABLE bool configureMangoHud();
    Q_INVOKABLE [[nodiscard]] QVariantList flatpakGameLaunchers() const;
    Q_INVOKABLE bool allowFlatpakFpsAccess(const QString &appId);
    [[nodiscard]] QVariantMap fpsConfig() const { return m_fpsConfig; }
    [[nodiscard]] QVariantMap gameState() const { return m_gameState; }
    [[nodiscard]] QVariantMap gameConfig() const { return m_gameConfig; }
    void beginGameArtworkChoice();
    void stepGameArtwork(int steps);
    void finishGameArtworkChoice();
    [[nodiscard]] bool choosingGameArtwork() const { return m_artworkChoosing; }
    [[nodiscard]] bool gameArtworkPending() const { return m_artworkChoosing && m_artworkPreview.isEmpty() && m_gameArtwork.busy(); }
    [[nodiscard]] QString gameArtworkLabel();
    [[nodiscard]] bool steamGridDbConfigured() const;
    Q_INVOKABLE bool setSteamGridDbApiKey(const QString &apiKey);
    Q_INVOKABLE bool clearSteamGridDbArtworks();
    [[nodiscard]] QString firmwareVersion() const { return m_firmwareSimulation ? QStringLiteral("3.06.005") : m_firmwareVersion; }
    [[nodiscard]] bool firmwareSimulation() const { return m_firmwareSimulation; }
    void simulateOldFirmware();
    [[nodiscard]] bool firmwareWarning() const;
    void setFirmwareVersion(const QString &version);
    [[nodiscard]] QVariantMap captureStatus() const { return m_captureStatus; }
    [[nodiscard]] static bool windowsCapture() {
#ifdef Q_OS_WIN
        return true;
#else
        return false;
#endif
    }
    [[nodiscard]] bool pending() const { return m_pending; }
    [[nodiscard]] QString error() const { return m_error; }
    Q_INVOKABLE bool setWidget(const QString &id, bool enabled, int x, int y, int width, int height);
    Q_INVOKABLE bool setLocation(const QString &latitude, const QString &longitude);
    Q_INVOKABLE bool setWidgetTextSize(const QString &id, int pixels);
    Q_INVOKABLE bool setFpsSource(const QString &source, const QString &process);
    Q_INVOKABLE bool setCity(const QString &city);
    Q_INVOKABLE bool setGameOptions(bool automatic, bool localSensors);
    Q_INVOKABLE bool requestGameCapture(bool start = true);
    Q_INVOKABLE bool setCaptureOptions(bool managed, const QString &program);
    Q_INVOKABLE bool setGameProfile(const QString &process, const QString &title, const QString &image);
    // The keys the game mode lights for this game and their colour (#rrggbb; empty: the default). An empty list takes them away. Checked by
    // galleon::keyboard::check; a list that is not valid changes nothing and says why.
    // For the "Mode Jeu" tab (pure, GameKeysConfig.h): the list after a click on a key of the drawing ({"keys", "problem"}), the FPS preset, and the name of the
    // key of a cap of the drawing (from its HID usage; "" when it has none).
    Q_INVOKABLE [[nodiscard]] QVariantMap toggleGameKey(const QStringList &keys, const QString &name) const;
    Q_INVOKABLE [[nodiscard]] QStringList fpsGameKeys() const;
    // The games of the menu ({"id", "label", "processes", "running"}, GameKeysConfig.h): one entry per game, not per executable.
    Q_INVOKABLE [[nodiscard]] QVariantList gameMenu(const QVariantMap &profiles, const QString &runningProcess, const QString &runningTitle,
                                                    const QStringList &installedTitles) const;
    // The titles of the games installed on this computer (the Steam library and the launchers found by GameInstallations), tools left out, without
    // repeats, at most MaxInstalledGameTitles. Local metadata only; the launchers are read in an isolated child, so the first answer can be short.
    Q_INVOKABLE [[nodiscard]] QStringList installedGameTitles() const;
    // The profile key for the keys of a game that has no executable yet (gameTitleProfileKey).
    Q_INVOKABLE [[nodiscard]] QString gameTitleKey(const QString &title) const;
    // The keys and the colour of ONE game, written to every executable of it (a game has several: the launcher, the shipping build...). Nothing changes
    // when one of the profiles cannot take them.
    Q_INVOKABLE bool setGameKeysFor(const QStringList &processes, const QStringList &keys, const QString &colour);
    // The effect of ONE game, as its keys are: the file name of an effect of the library (KeysFxFileName.h), written to every executable of the game; "" takes
    // the effect away. A name that is not a safe one is refused and nothing changes. Whether the file exists is not looked at here (it is, when the game starts).
    Q_INVOKABLE bool setGameEffectFor(const QStringList &processes, const QString &effectFile);
    Q_INVOKABLE bool setGameEffect(const QString &process, const QString &effectFile);
    Q_INVOKABLE [[nodiscard]] QString gameKeyNameOfUsage(int usage) const;
    Q_INVOKABLE bool setGameKeys(const QString &process, const QStringList &keys, const QString &colour);
    // The keys of a game as they are saved, or nothing. For galleond only: the settings are never given to another program.
    // The keys of a game that runs: those of its executable, else those of a profile with the same title (a game given keys before its first launch).
    [[nodiscard]] std::optional<galleon::keyboard::GameKeys> gameKeysFor(const QString &process, const QString &title = {}) const;
    // The effect of a game that runs, found as its keys are (gameEffectForRunning); the file name only. For galleond only.
    [[nodiscard]] std::optional<QString> gameEffectFor(const QString &process, const QString &title = {}) const;
    Q_INVOKABLE bool reset();
    Q_INVOKABLE bool apply();
Q_SIGNALS:
    void changed();
    void gameArtworkChoiceCancelled();
private:
    [[nodiscard]] bool roomForGameProfiles(const QStringList &processes);
    void refresh();
    void load();
    bool save();
    bool write();
    void weather();
    void pollGameSensors();
    void pollGpu();
    FpsSetup m_fpsSetup;
    QProcess m_gpuProcess;
    qint64 m_gpuAt = 0;
    int m_gpuSerial = 0;
    bool m_gpuUsesProbe = false;
    qint64 m_nativeGpuRetryAt = 0;
    QString m_gpuProvider;
    std::optional<double> m_gpuTemperature;
    std::optional<double> m_gpuLoad;
    GameMode m_gameMode;
    GameArtworkResolver m_gameArtwork;
    bool m_artworkChoosing = false;
    QString m_artworkTitle, m_artworkProcess, m_artworkPreview;
    int m_artworkAppId = 0, m_artworkIndex = 0;
    GameCapture m_capture;
    CaptureTarget m_captureTarget;
    quint32 m_captureStoppedPid = 0;
    QVariantMap m_captureInstallation;
    QString m_captureProgram, m_capturePathOption;
    qint64 m_captureDiscoveryAt = 0;
    QVariantMap m_captureStatus;
    QString m_firmwareVersion;
    bool m_firmwareSimulation = false;
    QVariantMap m_gameConfig, m_gameState, m_gameSensors;
    bool m_sensorPending = false;
    qint64 m_sensorAt = 0;
    bool m_draftMode = false, m_pending = false;
    QString m_file, m_error;
    QVariantList m_layout;
    QVariantMap m_values;
    QVariantMap m_location;
    QVariantMap m_fpsConfig;
    QByteArray m_lastFile, m_lastCaptureRequest;
    QTimer m_timer;
    QNetworkAccessManager m_network;
    bool m_weatherPending = false;
    qint64 m_weatherAt = 0;
    quint64 m_cpuTotal = 0, m_cpuIdle = 0;
};
}
