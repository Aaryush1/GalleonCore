// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BosunBackend.h"
#include "LanguageSettings.h"
#include "DaemonCalibrationLights.h"
#include "DaemonStatus.h"
#include "AppearanceStore.h"
#include "RingStore.h"
#include "KeyCalibration.h"
#include "KeyGlowStore.h"
#include "ScreensaverFollowStore.h"
#include "FileHandoff.h"
#include "KeysFxEditor.h"
#include "KeysFxPreviewer.h"
#include "KeysFxStore.h"
#include "ThemeOffer.h"
#include "KeySignalsStore.h"
#include "LightingRestoreStore.h"
#include "NightStateStore.h"
#include <KeyGlowAccess.h>
#include <ScreensaverFollowAccess.h>
#include <KeySignalsAccess.h>
#include <LightingRestore.h>
#include <NightMode.h>
#include <AppearanceFile.h>
#include <KeysFxApplier.h>
#include <QFileInfo>
#include <WeatherPlace.h>
#include <KeyMapFile.h>
#include "FilePicker.h"
#include "PackageIdentity.h"
#include "UpdateChecker.h"
#include "PackageUpdates.h"
#include <QDesktopServices>
#include "Tray.h"
#include "WallpaperLibrary.h"

#include <AppsBackend.h>

#include <QCommandLineParser>
#include <QDebug>
#include <QDir>

#include <QApplication>
#ifdef Q_OS_WIN
#include "LocalControl.h"
#endif
#include <QIcon>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>

#include <optional>
#include <memory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("galleon-bosun"));
    QGuiApplication::setApplicationVersion(QStringLiteral(PROJECT_VERSION_STRING));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Galleon Bosun"));
    // The desktop file name is what Wayland shows the window under (icon and name); the
    // built-in icon is for a run from the build tree, before anything is installed.
    QGuiApplication::setDesktopFileName(QStringLiteral("galleon-bosun"));
    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("galleon-bosun"), QIcon(QStringLiteral(":/bosun/icons/galleon-bosun.svg"))));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Galleon Bosun: settings for the Corsair Galleon 100 SD"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption pagesOption({QStringLiteral("p"), QStringLiteral("pages")},
                                         QStringLiteral("Pages file (default: the one of galleond)."), QStringLiteral("file"));
    const QCommandLineOption shotOption(QStringLiteral("screenshot"),
                                        QStringLiteral("Save a picture of the window to <png> and quit (for checking without a screen)."),
                                        QStringLiteral("png"));
    const QCommandLineOption tabOption(QStringLiteral("tab"), QStringLiteral("Open on this tab (0 is the first)."), QStringLiteral("n"));
    const QCommandLineOption keyOption(QStringLiteral("key"), QStringLiteral("Open with this key of the page selected (0 is the first)."),
                                       QStringLiteral("n"));
    const QCommandLineOption inspectOption(QStringLiteral("inspect"),
                                           QStringLiteral("Open the Screensavers tab with this video file chosen (to be added)."),
                                           QStringLiteral("file"));
    const QCommandLineOption heightOption(QStringLiteral("height"), QStringLiteral("Open with a window this high, in pixels."), QStringLiteral("n"));
    const QCommandLineOption cropOption(QStringLiteral("crop"), QStringLiteral("With --inspect: open the crop window on the video."));
    const QCommandLineOption pictureOption(QStringLiteral("inspect-picture"),
                                           QStringLiteral("Open the Wallpapers tab with this picture file chosen (to be added)."), QStringLiteral("file"));
    const QCommandLineOption mapKeysOption(QStringLiteral("mapkeys"),
        QStringLiteral("Show the key calibration on the Keyboard tab (the map between the LEDs and the keys; for the maintainer, off otherwise)."));
    const QCommandLineOption minimizedOption(QStringLiteral("minimized"), QStringLiteral("Start in the notification area when available."));
    const QCommandLineOption simulateUpdateOption(QStringLiteral("simulate-update"),
        QStringLiteral("Test update notification against version 0.0.0 using the real latest release, without saving update preferences."));
    const QCommandLineOption oldFirmwareOption(QStringLiteral("old-firmware"),
        QStringLiteral("Show a clearly labelled old Stream Deck firmware simulation, without changing hardware or saved settings."));
    parser.addOption(oldFirmwareOption);
    parser.addOption(mapKeysOption);
    parser.addOption(simulateUpdateOption);
    parser.addOption(minimizedOption);
    parser.addOption(pagesOption);
    parser.addOption(pictureOption);
    parser.addOption(cropOption);
    parser.addOption(heightOption);
    parser.addOption(inspectOption);
    parser.addOption(tabOption);
    parser.addOption(keyOption);
    parser.addOption(shotOption);
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("A keyboard effect (.keys-fx) or a theme (.gctheme) to add: Bosun shows it and asks first. A Bosun that is already open takes it."),
                                 QStringLiteral("[file]"));
    parser.process(app);

    // A keyboard effect given as a file (a double click): handed to the Bosun that runs, when there is one, so that there is only one window.
    const bool preview = parser.isSet(shotOption) || parser.isSet(pagesOption)
                         || parser.isSet(simulateUpdateOption) || parser.isSet(oldFirmwareOption);
    const QString givenFile = parser.positionalArguments().isEmpty() ? QString() : QDir::current().absoluteFilePath(parser.positionalArguments().constFirst());
    const QString handoffName = bosun::handoffServerName(QDir::homePath());
    if (!preview && !givenFile.isEmpty() && bosun::handOffToRunningBosun(handoffName, givenFile, 1500))
        return 0;

#ifdef Q_OS_WIN
    std::unique_ptr<galleond::LocalControl> applicationControl;
    if (!parser.isSet(shotOption)) {
        applicationControl = std::make_unique<galleond::LocalControl>();
        const QString endpoint = galleond::localControlName();
        if (endpoint.isEmpty() || !applicationControl->listen(endpoint + QStringLiteral("-bosun"))) {
            qCritical() << "galleon-bosun: another instance is running, or local control is unavailable";
            return 1;
        }
        QObject::connect(applicationControl.get(), &galleond::LocalControl::stopRequested,
                         &app, [] { QCoreApplication::quit(); });
    }
#endif

    const QString pagesFile = parser.isSet(pagesOption)
                                  ? QDir::current().absoluteFilePath(parser.value(pagesOption))
                                  : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                        + QStringLiteral("/galleoncore/pages.json");
    // NOLINTNEXTLINE(misc-const-correctness) -- QML writes the language preference through its QObject property.
    bosun::LanguageSettings languages(preview ? QString() : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                                       + QStringLiteral("/galleoncore/bosun.conf"));
    bosun::BosunBackend backend(pagesFile);
    // The profiles (daemon/Profiles.h): not in a preview run, and not when one pages file was asked for.
    if (!preview)
        backend.useProfiles();
    if (parser.isSet(oldFirmwareOption))
        qobject_cast<galleond::HomeWidgets *>(backend.homeWidgets())->simulateOldFirmware();
    QObject::connect(&languages, &bosun::LanguageSettings::changed, &backend, [&backend] {
        Q_EMIT backend.changed();
        auto *recording = qobject_cast<galleond::RecordingController *>(backend.recording());
        if (recording) Q_EMIT recording->changed();
    });
    bosun::DaemonStatus daemon;
    bosun::DaemonCalibrationLights calibrationLights(daemon);
    // The appearance of the live lighting: read from its file at the start, written after every change (nothing in a preview run).
    bosun::AppearanceStore appearance(preview ? QString() : galleond::appearancePath(), preview ? QString() : galleond::widgetsPath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // The rings of the dials: read from their file at the start, written after every change (nothing in a preview run).
    bosun::RingStore rings(preview ? QString() : galleond::ringSettingsPath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // Whether the live lighting is put back when galleond starts: off unless chosen; read from its file at the start, written at each change (nothing in a preview run).
    bosun::LightingRestoreStore lightingRestore(preview ? QString() : galleond::lightingRestorePath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // Whether other programs may light single keys: off unless chosen; read from its file at the start, written at each change (nothing in a preview run).
    bosun::KeySignalsStore keySignals(preview ? QString() : galleond::keySignalsAccessPath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // Whether the keys glow under the fingers (it reads the key presses inside galleond): off unless chosen, with its state always shown; read from its file at the start, written at each change (nothing in a preview run).
    bosun::KeyGlowStore keyGlow(preview ? QString() : galleond::keyGlowAccessPath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // Whether the keyboard follows the colours of the screensaver video: off unless chosen, state always shown; read from its file at the start, written at each change (nothing in a preview run).
    bosun::ScreensaverFollowStore screensaverFollow(preview ? QString() : galleond::screensaverFollowPath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // The keyboard effects (`*.keys-fx`): the files of their folder and the one that is played; nothing in a preview run.
    bosun::KeysFxStore keysFx(preview ? QString() : QFileInfo(galleond::activeKeysFxPath()).absolutePath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // A theme that arrives as a file (a double click) waits here for the answer of the person; nothing is installed before it.
    bosun::ThemeOffer themeOffer(backend); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // The editor of one of those effects (the same folder); nothing in a preview run.
    bosun::KeysFxEditor keysFxEditor(preview ? QString() : QFileInfo(galleond::activeKeysFxPath()).absolutePath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // The read-only preview of an effect of that folder, for the drawing of a game profile: it never writes, plays or sends anything (KeysFxPreviewer.h); nothing in a preview run.
    bosun::KeysFxPreviewer keysFxPreviewer(preview ? QString() : QFileInfo(galleond::activeKeysFxPath()).absolutePath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
    // Whether the lights are off until morning, and until when: read from galleond's file (nothing in a preview run).
    const bosun::NightStateStore nightState(preview ? QString() : galleond::nightModePath());
    bosun::KeyCalibration keyCalibration(calibrationLights, galleond::keyMapPath()); // NOLINT(misc-const-correctness): the QML calls its non-const methods
#ifdef Q_OS_WIN
    if (!parser.isSet(shotOption) && !parser.isSet(pagesOption) && !parser.isSet(simulateUpdateOption) && !parser.isSet(oldFirmwareOption)) {
        // Let the asynchronous IPC probe finish before starting a missing daemon.
        QTimer::singleShot(1000, &daemon, [&daemon] {
            if (const QString error = daemon.start(); !error.isEmpty())
                qWarning().noquote() << error;
        });
    }
#endif
#ifdef GALLEON_SOURCE_WALLPAPERS
    bosun::WallpaperLibrary library(bosun::WallpaperLibrary::defaultPlaces(QStringLiteral(GALLEON_SOURCE_WALLPAPERS))); // and the source tree, when running from the build
#else
    bosun::WallpaperLibrary library(bosun::WallpaperLibrary::defaultPlaces());
#endif

    const auto filePicker = std::make_unique<bosun::FilePicker>();
    bosun::UpdateChecker updates({QCoreApplication::applicationVersion(), {}, bosun::currentUpdatePlatform(), 15000,
                                  !QStringLiteral(GALLEON_PACKAGE_FORMAT).isEmpty(), parser.isSet(simulateUpdateOption), bosun::runsInWindowsPackage()});
    QObject::connect(&languages, &bosun::LanguageSettings::changed, &updates, [&updates] { Q_EMIT updates.changed(); });
    QObject::connect(&updates, &bosun::UpdateChecker::openUrlRequested, &app, [](const QUrl &url) {
        if (!QDesktopServices::openUrl(url)) qWarning() << "Could not open update link in the browser";
    });
    bosun::PackageUpdates packageUpdates;
    QObject::connect(&packageUpdates, &bosun::PackageUpdates::detected, &updates, [&updates](bool managed, bool known) {
        updates.setRepositoryManaged(managed, known);
        if (known) updates.startAutomaticChecks();
    });
    if (!parser.isSet(shotOption) && !parser.isSet(pagesOption) && !parser.isSet(simulateUpdateOption) && !parser.isSet(oldFirmwareOption)) {
        QTimer::singleShot(5000, &updates, [&updates, &packageUpdates] {
            if (QStringLiteral(GALLEON_PACKAGE_FORMAT).isEmpty()) updates.startAutomaticChecks();
            else packageUpdates.start(QStringLiteral(GALLEON_PACKAGE_FORMAT));
        });
    }
    if (parser.isSet(simulateUpdateOption))
        QTimer::singleShot(0, &updates, &bosun::UpdateChecker::checkNow);
    QQmlApplicationEngine engine;
    QObject::connect(&languages, &bosun::LanguageSettings::changed, &engine, &QQmlApplicationEngine::retranslate);
    engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
    engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
    engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
    engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
    engine.setInitialProperties({{QStringLiteral("startMinimized"), parser.isSet(minimizedOption) && !parser.isSet(simulateUpdateOption) && !parser.isSet(oldFirmwareOption) && !parser.isSet(shotOption) && bosun::Tray::isAvailable()},
                                 {QStringLiteral("updates"), QVariant::fromValue(&updates)},
                                 {QStringLiteral("languages"), QVariant::fromValue(&languages)},
                                 {QStringLiteral("animateTabs"), !parser.isSet(shotOption)},
                                 {QStringLiteral("padFollowsTabs"), !preview},
                                 {QStringLiteral("updatesOpen"), parser.isSet(simulateUpdateOption)},
                                 {QStringLiteral("filePicker"), QVariant::fromValue(filePicker.get())},
                                 {QStringLiteral("backend"), QVariant::fromValue(&backend)},
                                 {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                 {QStringLiteral("appearance"), QVariant::fromValue(&appearance)},
                                 {QStringLiteral("rings"), QVariant::fromValue(&rings)},
                                 {QStringLiteral("lightingRestore"), QVariant::fromValue(&lightingRestore)},
                                 {QStringLiteral("keySignals"), QVariant::fromValue(&keySignals)}, // on Windows through the local endpoint, on Linux through D-Bus
                                 {QStringLiteral("keyGlow"), QVariant::fromValue(&keyGlow)}, // read by galleond on Linux only for now
                                 {QStringLiteral("screensaverFollow"), QVariant::fromValue(&screensaverFollow)}, // read by galleond: colours only
                                 {QStringLiteral("keysFx"), QVariant::fromValue(&keysFx)}, // the effects of the keyboard (files of one folder)
                                 {QStringLiteral("keysFxEditor"), QVariant::fromValue(&keysFxEditor)},
                                 {QStringLiteral("keysFxPreviewer"), QVariant::fromValue(&keysFxPreviewer)},
                                 {QStringLiteral("themeOffer"), QVariant::fromValue(&themeOffer)},
                                 {QStringLiteral("nightState"), QVariant::fromValue(&nightState)},
                                 // The calibration is for the maintainer: the tab shows nothing of it unless Bosun was started with --mapkeys.
                                 {QStringLiteral("keyCalibration"), parser.isSet(mapKeysOption) ? QVariant::fromValue(&keyCalibration) : QVariant::fromValue<QObject *>(nullptr)},
                                 {QStringLiteral("library"), QVariant::fromValue(&library)}});
    engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    // Where to open, for a picture or for coming back to the same place.
    QObject *root = engine.rootObjects().constFirst();
    const auto number = [&parser](const QCommandLineOption &option) -> std::optional<int> {
        bool ok = false;
        const int value = parser.value(option).toInt(&ok);
        return parser.isSet(option) && ok && value >= 0 ? std::optional<int>(value) : std::nullopt;
    };
    if (const auto height = number(heightOption))
        root->setProperty("height", *height);
    if (parser.isSet(oldFirmwareOption)) {
        const auto tabs = root->property("tabs").toList();
        for (qsizetype i = 0; i < tabs.size(); ++i)
            if (tabs.at(i).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("keyboard"))
                root->setProperty("currentTab", i);
    }
    if (const auto tab = number(tabOption))
        root->setProperty("currentTab", *tab);
    if (const auto key = number(keyOption))
        root->setProperty("selectedKey", *key);

    // A keyboard effect or a theme that arrives as a file, from the command line or from a second Bosun: shown, and added only when the person says yes.
    const auto showWindow = [window = qobject_cast<QQuickWindow *>(root)] {
        if (window == nullptr)
            return;
        if (window->windowState() == Qt::WindowMinimized)
            window->showNormal();
        else
            window->show();
        window->raise();
        window->requestActivate();
    };
    const auto offerFile = [&keysFx, &themeOffer, showWindow](const QString &path) {
        if (path.endsWith(QStringLiteral(".gctheme"), Qt::CaseInsensitive))
            themeOffer.offerFile(path);
        else
            keysFx.offerFile(path);
        showWindow();
    };
    bosun::FileHandoffServer handoff;
    if (!preview) {
        if (!handoff.listen(handoffName))
            qWarning() << "galleon-bosun: a second Bosun cannot hand a file to this one";
        QObject::connect(&handoff, &bosun::FileHandoffServer::fileReceived, &app, offerFile);
    }
    if (!preview && !givenFile.isEmpty())
        offerFile(givenFile);

    if (parser.isSet(inspectOption)) {
        backend.inspect(QDir::current().absoluteFilePath(parser.value(inspectOption)));
        root->setProperty("currentTab", root->property("tabs").toList().size() - 1);
        root->setProperty("cropOpen", parser.isSet(cropOption));
    }

    if (parser.isSet(pictureOption)) {
        library.inspect(QDir::current().absoluteFilePath(parser.value(pictureOption)));
        root->setProperty("currentTab", root->property("tabs").toList().size() - 2); // the Wallpapers tab
    }

    // The icon in the notification area: closing the window hides it, a click shows it again, and
    // the menu can quit (and stop galleond too). Without a notification area it is an ordinary window.
    auto *window = qobject_cast<QQuickWindow *>(root);
    bosun::Tray tray(QGuiApplication::windowIcon());
    if (!parser.isSet(shotOption)) {
        QObject::connect(&updates, &bosun::UpdateChecker::updatePanelRequested, &app, [&updates, root, window] {
            if (!window) return;
            root->setProperty("updatesOpen", true);
            if (window->windowState() == Qt::WindowMinimized) window->showNormal();
            else window->show();
            window->raise();
            window->requestActivate();
            updates.acknowledgePanelShown();
        });
        QObject::connect(&updates, &bosun::UpdateChecker::updateNotificationRequested, &tray,
                         [&tray, &updates](const QString &version) { tray.notifyUpdate(version, updates.simulation()); });
        QObject::connect(&tray, &bosun::Tray::updateNotificationClicked, &app, [root, window] {
            root->setProperty("updatesOpen", true);
            if (window) {
                window->show();
                window->raise();
                window->requestActivate();
            }
        });
    }
    if (window && !parser.isSet(shotOption) && bosun::Tray::isAvailable()) {
        QApplication::setQuitOnLastWindowClosed(false);
        root->setProperty("hideOnClose", true);
        const auto refresh = [&] { tray.update(window->isVisible(), daemon.running(), backend.profiles(), backend.activeProfile()); };
        QObject::connect(&backend, &bosun::BosunBackend::profilesChanged, &tray, refresh);
        QObject::connect(&languages, &bosun::LanguageSettings::changed, &tray, refresh);
        QObject::connect(window, &QWindow::visibleChanged, &tray, refresh);
        QObject::connect(&daemon, &bosun::DaemonStatus::changed, &tray, refresh);
        QObject::connect(&tray, &bosun::Tray::chosen, &app, [&](bosun::TrayEntry::Action action, const QString &profile) {
            switch (action) {
            case bosun::TrayEntry::Action::SetProfile:
                // The window edits that profile from now on; then galleond is asked to show it (without galleond, it reads the choice at its start).
                if (backend.setProfile(profile).value(QStringLiteral("ok")).toBool())
                    static_cast<void>(daemon.setProfile(profile));
                break;
            case bosun::TrayEntry::Action::ToggleWindow:
                if (window->isVisible()) {
                    window->hide();
                } else {
                    window->show();
                    window->raise();
                    window->requestActivate();
                }
                break;
            case bosun::TrayEntry::Action::StartDaemon:
                static_cast<void>(daemon.start());
                break;
            case bosun::TrayEntry::Action::QuitAndStop:
                static_cast<void>(daemon.stop());
                QApplication::quit();
                break;
            case bosun::TrayEntry::Action::Quit:
                QApplication::quit();
                break;
            }
        });
        if (parser.isSet(minimizedOption) && givenFile.isEmpty())
            window->hide();
        refresh();
        tray.show();
    }

    if (parser.isSet(shotOption)) {
        const QString png = parser.value(shotOption);
        if (!window) {
            qCritical() << "galleon-bosun: no preview window";
            return 1;
        }
        // The context cancels the callback if the window is destroyed.
        QTimer::singleShot(700, window, [window, png] {
            const bool saved = window->grabWindow().save(png);
            if (!saved)
                qCritical().noquote() << "galleon-bosun: cannot save" << png;
            QGuiApplication::exit(saved ? 0 : 1);
        });
    }
    return QGuiApplication::exec();
}
