// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BosunBackend.h"
#include "BrightnessCurveModel.h"
#include "LanguageSettings.h"
#include "DaemonStatus.h"
#include "AppearanceStore.h"
#include "RingStore.h"
#include "KeyCalibration.h"
#include "KeyGlowStore.h"
#include "ScreensaverFollowStore.h"
#include "KeysFxEditor.h"
#include "KeysFxPreviewer.h"
#include "KeysFxStore.h"
#include "ThemeOffer.h"
#include "KeySignalsStore.h"
#include "LightingRestoreStore.h"
#include "NightStateStore.h"
#include <NightMode.h>
#include <KeyGlowAccess.h>
#include <ScreensaverFollowAccess.h>
#include <KeySignalsAccess.h>
#include <LightingRestore.h>
#include "WallpaperLibrary.h"
#include "Required.h"
#include "SvgSamples.h"

#include <AppearanceFile.h>
#include <AppsBackend.h>
#include <KeysFxFile.h>
#include <KeysFxLibrary.h>
#include <LedPositions.h>
#include <BrightnessCurve.h>

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlProperty>
#include <QQmlPropertyMap>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QPointer>
#include <QScopedPointer>
#include <QQuickItem>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <Profiles.h>
#include <QTest>
#include <galleon/keyboard/SvgTexture.h>

#include <algorithm>

namespace {

// Two themes and two pages: the first has an application, a media key and a page key.
QByteArray twoThemes()
{
    return R"({
  "version": 1,
  "home": "main",
  "themes": [
    {"name": "Control", "page": "main", "color": "#ffd600"},
    {"name": "Music", "page": "music", "color": "#e53935"}
  ],
  "pages": {
    "main": {"keys": [
      {"key": 0, "label": "Play", "action": {"type": "media", "command": "play-pause"}},
      {"key": 1, "action": {"type": "app", "desktop": "nothing-like-this.desktop"}},
      {"key": 2, "label": "More", "action": {"type": "page", "page": "music"}}
    ]},
    "music": {"keys": [
      {"key": 11, "label": "Back", "action": {"type": "back"}}
    ], "steam": {"max": 4}}
  }
})";
}

// A program that prints what ffprobe would, in place of ffprobe.
QString fakeProbe(const QString &dir, const QByteArray &json)
{
    QString script = dir + QStringLiteral("/fake-ffprobe");
    QFile file(script);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write("#!/bin/sh\ncat <<'EOF'\n" + json + "\nEOF\n");
    file.close();
    QFile::setPermissions(script, QFile::permissions(script) | QFile::ExeUser);
    return script;
}

// A program in place of FFmpeg: lists an H.264 encoder, and for a conversion runs `body`
// (the last argument is the file to write; its arguments are kept in `<file>.args`).
QString fakeFfmpeg(const QString &dir, const QString &body)
{
    QString script = dir + QStringLiteral("/fake-ffmpeg");
    QFile file(script);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(("#!/bin/sh\ncase \"$*\" in\n  *-encoders*) printf ' V....D libx264 libx264 H.264\\n'; exit 0;;\nesac\n"
                "for last; do :; done\nfor a in \"$@\"; do echo \"$a\" >> \"$last.args\"; done\n" + body + "\n").toUtf8());
    file.close();
    QFile::setPermissions(script, QFile::permissions(script) | QFile::ExeUser);
    return script;
}

QByteArray wideProbe()
{
    return R"({"streams": [{"codec_name": "h264", "width": 1920, "height": 1080, "avg_frame_rate": "24/1"}], "format": {"duration": "12"}})";
}

QByteArray saverPages(const QString &videos, const QString &geometry = QStringLiteral(
                                                 R"("geometry": {"screen_mm": [62.6, 33.0], "key_mm": [13.7, 13.7], "gap_mm": [5.4, 5.4], "screen_to_keys_mm": 5.4},)"))
{
    return (QStringLiteral(R"({"version": 1, "home": "main", "pages": {"main": {"keys": []}}, "screensaver": {)") + geometry
            + QStringLiteral(R"("idle_minutes": 3, "fps": 12, "while_playing": true, "video": [)") + videos + QStringLiteral("]}}"))
        .toUtf8();
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(bytes) == bytes.size();
}

class FakeFilePicker final : public QObject
{
    Q_OBJECT
public:
    QString picturePath;
    QString videoPath;
    Q_INVOKABLE QString picture() { return picturePath; }
    Q_INVOKABLE QString video() { return videoPath; }
    QString themePath;
    QString themeSavePath;
    Q_INVOKABLE QString theme() { return themePath; }
    Q_INVOKABLE QString themeSave(const QString &/*name*/) { return themeSavePath; }
    QStringList wallpaperPaths;
    Q_INVOKABLE QStringList pictures() { return wallpaperPaths; }
};

// The items called `name` among the visual descendants of `item`: the items a Repeater makes are not QObject children of the
// window, only visual ones.
void collectNamed(QQuickItem *item, const QString &name, QList<QQuickItem *> &found)
{
    if (!item)
        return;
    if (item->objectName() == name)
        found.append(item);
    for (QQuickItem *child : item->childItems())
        collectNamed(child, name, found);
}

// An effect of four pictures with a fade of two seconds between each, repeating (the shape of a real effect of pictures).
galleon::keyboard::KeysFx fourPictureEffect(const char *name)
{
    galleon::keyboard::KeysFx effect;
    effect.name = name;
    effect.duration = 8.0;
    effect.loop = true;
    effect.textures = {{"phase-1", svgsamples::LeftRedRightBlue}, {"phase-2", svgsamples::RedSquareInTheMiddle},
                       {"phase-3", svgsamples::HorizontalGradient}, {"phase-4", svgsamples::Triangle}};
    for (std::size_t i = 0; i < 4; ++i)
        effect.keyframes.emplace_back(2.0 * static_cast<double>(i), galleon::keyboard::Rgb{0, 96, 160}, galleon::keyboard::KeysFxBlend::Fade, effect.textures[i].id);
    return effect;
}

QList<QQuickItem *> namedItems(QObject *root, const QString &name)
{
    QList<QQuickItem *> found;
    if (auto *window = qobject_cast<QQuickWindow *>(root))
        collectNamed(window->contentItem(), name, found);
    return found;
}

// The same, but only inside the drawing of the Keyboard tab: the Mode Jeu tab has a drawing of its own, with the same names for its caps.
QList<QQuickItem *> namedItemsInKeyboardTab(QObject *root, const QString &name)
{
    QList<QQuickItem *> found;
    const auto boards = namedItems(root, QStringLiteral("keyboardMap"));
    if (!boards.isEmpty())
        collectNamed(boards.constFirst(), name, found);
    return found;
}

// What galleond's keyboard object is, as far as Bosun can tell: it is asked to read the brightness, and says nothing here.
class KeyboardEndpoint : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.galleoncore.Keyboard")
public:
    int reads = 0;
public Q_SLOTS:
    void ReadBrightness() { ++reads; }
};

// The lighting object of galleond, as far as Bosun can tell: it says that it holds the keyboard, and notes the colours it is given.
// The lights of the key calibration: the keyboard is not involved, only what would be asked of galleond is written down.
class FakeCalibrationLights final : public bosun::CalibrationLights
{
public:
    [[nodiscard]] bool ready() const override { return true; }
    QString showLed(int led, int /*red*/, int /*green*/, int /*blue*/) override
    {
        ledsLit.push_back(led);
        return {};
    }
    QString showAll(int /*red*/, int /*green*/, int /*blue*/) override { return {}; }
    QList<int> ledsLit;
};

class LightingEndpoint : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.galleoncore.Lighting")
public:
    QList<QList<int>> colours;
    QList<QList<int>> ledLists;
public Q_SLOTS:
    [[nodiscard]] QString State() const { return QStringLiteral("holding"); }
    QString Enable(bool /*on*/) { return {}; }
    bool SetColor(int red, int green, int blue) { colours.append({red, green, blue}); return true; }
    bool SetLeds(const QList<int> &values) { ledLists.append(values); return true; }
Q_SIGNALS:
    void stateChanged(const QString &_t1, const QString &_t2); // NOLINT(readability-inconsistent-declaration-parameter-name): moc names them
};

// The key signals interface of galleond, as a fake: what the "Try a signal" panel asks for lands here.
class KeySignalsEndpoint : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.galleoncore.KeySignals")
public:
    struct Call
    {
        QString key;
        int red = 0;
        int green = 0;
        int blue = 0;
        QString effect;
        double seconds = 0;
    };
    QList<Call> sets;
    QStringList clears;
    int clearAlls = 0;
    QString answer; // what Set says: "" when accepted, else why not
public Q_SLOTS:
    QString Set(const QString &key, int red, int green, int blue, const QString &effect, double seconds)
    {
        sets.append({key, red, green, blue, effect, seconds});
        return answer;
    }
    bool Clear(const QString &key)
    {
        clears.append(key);
        return true;
    }
    bool ClearAll()
    {
        ++clearAlls;
        return true;
    }
};

// The window of Bosun on a backend, as the tests of the window make it.
struct ProfileWindow
{
    bosun::LanguageSettings languages{{}};
    QQmlApplicationEngine engine;
    const bosun::DaemonStatus daemon{"/nonexistent/systemctl"};
    const bosun::WallpaperLibrary library;
    QObject *window = nullptr;
    QObject *menu = nullptr;

    ProfileWindow(bosun::BosunBackend &backend, const QString &folder)
        : library({.roots = {}, .userRoot = folder + "/own", .settingsFile = folder + "/galleond.conf"})
    {
        languages.setPreference("en");
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("languages"), QVariant::fromValue(&languages)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        if (!engine.rootObjects().isEmpty()) {
            window = engine.rootObjects().constFirst();
            menu = window->findChild<QObject *>("profileMenu");
        }
    }
    void call(const char *name, const QString &argument) { QVERIFY(QMetaObject::invokeMethod(menu, name, Q_ARG(QVariant, argument))); }
};

QString window_page(const ProfileWindow &w) { return w.window->property("page").toString(); }
QString window_message(const ProfileWindow &w) { return w.window->property("message").toString(); }

class TestBosun : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void fpsDialogGroupsSelectionsAndKeepsApplyVisible() {
        // An in-memory model: this UI test never scans or edits real launchers.
        QQmlEngine engine;
        QQmlComponent fakeComponent(&engine);
        fakeComponent.setData(R"(import QtQml
QtObject {
    property var rows: [
        {id: "common", group: "Commun", label: "Configuration MangoHud et dossier CSV", enabled: true, note: ""},
        {id: "one", group: "Steam · natif", label: "Jeu 1", enabled: true, note: "mangohud %command%"},
        {id: "two", group: "Steam · natif", label: "Jeu 2", enabled: true, note: "mangohud %command%"},
        {id: "future", group: "Heroic · Flatpak", label: "Paramètres généraux · futurs jeux", enabled: true, note: ""},
        {id: "installed", group: "Heroic · Flatpak", label: "Jeu déjà installé", enabled: true, note: ""},
        {id: "unsupported", group: "Lutris · natif", label: "Format non reconnu", enabled: false, note: "Action manuelle nécessaire"}
    ]
    property var results: []
    property bool busy: false
    property string error: ""
    property var applied: []
    signal changed()
    function scan() { changed() }
    function apply(ids) { applied = ids; busy = true; changed() }
    function restore(token) { }
})", QUrl());
        const std::unique_ptr<QObject> fake(fakeComponent.create());
        QVERIFY2(fake, qPrintable(fakeComponent.errorString()));
        // BosunBackend initializes the embedded UI resource.
        const QTemporaryDir folder;
        const bosun::BosunBackend backend(folder.filePath("pages.json"));
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/FpsSetupDialog.qml")));
        const std::unique_ptr<QObject> dialog(component.createWithInitialProperties({{"setup", QVariant::fromValue(fake.get())}}));
        QVERIFY2(dialog, qPrintable(component.errorString()));
        bosun::LanguageSettings languages({});
        languages.setPreference("de");
        QVariant label;
        const QVariantMap steamRow{{"kind", "steam-shortcut"}, {"label", "Mon jeu %1 · hors boutique · compte 42"}};
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "rowLabel", Q_RETURN_ARG(QVariant, label), Q_ARG(QVariant, steamRow)));
        QCOMPARE(label.toString(), QStringLiteral("Mon jeu %1 · ohne Shop · Konto 42"));
        const QVariantMap bottleRow{{"kind", "bottles"}, {"label", "Ma bouteille · toute la bouteille"}};
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "rowLabel", Q_RETURN_ARG(QVariant, label), Q_ARG(QVariant, bottleRow)));
        QCOMPARE(label.toString(), QStringLiteral("Ma bouteille · ganze Flasche"));
        languages.setPreference("en");
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "selectAll", Q_ARG(QVariant, true)));
        QCOMPARE(dialog->property("selectionCount").toInt(), 5);
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "toggleGroup", Q_ARG(QVariant, QStringLiteral("Steam · natif"))));
        QCOMPARE(dialog->property("selectionCount").toInt(), 3);
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "toggleGroup", Q_ARG(QVariant, QStringLiteral("Steam · natif"))));
        QCOMPARE(dialog->property("selectionCount").toInt(), 5);
        auto *window = qobject_cast<QQuickWindow *>(dialog.get());
        QVERIFY(window);
        window->show();
        QTest::qWait(80);
        auto *apply = dialog->findChild<QQuickItem *>("fpsApplySelection");
        QVERIFY(apply);
        const QPointF position = apply->mapToScene(QPointF(0, 0));
        QVERIFY(position.y() >= 0);
        QVERIFY(position.y() + apply->height() <= window->height());
        QVERIFY(!window->grabWindow().isNull());
        const auto screenshot = qEnvironmentVariable("GALLEON_FPS_SETUP_SCREENSHOT");
        if (!screenshot.isEmpty()) QVERIFY(window->grabWindow().save(screenshot));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QCOMPARE(fake->property("applied").toList().size(), 5);
        QVERIFY(!apply->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "selectAll", Q_ARG(QVariant, false)));
        QCOMPARE(dialog->property("selectionCount").toInt(), 0);
    }
    void gamingArtworkGuideLoopsAndStopsWhenHidden() {
        const QTemporaryDir dir;
        galleond::HomeWidgets widgets(nullptr, dir.filePath("widgets.json"), true);
        QVERIFY(widgets.setGameOptions(false, false));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(&widgets)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        QQuickWindow window;
        auto *item = qobject_cast<QQuickItem *>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        item->setSize(QSizeF(900, 700));
        window.resize(900, 700);
        window.show();
        auto *guide = page->findChild<QObject *>("gamingArtworkGuide");
        auto *timer = page->findChild<QObject *>("gamingArtworkGuideTimer");
        QVERIFY(guide);
        QVERIFY(timer);
        QTRY_VERIFY(timer->property("running").toBool());
        QCOMPARE(guide->property("instruction").toString(), QStringLiteral("Appuyez sur la molette de droite"));
        for (int phase = 1; phase <= 13; ++phase) {
            QVERIFY(QMetaObject::invokeMethod(timer, "triggered"));
            QCOMPARE(guide->property("phase").toInt(), phase % 13);
            if (phase == 2) QCOMPARE(guide->property("imageIndex").toInt(), 1);
            if (phase == 4) QCOMPARE(guide->property("imageIndex").toInt(), 2);
            if (phase >= 6 && phase <= 9) QCOMPARE(guide->property("secondsLeft").toInt(), 10 - phase);
            if (phase == 10) QCOMPARE(guide->property("instruction").toString(), QStringLiteral("Image sauvée"));
        }
        QVERIFY(page->setProperty("visible", false));
        QVERIFY(!timer->property("running").toBool());
        QCOMPARE(guide->property("phase").toInt(), 0);
        QVERIFY(page->setProperty("visible", true));
        QTRY_VERIFY(timer->property("running").toBool());
        window.hide();
        QTRY_VERIFY(!timer->property("running").toBool());
    }
    void widgetApplyButtonPublishesTheDraft() {
        const QTemporaryDir dir;
        const auto file = dir.filePath("widgets.json");
        galleond::HomeWidgets widgets(nullptr, file, true);
        QVERIFY(widgets.setCity("Lyon"));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/WidgetsPage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(&widgets)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        auto *apply = page->findChild<QObject *>("applyWidgets");
        QVERIFY(apply);
        QVERIFY(!QFile::exists(file));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QVERIFY(QFile::exists(file));
        QVERIFY(!widgets.pending());
        const galleond::HomeWidgets saved(nullptr, file);
        QCOMPARE(saved.values().value("weatherCity").toString(), QStringLiteral("Lyon"));
    }
    void captureButtonTracksConfirmedStateWithoutProcessFlag() {
        QQmlPropertyMap widgets;
        widgets.insert("windowsCapture", true);
        widgets.insert("pending", false);
        widgets.insert("error", QString());
        widgets.insert("fpsConfig", QVariantMap{});
        widgets.insert("gameConfig", QVariantMap{});
        widgets.insert("gameState", QVariantMap{});
        widgets.insert("recommendedFpsFolder", QStringLiteral("/tmp/fps"));
        widgets.insert("steamLaunchOptions", QString());
        widgets.insert("captureStatus", QVariantMap{{"installed", true}, {"state", "waiting"}});
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(static_cast<QObject *>(&widgets))}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        auto *button = page->findChild<QObject *>("startPresentMon");
        QVERIFY(button);
        QCOMPARE(button->property("text").toString(), QStringLiteral("Prêt — lancez un jeu"));
        QVERIFY(!button->property("enabledLook").toBool());
        widgets.insert("captureStatus", QVariantMap{{"installed", true}, {"state", "capturing"}, {"running", false}});
        QCOMPARE(button->property("text").toString(), QStringLiteral("Arrêter la capture FPS"));
        QVERIFY(button->property("selected").toBool());
        widgets.insert("captureStatus", QVariantMap{{"installed", true}, {"state", "starting"}, {"starting", true}});
        QCOMPARE(button->property("text").toString(), QStringLiteral("Démarrage de la capture FPS…"));
        QVERIFY(!button->property("enabledLook").toBool());
        widgets.insert("captureStatus", QVariantMap{{"installed", true}, {"state", "error"}, {"message", "API inaccessible"}});
        QCOMPARE(button->property("text").toString(), QStringLiteral("Démarrer la capture FPS"));
        QVERIFY(!button->property("selected").toBool());
        QVERIFY(button->property("enabledLook").toBool());
        widgets.insert("captureStatus", QVariantMap{{"state", "offline"}});
        QVERIFY(!button->property("enabledLook").toBool());
        // IPC messages remain in the daemon's language; translate fixed UI text locally.
        const QString message = QStringLiteral("Ready. Start a supported game; capture starts automatically.");
        widgets.insert("captureStatus", QVariantMap{{"installed", true}, {"state", "waiting"}, {"message", message}});
        auto *status = page->findChild<QObject *>("gameCaptureStatus");
        QVERIFY(status);
        bosun::LanguageSettings languages({});
        connect(&languages, &bosun::LanguageSettings::changed, &engine, &QQmlEngine::retranslate);
        languages.setPreference("fr");
        QCOMPARE(status->property("text").toString(), QStringLiteral("Prêt. Lancez un jeu pris en charge ; la capture démarre automatiquement."));
        languages.setPreference("en");
        QCOMPARE(status->property("text").toString(), message);
        QCOMPARE(widgets.value("captureStatus").toMap().value("message").toString(), message);
    }
    void gameTabChoosesTheKeysOfAGameAndSavesThemWithApply() {
        const QTemporaryDir dir;
        const auto file = dir.filePath("widgets.json");
        galleond::HomeWidgets widgets(nullptr, file, true); // NOLINT(misc-const-correctness): QML calls its non-const methods
        // a game with two executables and another game: the menu has two entries, not three
        QVERIFY(widgets.setGameProfile("neurohell.exe", "NeuroHell", ""));
        QVERIFY(widgets.setGameProfile("neurohell-win64-shipping.exe", "NeuroHell", ""));
        QVERIFY(widgets.setGameProfile("cs2.exe", "Counter-Strike 2", ""));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(&widgets)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        QQuickWindow window;
        auto *item = qobject_cast<QQuickItem *>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        item->setSize(QSizeF(900, 700));
        window.resize(900, 700);
        window.show();
        auto *fps = page->findChild<QObject *>("gameKeysFps");
        auto *clear = page->findChild<QObject *>("gameKeysClear");
        auto *apply = page->findChild<QObject *>("applyGameKeys");
        auto *problem = page->findChild<QObject *>("gameKeysProblem");
        QVERIFY(fps && clear && apply && problem);
        QCOMPARE(page->property("gameMenu").toList().size(), 2);
        // keys chosen but no game in the menu: nothing is saved, and the page says so
        QVERIFY(QMetaObject::invokeMethod(fps, "clicked"));
        QCOMPARE(page->property("draftKeys").toStringList(), (QStringList{"W", "A", "S", "D"}));
        QVERIFY(problem->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QVERIFY(!widgets.gameKeysFor("neurohell.exe"));
        // a click on a cap of the drawing adds a key (the cap of the space bar), and a second click takes it away
        const QVariantList caps = QQmlProperty(page->findChild<QObject *>("gameKeysMap"), "map").read().toMap().value("caps").toList();
        int space = -1;
        for (int i = 0; i < caps.size(); ++i)
            if (caps.at(i).toMap().value("usage").toInt() == 44) // the space bar has no legend on the drawing
                space = i;
        QVERIFY(space >= 0);
        QVERIFY(QMetaObject::invokeMethod(page.get(), "clickCap", Q_ARG(QVariant, space)));
        QCOMPARE(page->property("draftKeys").toStringList(), (QStringList{"W", "A", "S", "D", "Space"}));
        QVERIFY(QMetaObject::invokeMethod(page.get(), "clickCap", Q_ARG(QVariant, space)));
        QCOMPARE(page->property("draftKeys").toStringList(), (QStringList{"W", "A", "S", "D"}));
        // choose the game in the menu: Apply saves the keys for EVERY executable of it, and for no other game
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("neurohell"))));
        QCOMPARE(page->property("draftKeys").toStringList(), QStringList()); // none saved yet: the draft starts empty
        QVERIFY(QMetaObject::invokeMethod(fps, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        for (const char *process : {"neurohell.exe", "neurohell-win64-shipping.exe"}) {
            const auto saved = widgets.gameKeysFor(process);
            if (!saved) {
                QFAIL(process);
                return;
            }
            QCOMPARE(saved->keys, (std::vector<std::string>{"W", "A", "S", "D"}));
        }
        QVERIFY(!widgets.gameKeysFor("cs2.exe"));
        // choosing the other game and coming back brings the saved keys back; "No key" then Apply takes them away from both executables
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("counter-strike 2"))));
        QCOMPARE(page->property("draftKeys").toStringList(), QStringList());
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("neurohell"))));
        QCOMPARE(page->property("draftKeys").toStringList(), (QStringList{"W", "A", "S", "D"}));
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QVERIFY(!widgets.gameKeysFor("neurohell.exe"));
        QVERIFY(!widgets.gameKeysFor("neurohell-win64-shipping.exe"));
    }
    void gameTabChoosesTheEffectOfAGameFromTheLibraryAndSavesItWithApplyAlongsideTheKeys() {
        const QTemporaryDir dir;
        galleond::HomeWidgets widgets(nullptr, dir.filePath("widgets.json"), true); // NOLINT(misc-const-correctness): QML calls its non-const methods
        QVERIFY(widgets.setGameProfile("neurohell.exe", "NeuroHell", ""));
        QVERIFY(widgets.setGameProfile("neurohell-win64-shipping.exe", "NeuroHell", ""));
        QVERIFY(widgets.setGameProfile("cs2.exe", "Counter-Strike 2", ""));
        const QString folder = dir.filePath("keys-fx");
        galleon::keyboard::KeysFx effect;
        effect.name = "Ocean";
        effect.duration = 10.0;
        effect.keyframes = {{0.0, {0, 0, 100}, galleon::keyboard::KeysFxBlend::Step}};
        QString file;
        QVERIFY(galleond::saveKeysFx(folder, effect, &file).isEmpty());
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        bosun::KeysFxPreviewer previewer(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties(
            {{"widgets", QVariant::fromValue(&widgets)}, {"keysFx", QVariant::fromValue(&effects)}, {"keysFxPreviewer", QVariant::fromValue(&previewer)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        QQuickWindow window;
        auto *item = qobject_cast<QQuickItem *>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        item->setSize(QSizeF(900, 700));
        window.resize(900, 700);
        window.show();
        auto *fps = page->findChild<QObject *>("gameKeysFps");
        auto *apply = page->findChild<QObject *>("applyGameKeys");
        auto *problem = page->findChild<QObject *>("gameKeysProblem");
        QVERIFY(fps && apply && problem);
        // the library effects are the choices (and "no effect" is always there)
        QCOMPARE(page->property("libraryEffects").toList().size(), 1);
        // the effects that come with the program are offered too, except the ones already in the library; choosing one saves it there and chooses it
        const QStringList presets = effects.presetNames();
        QVERIFY(presets.size() > 1);
        const auto presetOptions = namedItems(&window, QStringLiteral("gameEffectPreset"));
        QCOMPARE(presetOptions.size(), presets.size());
        int offered = 0;
        for (auto *option : presetOptions)
            offered += option->isVisible() ? 1 : 0;
        // the menu is closed: nothing of it shows, so open it to see which ones it offers
        QVERIFY(page->setProperty("effectMenuOpen", true));
        offered = 0;
        for (auto *option : presetOptions)
            offered += option->isVisible() ? 1 : 0;
        QCOMPARE(offered, presets.size() - 1); // Ocean is already there
        const int other = presets.constFirst() == QStringLiteral("Ocean") ? 1 : 0;
        QVERIFY(QMetaObject::invokeMethod(page.get(), "choosePreset", Q_ARG(QVariant, other)));
        QCOMPARE(page->property("libraryEffects").toList().size(), 2);
        QCOMPARE(page->property("draftEffectLabel").toString(), presets.at(other));
        QCOMPARE(page->property("draftEffect").toString(), effects.lastFile());
        QVERIFY(galleond::removeKeysFx(folder, effects.lastFile()).isEmpty());
        effects.refresh();
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseEffect", Q_ARG(QVariant, QString())));
        // the drawing PREVIEWS the effect that is chosen, with the keys of the game over it, and nothing real changes
        QVERIFY(!previewer.loaded());
        QVERIFY(page->property("effectLamps").toMap().isEmpty());
        QVERIFY(page->setProperty("draftKeys", QVariantList{QStringLiteral("W")}));
        const QVariantMap onlyTheKeys = page->property("shownLamps").toMap();
        QVERIFY(!onlyTheKeys.isEmpty());
        for (const QVariant &colour : onlyTheKeys)
            QCOMPARE(colour.toString(), QStringLiteral("#ff7800")); // no effect: only the keys of the game are lit
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseEffect", Q_ARG(QVariant, file)));
        QVERIFY(previewer.loaded());
        QCOMPARE(previewer.file(), file);
        QVERIFY(page->property("previewing").toBool());
        QVERIFY(!page->property("effectLamps").toMap().isEmpty());
        const QVariantMap shown = page->property("shownLamps").toMap();
        QVERIFY(shown.size() > onlyTheKeys.size()); // the effect lights the other keys
        int gameKeys = 0;
        int effectKeys = 0;
        for (const QVariant &colour : shown) {
            gameKeys += colour.toString() == QStringLiteral("#ff7800") ? 1 : 0;
            effectKeys += colour.toString() == QStringLiteral("#000064") ? 1 : 0;
        }
        QCOMPARE(gameKeys, onlyTheKeys.size()); // the keys of the game stay lit over the effect
        QVERIFY(effectKeys > 0);
        QVERIFY(!widgets.gameEffectFor("neurohell.exe")); // looking is not saving
        QVERIFY(!QFile::exists(QDir(folder).filePath("active.keys-fx"))); // and it is not played: that is galleond's file
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseEffect", Q_ARG(QVariant, QString())));
        QVERIFY(!previewer.loaded()); // no effect for the game: nothing previewed
        QVERIFY(page->property("effectLamps").toMap().isEmpty());
        QVERIFY(page->setProperty("draftKeys", QVariantList{}));
        // an effect chosen but no game in the menu: nothing is saved, and the page says so
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseEffect", Q_ARG(QVariant, file)));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QVERIFY(!widgets.gameEffectFor("neurohell.exe"));
        QVERIFY(problem->property("text").toString().contains(QStringLiteral("save this effect")));
        // choose the game: Apply saves the effect for EVERY executable of it, and for no other game
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("neurohell"))));
        QCOMPARE(page->property("draftEffect").toString(), QString()); // none saved yet: the draft starts empty
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseEffect", Q_ARG(QVariant, file)));
        QCOMPARE(page->property("draftEffectLabel").toString(), QStringLiteral("Ocean"));
        QVERIFY(QMetaObject::invokeMethod(fps, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        for (const char *process : {"neurohell.exe", "neurohell-win64-shipping.exe"})
            QCOMPARE(widgets.gameEffectFor(process).value_or(QString()), file);
        QVERIFY(!widgets.gameEffectFor("cs2.exe"));
        QVERIFY(widgets.gameKeysFor("neurohell.exe").has_value()); // the keys were saved with it
        // another game starts without it, and coming back brings the saved effect back
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("counter-strike 2"))));
        QCOMPARE(page->property("draftEffect").toString(), QString());
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("neurohell"))));
        QCOMPARE(page->property("draftEffect").toString(), file);
        // an effect that is no longer in the library is named by its file, and kept until the person changes it
        QVERIFY(galleond::removeKeysFx(folder, file).isEmpty());
        effects.refresh();
        QVERIFY(page->property("draftEffectLabel").toString().contains(file));
        QVERIFY(widgets.gameEffectFor("neurohell.exe").has_value());
        // "no effect" then Apply takes it away from both executables and keeps the keys
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseEffect", Q_ARG(QVariant, QString())));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QVERIFY(!widgets.gameEffectFor("neurohell.exe"));
        QVERIFY(!widgets.gameEffectFor("neurohell-win64-shipping.exe"));
        QVERIFY(widgets.gameKeysFor("neurohell.exe").has_value());
    }
    void gameTabGivesKeysToAnInstalledGameThatWasNeverLaunchedAndTheGameFindsThemByItsTitle() {
        const QTemporaryDir dir;
        galleond::HomeWidgets widgets(nullptr, dir.filePath("widgets.json"), true); // NOLINT(misc-const-correctness): QML calls its non-const methods
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(&widgets)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        QQuickWindow window;
        auto *item = qobject_cast<QQuickItem *>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        item->setSize(QSizeF(900, 700));
        window.resize(900, 700);
        window.show();
        // the games found on the computer are entries of the menu (the titles are given here: the real scan reads the machine)
        QVERIFY(page->setProperty("installedTitles", QStringList{"Hades", "Celeste"}));
        QCOMPARE(page->property("gameMenu").toList().size(), 2);
        QVERIFY(QMetaObject::invokeMethod(page.get(), "chooseGame", Q_ARG(QVariant, QStringLiteral("hades"))));
        auto *fps = page->findChild<QObject *>("gameKeysFps");
        auto *apply = page->findChild<QObject *>("applyGameKeys");
        QVERIFY(fps && apply);
        QVERIFY(QMetaObject::invokeMethod(fps, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        // when Hades runs, whatever its executable is called, its title finds the keys; another game finds none
        const auto found = widgets.gameKeysFor("hades.exe", "Hades");
        if (!found) {
            QFAIL("the keys of the installed game were not found by its title");
            return;
        }
        QCOMPARE(found->keys, (std::vector<std::string>{"W", "A", "S", "D"}));
        QVERIFY(!widgets.gameKeysFor("celeste.exe", "Celeste"));
        QVERIFY(!widgets.gameKeysFor("hades.exe", {}));
        // the game is now one entry (its profile carries its title), not two
        QVERIFY(page->setProperty("installedTitles", QStringList{"Hades", "Celeste"}));
        QCOMPARE(page->property("gameMenu").toList().size(), 2);
    }
    void gameTabAppliesItsOwnFields() {
        const QTemporaryDir dir;
        const auto file = dir.filePath("widgets.json");
        galleond::HomeWidgets widgets(nullptr, file, true);
        QVERIFY(widgets.setGameOptions(false, false));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(&widgets)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        const auto setField = [&](const char *name, const QString &value) {
            auto *field = page->findChild<QObject *>(name);
            return field && field->setProperty("value", value);
        };
        QVERIFY(setField("gameFpsSource", dir.path()));
        QVERIFY(setField("gameProfileProcess", "cs2"));
        QVERIFY(setField("gameProfileTitle", "Counter-Strike 2"));
        QVERIFY(setField("gameProfileImage", dir.filePath("art.png")));
        QVERIFY(!QFile::exists(file));
        auto *apply = page->findChild<QObject *>("applyGameMode");
        QVERIFY(apply);
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QVERIFY(!widgets.pending());
        const galleond::HomeWidgets saved(nullptr, file);
        QCOMPARE(saved.fpsConfig().value("source").toString(), dir.path());
        QVERIFY(!saved.gameConfig().value("automatic").toBool());
        QCOMPARE(saved.gameConfig().value("profiles").toMap().value("cs2").toMap().value("title").toString(), QStringLiteral("Counter-Strike 2"));
        QVERIFY(!page->findChild<QObject *>("applyWidgets"));
    }
    void gameArtworkApplyNearImageSavesTheSameDraftAsTopApply() {
        const QTemporaryDir dir;
        const QString file = dir.filePath("widgets.json");
        const QString picture = dir.filePath("neurohell.png");
        QImage image(720, 384, QImage::Format_RGB32);
        image.fill(Qt::darkRed);
        QVERIFY(image.save(picture));
        // QML invokes the non-const setGameProfile()/apply() methods through QObject.
        galleond::HomeWidgets widgets(nullptr, file, true); // NOLINT(misc-const-correctness)
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/GameModePage.qml")));
        const std::unique_ptr<QObject> page(component.createWithInitialProperties({{"widgets", QVariant::fromValue(&widgets)}}));
        QVERIFY2(page, qPrintable(component.errorString()));
        const auto setField = [&](const char *name, const QString &value) {
            auto *field = page->findChild<QObject *>(name);
            return field && field->setProperty("value", value);
        };
        QVERIFY(setField("gameProfileProcess", "neurohell.exe"));
        QVERIFY(setField("gameProfileTitle", "NeuroHell"));
        QVERIFY(setField("gameProfileImage", picture));
        QVERIFY(!QFile::exists(file));
        auto *top = page->findChild<QObject *>("applyGameMode");
        auto *nearArtwork = page->findChild<QObject *>("applyGameArtwork");
        QVERIFY(top);
        QVERIFY(nearArtwork);
        QVERIFY(QMetaObject::invokeMethod(nearArtwork, "clicked"));
        QVERIFY(!widgets.pending());
        QVERIFY(QFile::exists(file));
        const galleond::HomeWidgets saved(nullptr, file);
        const auto profile = saved.gameConfig().value("profiles").toMap().value("neurohell.exe").toMap();
        QCOMPARE(profile.value("title").toString(), QStringLiteral("NeuroHell"));
        QCOMPARE(profile.value("image").toString(), picture);
    }
    void browseComesFirstAndImportsOnlyWhenAFileIsChosen()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const QString picture = dir.filePath("my picture.png");
        QImage image(720, 384, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(picture));
        const QString video = dir.filePath("my video.mp4");
        QVERIFY(writeFile(video, "fake video"));
        const auto backend = std::make_unique<bosun::BosunBackend>(file, bosun::BosunBackend::Tools{.ffprobe = fakeProbe(dir.path(), wideProbe()),
                                         .thumbnailFolder = dir.filePath("thumbs")});
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const auto library = std::make_unique<bosun::WallpaperLibrary>(bosun::WallpaperLibrary::Places{.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        FakeFilePicker picker;
        picker.picturePath = picture;
        picker.videoPath = video;
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(backend.get()));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(library.get()));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(library.get()));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(backend.get())},
                                     {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(library.get())},
                                     {QStringLiteral("filePicker"), QVariant::fromValue(&picker)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().constFirst();
        root->setProperty("currentTab", root->property("tabs").toList().size() - 5); // the wallpapers: before the widgets, gaming, screensavers and dials
        auto *pictureButton = root->findChild<QQuickItem *>("browseWallpaper");
        auto *videoButton = root->findChild<QQuickItem *>("browseScreensaver");
        QVERIFY(pictureButton);
        QVERIFY(videoButton);
        const auto *pictureField = root->findChild<QQuickItem *>("wallpaperPath");
        const auto *videoField = root->findChild<QQuickItem *>("screensaverPath");
        QVERIFY(pictureField);
        QVERIFY(videoField);
        QTRY_VERIFY(pictureButton->x() < pictureField->x());
        QTRY_VERIFY(videoButton->x() < videoField->x());
        QVERIFY(QMetaObject::invokeMethod(pictureButton, "clicked"));
        QCOMPARE(library->candidate().value("chosen").toString(), picture);
        QCOMPARE(library->candidate().value("state").toString(), QStringLiteral("ready"));
        const auto *crop = root->findChild<QQuickItem *>("wallpaperCrop");
        QVERIFY(crop);
        QTRY_VERIFY(crop->isVisible());
        picker.picturePath.clear(); // cancel preserves the existing preview
        QVERIFY(QMetaObject::invokeMethod(pictureButton, "clicked"));
        QCOMPARE(library->candidate().value("chosen").toString(), picture);
        root->setProperty("currentTab", root->property("tabs").toList().size() - 2); // the screensavers: before the dials
        QVERIFY(QMetaObject::invokeMethod(videoButton, "clicked"));
        QCOMPARE(backend->candidate().value("path").toString(), video);
        picker.videoPath.clear();
        QVERIFY(QMetaObject::invokeMethod(videoButton, "clicked"));
        QCOMPARE(backend->candidate().value("path").toString(), video);
    }

    void aThemeFileChosenInTheNewTabIsInstalledAndShown()
    {
        const QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.filePath("source")));
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString source = dir.filePath("source/pages.json");
        QVERIFY(writeFile(source, R"({"version": 1, "home": "mine",
            "themes": [{"name": "Mine", "page": "mine", "color": "#336699"}],
            "pages": {"mine": {"keys": [{"key": 0, "label": "Next", "action": {"type": "media", "command": "next"}}]}}})"));
        bosun::BosunBackend from(source, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        const QVariantMap exported = from.exportTheme(0, dir.filePath("mine"), {{"author", "A. Person"}, {"license", "CC-BY-SA-4.0"}});
        QVERIFY(exported.value("ok").toBool());

        const QString target = dir.filePath("target/pages.json");
        QVERIFY(writeFile(target, twoThemes()));
        const auto backend = std::make_unique<bosun::BosunBackend>(target, bosun::BosunBackend::Tools{.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent",
            .thumbnailFolder = dir.filePath("thumbs"), .wallpaperRoot = dir.filePath("wallpapers")});
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const auto library = std::make_unique<bosun::WallpaperLibrary>(bosun::WallpaperLibrary::Places{.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        FakeFilePicker picker;
        picker.themePath = exported.value("file").toString();
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(backend.get()));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(library.get()));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(library.get()));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(backend.get())},
                                     {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(library.get())},
                                     {QStringLiteral("filePicker"), QVariant::fromValue(&picker)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().constFirst();
        root->setProperty("currentTab", backend->themes().size()); // the "+" tab
        auto *button = root->findChild<QQuickItem *>("importTheme");
        QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(backend->themes().size(), 3);
        QCOMPARE(root->property("currentTab").toInt(), 2); // the window shows the new tab
        QVERIFY(!root->property("messageIsError").toBool());

        picker.themePath = dir.filePath("none.gctheme"); // a file that is not there: said, nothing added
        root->setProperty("currentTab", backend->themes().size());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(backend->themes().size(), 3);
        QVERIFY(root->property("messageIsError").toBool());

        picker.themePath.clear(); // cancelled: nothing happens
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(backend->themes().size(), 3);
    }

    void aTabIsExportedFromItsEditor()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const auto backend = std::make_unique<bosun::BosunBackend>(file, bosun::BosunBackend::Tools{.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent",
                                                                                                .thumbnailFolder = dir.filePath("thumbs")});
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const auto library = std::make_unique<bosun::WallpaperLibrary>(bosun::WallpaperLibrary::Places{.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        FakeFilePicker picker;
        picker.themeSavePath = dir.filePath("music");
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(backend.get()));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(library.get()));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(library.get()));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(backend.get())},
                                     {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(library.get())},
                                     {QStringLiteral("filePicker"), QVariant::fromValue(&picker)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().constFirst();
        root->setProperty("currentTab", 1);
        auto *editor = root->findChild<QQuickItem *>("tabEditor");
        auto *button = root->findChild<QQuickItem *>("exportTheme");
        QVERIFY(editor);
        QVERIFY(button);
        QVERIFY(!button->property("enabledLook").toBool()); // no author yet
        editor->setProperty("author", "A. Person");
        QVERIFY(button->property("enabledLook").toBool());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY2(QFile::exists(dir.filePath("music.gctheme")), "the file is made with its extension");
        QVERIFY(!root->property("messageIsError").toBool());
    }

    void wallpapersChosenInTheEditorGoIntoTheExportedTheme()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        QImage wallpaper(1200, 700, QImage::Format_RGB32);
        wallpaper.fill(Qt::darkMagenta);
        const QString picture = dir.filePath("bg.png");
        QVERIFY(wallpaper.save(picture));
        const auto backend = std::make_unique<bosun::BosunBackend>(file, bosun::BosunBackend::Tools{.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent",
                                                                                                .thumbnailFolder = dir.filePath("thumbs")});
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const auto library = std::make_unique<bosun::WallpaperLibrary>(bosun::WallpaperLibrary::Places{.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        FakeFilePicker picker;
        picker.themeSavePath = dir.filePath("music");
        picker.wallpaperPaths = {picture, picture, dir.filePath("bg.png")}; // the same file three times: kept once
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(backend.get()));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(library.get()));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(library.get()));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(backend.get())},
                                     {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(library.get())},
                                     {QStringLiteral("filePicker"), QVariant::fromValue(&picker)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().constFirst();
        root->setProperty("currentTab", 1);
        auto *editor = root->findChild<QQuickItem *>("tabEditor");
        auto *add = root->findChild<QQuickItem *>("addThemeWallpapers");
        auto *button = root->findChild<QQuickItem *>("exportTheme");
        QVERIFY(editor);
        QVERIFY(add);
        QVERIFY(button);
        editor->setProperty("author", "A. Person");
        QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
        QCOMPARE(editor->property("wallpapers").toList().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY2(QFile::exists(dir.filePath("music.gctheme")), "the theme is exported");
        QFile exported(dir.filePath("music.gctheme"));
        QVERIFY(exported.open(QIODevice::ReadOnly));
        const QByteArray bytes = exported.readAll();
        QVERIFY(bytes.contains("wallpapers/wallpaper-01.jpg")); // stored entries: the name is readable in the file
        root->setProperty("currentTab", 0); // another tab: the list is forgotten
        QCOMPARE(editor->property("wallpapers").toList().size(), 0);
    }

    void aTabCanHaveItsOwnWallpaperAndGiveItBack()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        QImage picture(1800, 900, QImage::Format_RGB32);
        picture.fill(Qt::darkCyan);
        const QString source = dir.filePath("my picture.png");
        QVERIFY(picture.save(source));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs"),
                                           .wallpaperRoot = dir.filePath("wallpapers")});
        QVERIFY(backend.themes().at(1).toMap().value("wallpaper").toString().isEmpty());

        QCOMPARE(backend.setThemeWallpaper(1, source), QString());
        QCOMPARE(backend.themes().at(1).toMap().value("wallpaper").toString(), QStringLiteral("music/music-tab.jpg"));
        QVERIFY(backend.themes().at(0).toMap().value("wallpaper").toString().isEmpty()); // the other tab keeps the user's own
        const QImage saved(dir.filePath("wallpapers/music/music-tab.jpg"));
        QVERIFY(!saved.isNull());
        QVERIFY(saved.width() <= 720 && saved.height() <= 384); // shrunk to the screen

        QCOMPARE(backend.clearThemeWallpaper(1), QString());
        QVERIFY(backend.themes().at(1).toMap().value("wallpaper").toString().isEmpty());
    }

    void somethingThatIsNotAPictureIsNotMadeAWallpaper()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const QString notAPicture = dir.filePath("notes.txt");
        QVERIFY(writeFile(notAPicture, "just text"));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs"),
                                           .wallpaperRoot = dir.filePath("wallpapers")});
        QVERIFY(!backend.setThemeWallpaper(1, notAPicture).isEmpty());
        QVERIFY(!backend.setThemeWallpaper(1, dir.filePath("missing.png")).isEmpty());
        QVERIFY(!backend.setThemeWallpaper(9, notAPicture).isEmpty()); // no such tab
        QVERIFY(backend.themes().at(1).toMap().value("wallpaper").toString().isEmpty());
        QVERIFY(!QDir(dir.filePath("wallpapers/music")).exists());
    }

    void thePictureChosenInTheEditorBecomesTheWallpaperOfTheTab()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        QImage picture(720, 384, QImage::Format_RGB32);
        picture.fill(Qt::darkGreen);
        const QString source = dir.filePath("bg.png");
        QVERIFY(picture.save(source));
        const auto backend = std::make_unique<bosun::BosunBackend>(file, bosun::BosunBackend::Tools{.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent",
                                                                                                .thumbnailFolder = dir.filePath("thumbs"),
                                                                                                .wallpaperRoot = dir.filePath("wallpapers")});
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const auto library = std::make_unique<bosun::WallpaperLibrary>(bosun::WallpaperLibrary::Places{.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        FakeFilePicker picker;
        picker.picturePath = source;
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(backend.get()));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(library.get()));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(library.get()));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(backend.get())},
                                     {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(library.get())},
                                     {QStringLiteral("filePicker"), QVariant::fromValue(&picker)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().constFirst();
        root->setProperty("currentTab", 1);
        auto *choose = root->findChild<QQuickItem *>("chooseTabWallpaper");
        auto *clear = root->findChild<QQuickItem *>("clearTabWallpaper");
        QVERIFY(choose);
        QVERIFY(clear);
        QVERIFY(!clear->property("enabledLook").toBool()); // nothing to give back yet
        QVERIFY(QMetaObject::invokeMethod(choose, "clicked"));
        QCOMPARE(backend->themes().at(1).toMap().value("wallpaper").toString(), QStringLiteral("music/music-tab.jpg"));
        QVERIFY(!root->property("messageIsError").toBool());
        QTRY_VERIFY(clear->property("enabledLook").toBool());
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QVERIFY(backend->themes().at(1).toMap().value("wallpaper").toString().isEmpty());
        picker.picturePath.clear(); // cancelled: nothing happens
        QVERIFY(QMetaObject::invokeMethod(choose, "clicked"));
        QVERIFY(backend->themes().at(1).toMap().value("wallpaper").toString().isEmpty());
    }

    void themesAreTheTabs()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QVERIFY2(backend.problem().isEmpty(), qPrintable(backend.problem()));
        const QVariantList themes = backend.themes();
        QCOMPARE(themes.size(), 2);
        QCOMPARE(themes.at(0).toMap().value("name").toString(), QStringLiteral("Control"));
        QCOMPARE(themes.at(1).toMap().value("page").toString(), QStringLiteral("music"));
        QCOMPARE(themes.at(1).toMap().value("color").toString(), QStringLiteral("#e53935"));
    }

    void anApplicationKeyIsMissingItsApplicationOnlyWhileTheApplicationIsNotInstalled()
    {
        const QTemporaryDir dir;
        const QString data = dir.filePath("share");
        QVERIFY(QDir().mkpath(data + "/applications"));
        QVERIFY(writeFile(data + "/applications/present-tool.desktop",
                          "[Desktop Entry]\nType=Application\nName=Present Tool\nExec=present-tool\n"));
        qputenv("XDG_DATA_HOME", data.toUtf8());
        qputenv("XDG_DATA_DIRS", data.toUtf8());
        const auto restore = qScopeGuard([] {
            qunsetenv("XDG_DATA_HOME");
            qunsetenv("XDG_DATA_DIRS");
        });
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main", "pages": {"main": {"keys": [
            {"key": 0, "action": {"type": "app", "desktop": "present-tool.desktop"}},
            {"key": 1, "action": {"type": "app", "desktop": "absent-tool.desktop"}}]}}})"));
        const bosun::BosunBackend backend(file);
        const QVariantList keys = backend.keys("main");
        QVERIFY(!keys.at(0).toMap().value("appMissing").toBool());
        QVERIFY(keys.at(1).toMap().value("appMissing").toBool());
    }

    void openingTheKeyboardTabAsksGalleondToReadTheBrightnessAgain()
    {
        // galleond as another program: its own connection to the bus, with the name Bosun looks for and the keyboard object.
        const QString connectionName = QStringLiteral("fake-galleond-for-the-keyboard-tab");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
        KeyboardEndpoint endpoint;
        QVERIFY(bus.registerObject("/org/galleoncore/Keyboard", &endpoint, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(bosun::DaemonStatus::BusName));
        const auto cleanUp = qScopeGuard([&] {
            bus.unregisterObject("/org/galleoncore/Keyboard");
            bus.unregisterService(bosun::DaemonStatus::BusName);
            QDBusConnection::disconnectFromBus(connectionName);
        });

        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.running(), 3000);
        QTest::qWait(300); // the read made when the daemon appeared
        const int before = endpoint.reads;

        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard tab: after the two themes and the "+" tab
        QTRY_COMPARE_WITH_TIMEOUT(endpoint.reads, before + 1, 3000);
        QVERIFY(root->setProperty("currentTab", 0)); // another tab asks for nothing
        QTest::qWait(300);
        QCOMPARE(endpoint.reads, before + 1);
        QVERIFY(root->setProperty("currentTab", 3)); // and every time the keyboard tab is opened
        QTRY_COMPARE_WITH_TIMEOUT(endpoint.reads, before + 2, 3000);
    }

    void aPageHasTwelveKeysAndSaysWhatTheyDo()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        const QVariantList keys = backend.keys("main");
        QCOMPARE(keys.size(), 12);
        const QVariantMap play = keys.at(0).toMap();
        QCOMPARE(play.value("kind").toString(), QStringLiteral("media"));
        QCOMPARE(play.value("label").toString(), QStringLiteral("Play"));
        QCOMPARE(play.value("detail").toString(), QStringLiteral("play / pause"));
        QVERIFY(!play.value("empty").toBool());
        // An application that is not installed is shown by the name of its file.
        const QVariantMap app = keys.at(1).toMap();
        QCOMPARE(app.value("kind").toString(), QStringLiteral("app"));
        QCOMPARE(app.value("label").toString(), QStringLiteral("nothing-like-this.desktop"));
        QVERIFY(app.value("appMissing").toBool()); // and the window says it is not installed
        QVERIFY(!play.value("appMissing").toBool()); // only an application key can miss its application
        QCOMPARE(keys.at(2).toMap().value("detail").toString(), QStringLiteral("music"));
        QVERIFY(keys.at(3).toMap().value("empty").toBool());
        QCOMPARE(keys.at(3).toMap().value("kind").toString(), QStringLiteral("empty"));
        QVERIFY(backend.keys("no-such-page").isEmpty());
    }

    void whatTheModuleAddsIsSaid()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QVERIFY(backend.autoFill("main").isEmpty());
        QVERIFY(backend.autoFill("music").contains("Steam"));
        QVERIFY(backend.autoFill("no-such-page").isEmpty());
    }

    void everyKeyHasItsPicture()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        for (const int key : {0, 1, 3, 11}) {
            const QPixmap tile = backend.tile("main", key);
            QCOMPARE(tile.size(), QSize(160, 160));
        }
        // A key with a label is not drawn like an empty one.
        QVERIFY(backend.tile("main", 0).toImage() != backend.tile("main", 3).toImage());
        // Nothing to show: an empty key, never a crash or a null picture.
        QCOMPARE(backend.tile("no-such-page", 0).size(), QSize(160, 160));
        QCOMPARE(backend.tile("main", 12).size(), QSize(160, 160));
        QCOMPARE(backend.tile("main", -1).size(), QSize(160, 160));
    }

    void theProviderReadsPageAndKeyFromTheUrl()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        bosun::TileProvider provider(&backend);
        QSize size;
        const QPixmap labelled = provider.requestPixmap("main/0?r=3", &size, {});
        QCOMPARE(size, QSize(160, 160));
        QVERIFY(labelled.toImage() == backend.tile("main", 0).toImage());
        // Bad identifiers give an empty key.
        for (const QString &id : {QString(), QStringLiteral("main"), QStringLiteral("main/x"), QStringLiteral("/3"), QStringLiteral("main/99")}) {
            const QPixmap blank = provider.requestPixmap(id, &size, {});
            QCOMPARE(size, QSize(160, 160));
            QVERIFY(blank.toImage() == backend.tile("main", 3).toImage() || blank.toImage() == backend.tile("no-such-page", 0).toImage());
        }
    }

    void aBrokenFileIsReportedAndShowsNothing()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main", "pages": {"main": {"keys": [{"key": 99}]}}})"));
        const bosun::BosunBackend backend(file);
        QVERIFY(!backend.problem().isEmpty());
        QVERIFY(backend.themes().isEmpty());
        QVERIFY(backend.keys("main").isEmpty());
        QCOMPARE(backend.tile("main", 0).size(), QSize(160, 160));
    }

    void aMissingFileShowsTheBuiltInPages()
    {
        const QTemporaryDir dir;
        const bosun::BosunBackend backend(dir.filePath("none.json"));
        QVERIFY2(backend.problem().isEmpty(), qPrintable(backend.problem()));
        QCOMPARE(backend.keys("main").size(), 12);
    }

    void aChangeOnDiskIsSeen()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        const int before = backend.revision();
        QSignalSpy changed(&backend, &bosun::BosunBackend::changed);
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main", "pages": {"main": {"keys": []}}})"));
        QVERIFY(changed.wait(3000));
        QVERIFY(backend.revision() > before);
        QVERIFY(backend.themes().isEmpty());
        // The file replaced as an editor does (new file, then renamed over): still watched.
        QVERIFY(writeFile(file + ".new", twoThemes()));
        QVERIFY(QFile::remove(file));
        QVERIFY(QFile::rename(file + ".new", file));
        changed.clear();
        QTRY_VERIFY_WITH_TIMEOUT(backend.themes().size() == 2, 3000);
    }

    void theScreensaverIsOffWithoutGeometryOrVideo()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend nothing(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        QVERIFY(!nothing.screensaver().value("enabled").toBool());
        QVERIFY(!nothing.screensaver().value("hasGeometry").toBool());
        QVERIFY(nothing.screensaver().value("videos").toList().isEmpty());
        QVERIFY(nothing.screensaver().value("canvas").toString().isEmpty());

        // Geometry but no video: still off, and the size of the picture is known.
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main", "pages": {"main": {"keys": []}}, "screensaver": {
            "geometry": {"screen_mm": [62.6, 33.0], "key_mm": [13.7, 13.7], "gap_mm": [5.4, 5.4], "screen_to_keys_mm": 5.4}}})"));
        const bosun::BosunBackend noVideo(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        QVERIFY(noVideo.screensaver().value("hasGeometry").toBool());
        QVERIFY(!noVideo.screensaver().value("enabled").toBool());
        QCOMPARE(noVideo.screensaver().value("canvas").toString(), QStringLiteral("720 × 1258"));
    }

    void theSettingsAndTheVideosAreListed()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("night.mp4"), "not really a video"));
        QVERIFY(writeFile(dir.filePath("notes.txt"), "not a video at all"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"({"file": "night.mp4", "title": "Night"}, {"file": "gone.mp4"}, {"file": "notes.txt"})")));
        const bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        const QVariantMap saver = backend.screensaver();
        QVERIFY(saver.value("enabled").toBool());
        QCOMPARE(saver.value("idleMinutes").toInt(), 3);
        QCOMPARE(saver.value("fps").toInt(), 12);
        QVERIFY(saver.value("whilePlaying").toBool());
        const QVariantList videos = saver.value("videos").toList();
        QCOMPARE(videos.size(), 3);
        const QVariantMap first = videos.at(0).toMap();
        QCOMPARE(first.value("title").toString(), QStringLiteral("Night"));
        QCOMPARE(first.value("name").toString(), QStringLiteral("night.mp4"));
        QVERIFY(first.value("found").toBool());
        QVERIFY(first.value("notes").toStringList().isEmpty()); // without ffprobe nothing is known, so nothing to say
        QVERIFY(saver.value("probeMissing").toBool());
        // A missing file and a file that is not a video are said, not hidden.
        for (const int index : {1, 2}) {
            const QVariantMap missing = videos.at(index).toMap();
            QVERIFY(!missing.value("found").toBool());
            QCOMPARE(missing.value("notes").toStringList().size(), 1);
        }
    }

    void whatFfprobeSaysIsShownWithItsWarnings()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("tall.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"({"file": "tall.mp4"})")));
        // 640 x 640 and 10 fps: square for a tall picture, below the 720 px of the screen, slower than 12.
        const QString probe = fakeProbe(dir.path(),
                                        R"({"streams": [{"codec_name": "h264", "width": 640, "height": 640, "avg_frame_rate": "10/1"}], "format": {"duration": "75.5"}})");
        const bosun::BosunBackend backend(file, {.ffprobe = probe, .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        QTRY_VERIFY_WITH_TIMEOUT(!backend.screensaver().value("videos").toList().at(0).toMap().value("details").toString().isEmpty(), 8000);
        const QVariantMap video = backend.screensaver().value("videos").toList().at(0).toMap();
        QCOMPARE(video.value("details").toString(), QStringLiteral("640 × 640 · 10.0 fps · 1:16 · h264"));
        const QString notes = video.value("notes").toStringList().join('\n');
        QVERIFY2(notes.contains("cut off at the sides"), qPrintable(notes));
        QVERIFY2(notes.contains("Smaller than the screen"), qPrintable(notes));
        QVERIFY2(notes.contains("fewer images per second"), qPrintable(notes));
    }

    void aVideoThatFfprobeCannotReadIsSaid()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("bad.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"({"file": "bad.mp4"})")));
        const QString probe = fakeProbe(dir.path(), "this is not what ffprobe prints");
        const bosun::BosunBackend backend(file, {.ffprobe = probe, .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        QTRY_VERIFY_WITH_TIMEOUT(!backend.screensaver().value("videos").toList().at(0).toMap().value("notes").toStringList().isEmpty(), 8000);
        QVERIFY(backend.screensaver().value("videos").toList().at(0).toMap().value("notes").toStringList().at(0).contains("ffprobe"));
    }

    void theScreensaverTabEditsTheFileAndShowsTheResult()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        QVERIFY(writeFile(dir.filePath("b.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4", {"file": "b.mp4", "title": "Second"})")));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});

        QVERIFY(backend.setIdleMinutes(30).isEmpty());
        QVERIFY(backend.setFps(10).isEmpty());
        QVERIFY(backend.setWhilePlaying(false).isEmpty());
        QCOMPARE(backend.screensaver().value("idleMinutes").toInt(), 30); // read again at once, not after the file watch
        QCOMPARE(backend.screensaver().value("fps").toInt(), 10);
        QVERIFY(!backend.screensaver().value("whilePlaying").toBool());

        QVERIFY(backend.setVideoTitle(0, "First").isEmpty());
        QCOMPARE(backend.screensaver().value("videos").toList().at(0).toMap().value("title").toString(), QStringLiteral("First"));

        QVERIFY(backend.removeVideo(0).isEmpty());
        const QVariantList left = backend.screensaver().value("videos").toList();
        QCOMPARE(left.size(), 1);
        QCOMPARE(left.at(0).toMap().value("title").toString(), QStringLiteral("Second"));
        QVERIFY(QFile::exists(dir.filePath("a.mp4"))); // the video file itself is never touched
        QVERIFY(backend.removeVideo(0).isEmpty());
        QVERIFY(!backend.screensaver().value("enabled").toBool());
    }

    // The Test button: one for each video of the list, only for a video that is found; galleond is not running here, and the page says so.
    void everyFoundVideoHasATestButtonThatAsksGalleondAndSaysWhyWhenItCannot()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4", "gone.mp4")")));
        const bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", root->property("tabs").toList().size() - 2)); // the screensavers: before the dials
        const auto buttons = [root] { return namedItems(root, QStringLiteral("screensaverTest")); };
        QTRY_COMPARE_WITH_TIMEOUT(buttons().size(), 2, 3000);
        QVERIFY(buttons().at(0)->property("enabledLook").toBool());  // a.mp4 is there
        QVERIFY(!buttons().at(1)->property("enabledLook").toBool()); // gone.mp4 is not: nothing to show
        QVERIFY(QMetaObject::invokeMethod(buttons().at(0), "clicked"));
        const QObject *page = root->findChild<QObject *>("screensaversPage");
        QVERIFY(page);
        QVERIFY(page->property("messageIsError").toBool()); // galleond does not run: the page says so, and shows nothing
        QVERIFY(page->property("message").toString().contains(QStringLiteral("galleond")));
    }

    // "Lights off until morning": the section is there only with its state, shows the end, and asks galleond (not running here: the page says so).
    void theNightSectionShowsTheStateAndAsksGalleondAndSaysWhyWhenItCannot()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        const bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        bosun::NightStateStore night(dir.filePath("night-mode.json"), [] { return qint64{1800000000}; }); // NOLINT(misc-const-correctness): refreshed below
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("nightState"), QVariant::fromValue(&night)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", root->property("tabs").toList().size() - 2)); // the screensavers: before the dials
        const auto item = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 ? found.constFirst() : nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(item("nightSection") != nullptr && item("nightSection")->isVisible(), 3000);
        QQuickItem *toggle = item("nightToggle");
        QVERIFY(toggle);
        QVERIFY(!toggle->property("selected").toBool()); // the lights are on
        QVERIFY(toggle->property("text").toString().contains(QStringLiteral("07:00"))); // the end offered, 7:00 by default
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked")); // galleond does not run here: nothing is sent, and the page says why
        const QObject *page = root->findChild<QObject *>("screensaversPage");
        QVERIFY(page);
        QVERIFY(page->property("messageIsError").toBool());
        QVERIFY(page->property("message").toString().contains(QStringLiteral("galleond")));
        QVERIFY(galleond::writeNightUntil(dir.filePath("night-mode.json"), 1800003600)); // galleond turned the lights off
        night.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(toggle->property("selected").toBool(), 3000);
        QVERIFY(item("nightState")->property("text").toString().contains(night.endTime()));
    }

    void theNightSectionIsNotThereWithoutItsState()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        const bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", root->property("tabs").toList().size() - 2));
        QTRY_COMPARE_WITH_TIMEOUT(namedItems(root, QStringLiteral("screensaverTest")).size(), 1, 3000); // the page is up
        const auto found = namedItems(root, QStringLiteral("nightSection"));
        QVERIFY(found.isEmpty() || !found.constFirst()->isVisible());
    }

    // "The keyboard follows the screensaver": off and without its choices until it is switched on here; what is chosen is what galleond reads.
    void theKeyboardFollowsTheScreensaverOnlyOnceChosenAndWhatIsChosenIsWhatGalleondReads()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        const bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const QString choiceFile = dir.filePath("screensaver-follow.json");
        bosun::ScreensaverFollowStore follow(choiceFile); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("screensaverFollow"), QVariant::fromValue(&follow)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", root->property("tabs").toList().size() - 2));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("followToggle"), 3000);
        QVERIFY(shown("followNote")); // what it does is said before it is chosen
        QVERIFY(!shown("followVariations")); // nothing to choose before it is on
        QQuickItem *toggle = namedItems(root, QStringLiteral("followToggle")).constFirst();
        QVERIFY(!toggle->property("selected").toBool());
        QVERIFY(!galleond::screensaverFollowChoice(choiceFile).allow);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(toggle->property("selected").toBool());
        QVERIFY(galleond::screensaverFollowChoice(choiceFile).allow); // what galleond reads
        QTRY_VERIFY_WITH_TIMEOUT(shown("followVariations"), 3000);
        QQuickItem *more = namedItems(root, QStringLiteral("followVariation35")).constFirst();
        QVERIFY(QMetaObject::invokeMethod(more, "clicked"));
        QCOMPARE(galleond::screensaverFollowChoice(choiceFile).variation, 35);
        QTRY_VERIFY_WITH_TIMEOUT(more->property("selected").toBool(), 3000);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked")); // and off again
        QVERIFY(!galleond::screensaverFollowChoice(choiceFile).allow);
    }

    void theFollowSectionIsNotThereWithoutItsChoice()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        const bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", root->property("tabs").toList().size() - 2));
        QTRY_COMPARE_WITH_TIMEOUT(namedItems(root, QStringLiteral("screensaverTest")).size(), 1, 3000);
        const auto found = namedItems(root, QStringLiteral("followSection"));
        QVERIFY(found.isEmpty() || !found.constFirst()->isVisible());
    }

    void aRefusedEditSaysWhyAndChangesNothing()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        const int before = backend.revision();
        QVERIFY(!backend.setFps(99).isEmpty());
        QVERIFY(!backend.setIdleMinutes(0).isEmpty());
        QVERIFY(!backend.removeVideo(7).isEmpty());
        QCOMPARE(backend.screensaver().value("fps").toInt(), 12);
        QCOMPARE(backend.revision(), before); // not even read again
    }

    void aChosenFileThatIsNotAVideoIsSaidAndCannotBeAdded()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("notes.txt"), "text"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        QVERIFY(backend.candidate().isEmpty());
        for (const QString &chosen : {dir.filePath("notes.txt"), dir.filePath("missing.mp4"), QString("file://") + dir.filePath("notes.txt")}) {
            backend.inspect(chosen);
            const QVariantMap candidate = backend.candidate();
            QCOMPARE(candidate.value("state").toString(), QStringLiteral("unusable"));
            QVERIFY(!candidate.value("canAdd").toBool());
            QVERIFY(!candidate.value("notes").toStringList().isEmpty());
            QVERIFY(!backend.addCandidate("x").isEmpty());
        }
        QCOMPARE(backend.screensaver().value("videos").toList().size(), 1); // nothing was added
    }

    void aChosenVideoIsLookedAtThenAddedAsItIs()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Night Rain.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        // Wide (1920 x 1080), 24 fps: the sides will be cut.
        const QString probe = fakeProbe(dir.path(),
                                        R"({"streams": [{"codec_name": "h264", "width": 1920, "height": 1080, "avg_frame_rate": "24/1"}], "format": {"duration": "12"}})");
        bosun::BosunBackend backend(file, {.ffprobe = probe, .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        backend.inspect(QUrl::fromLocalFile(dir.filePath("Night Rain.mp4")).toString()); // as a file dialog gives it
        QCOMPARE(backend.candidate().value("state").toString(), QStringLiteral("checking"));
        QVERIFY(!backend.candidate().value("canAdd").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        const QVariantMap candidate = backend.candidate();
        QCOMPARE(candidate.value("details").toString(), QStringLiteral("1920 × 1080 · 24.0 fps · 12 s · h264"));
        QVERIFY(candidate.value("notes").toStringList().join('\n').contains("at the sides"));
        QVERIFY(candidate.value("canAdd").toBool());
        QCOMPARE(candidate.value("suggestedTitle").toString(), QStringLiteral("Night Rain"));

        QVERIFY(backend.addCandidate("").isEmpty()); // no title given: the name of the file
        QVERIFY(backend.candidate().isEmpty());
        const QVariantList videos = backend.screensaver().value("videos").toList();
        QCOMPARE(videos.size(), 2);
        QCOMPARE(videos.at(1).toMap().value("title").toString(), QStringLiteral("Night Rain"));
        QCOMPARE(videos.at(1).toMap().value("file").toString(), dir.filePath("Night Rain.mp4")); // where it is, not a copy
    }

    void aVideoAlreadyInTheListOrAFullListCannotBeAdded()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        backend.inspect(dir.filePath("a.mp4"));
        QVERIFY(!backend.candidate().value("canAdd").toBool());
        QVERIFY(backend.candidate().value("why").toString().contains("already"));
        QVERIFY(!backend.addCandidate("again").isEmpty());

        QStringList names;
        for (int i = 0; i < galleond::MaxScreensaverVideos; ++i)
            names << QStringLiteral(R"("v%1.mp4")").arg(i);
        QVERIFY(writeFile(file, saverPages(names.join(','))));
        backend.reload();
        QVERIFY(writeFile(dir.filePath("new.mp4"), "x"));
        backend.inspect(dir.filePath("new.mp4"));
        QVERIFY(!backend.candidate().value("canAdd").toBool());
        QVERIFY(backend.candidate().value("why").toString().contains("full"));
    }

    void aVideoThatFfprobeCannotReadCannotBeAdded()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("bad.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        const QString probe = fakeProbe(dir.path(), "not what ffprobe prints");
        bosun::BosunBackend backend(file, {.ffprobe = probe, .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        backend.inspect(dir.filePath("bad.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("unusable"), 8000);
        QVERIFY(!backend.candidate().value("canAdd").toBool());
        QVERIFY(!backend.addCandidate("x").isEmpty());
    }

    void theChoiceCanBeDropped()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("a.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("b.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent/none", .ffmpeg = "/nonexistent/none", .thumbnailFolder = dir.filePath("thumbs")});
        backend.inspect(dir.filePath("a.mp4"));
        QVERIFY(!backend.candidate().isEmpty());
        backend.clearCandidate();
        QVERIFY(backend.candidate().isEmpty());
        QVERIFY(!backend.addCandidate("x").isEmpty()); // nothing chosen
    }

    void aConversionCutsTheVideoAddsTheResultAndKeepsTheOriginal()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Night Rain.mp4"), "original"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()),
                                           .ffmpeg = fakeFfmpeg(dir.path(), "echo out_time_us=6000000; printf converted > \"$last\"; exit 0"),
                                           .thumbnailFolder = dir.filePath("thumbs"),
                                           .convertedFolder = dir.filePath("converted")});
        backend.inspect(dir.filePath("Night Rain.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        // A rectangle of other proportions: it is made valid before FFmpeg sees it (500 wide, 874 high).
        QVERIFY(backend.startConversion(100, 0, 500, 900, "").isEmpty());
        QCOMPARE(backend.conversion().value("state").toString(), QStringLiteral("running"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.conversion().value("state").toString(), QStringLiteral("done"), 8000);

        const QString result = dir.filePath("converted/Night Rain.mp4");
        QCOMPARE(backend.conversion().value("message").toString(), result);
        const QVariantList videos = backend.screensaver().value("videos").toList();
        QCOMPARE(videos.size(), 2);
        QCOMPARE(videos.at(1).toMap().value("file").toString(), result);
        QCOMPARE(videos.at(1).toMap().value("title").toString(), QStringLiteral("Night Rain"));
        QVERIFY(backend.candidate().isEmpty());
        QFile original(dir.filePath("Night Rain.mp4"));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), QByteArray("original")); // the source is never touched
        QFile arguments(result + ".partial.args");
        QVERIFY(arguments.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(arguments.readAll());
        QVERIFY2(text.contains("crop=500:874:100:0,scale=720:1258:flags=lanczos,fps=12"), qPrintable(text));
    }

    void aConversionThatFailsSaysWhyAndAddsNothing()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("v.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()),
                                           .ffmpeg = fakeFfmpeg(dir.path(), "echo 'Invalid data' >&2; exit 1"),
                                           .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        backend.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        QVERIFY(backend.startConversion(651, 0, 618, 1080, "T").isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(backend.conversion().value("state").toString(), QStringLiteral("failed"), 8000);
        QVERIFY(backend.conversion().value("message").toString().contains("Invalid data"));
        QCOMPARE(backend.screensaver().value("videos").toList().size(), 1);
        QVERIFY(!backend.candidate().isEmpty()); // still there: the user can try again
    }

    void aConversionCanBeCancelled()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("v.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()), .ffmpeg = fakeFfmpeg(dir.path(), "sleep 30"),
                                           .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        backend.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        QVERIFY(backend.startConversion(651, 0, 618, 1080, "T").isEmpty());
        QVERIFY(!backend.startConversion(651, 0, 618, 1080, "T").isEmpty()); // one at a time
        backend.cancelConversion();
        QTRY_COMPARE_WITH_TIMEOUT(backend.conversion().value("state").toString(), QStringLiteral("cancelled"), 8000);
        QCOMPARE(backend.screensaver().value("videos").toList().size(), 1);
    }

    void nothingIsConvertedWhenThereIsNothingToConvertOrNoRoom()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("v.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()), .ffmpeg = fakeFfmpeg(dir.path(), "exit 0"),
                                           .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        QVERIFY(!backend.startConversion(0, 0, 100, 100, "x").isEmpty()); // nothing chosen
        QStringList names;
        for (int i = 0; i < galleond::MaxScreensaverVideos; ++i)
            names << QStringLiteral(R"("v%1.mp4")").arg(i);
        QVERIFY(writeFile(file, saverPages(names.join(','))));
        backend.reload();
        backend.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        QVERIFY(!backend.startConversion(651, 0, 618, 1080, "x").isEmpty()); // the list is full: no use converting
        QVERIFY(!QFileInfo::exists(dir.filePath("converted")));
    }

    void theKeysCarryWhatAnEditorNeeds()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        const QVariantMap play = backend.keys("main").at(0).toMap();
        QCOMPARE(play.value("type").toString(), QStringLiteral("media"));
        QCOMPARE(play.value("command").toString(), QStringLiteral("play-pause"));
        QCOMPARE(play.value("rawLabel").toString(), QStringLiteral("Play"));
        QCOMPARE(backend.keys("main").at(2).toMap().value("pageTarget").toString(), QStringLiteral("music"));
        QVERIFY(backend.keys("main").at(5).toMap().value("type").isNull()); // an empty key has no action to describe
        QVERIFY(backend.pageNames().contains("music"));
        QCOMPARE(backend.mediaCommands().size(), 12);
        QVERIFY(bosun::BosunBackend::keypadKeys().contains("kp0"));
    }

    void aKeyIsEditedThroughTheBackend()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file);
        const int before = backend.revision();
        QVERIFY(backend.setKey("music", 3, {{"type", "media"}, {"command", "volume"}, {"step", -10}, {"label", "Quieter"}}).isEmpty());
        QVERIFY(backend.revision() > before); // read again at once
        const QVariantMap key = backend.keys("music").at(3).toMap();
        QCOMPARE(key.value("command").toString(), QStringLiteral("volume"));
        QCOMPARE(key.value("step").toInt(), -10);
        QCOMPARE(key.value("label").toString(), QStringLiteral("Quieter"));
        QVERIFY(backend.clearKey("music", 3).isEmpty());
        QVERIFY(backend.keys("music").at(3).toMap().value("empty").toBool());
        QVERIFY(!backend.setKey("music", 3, {{"type", "media"}, {"command", "nonsense"}}).isEmpty());
        QVERIFY(!backend.setKey("music", 3, {{"type", "page"}, {"page", "no-such-page"}}).isEmpty());
        QVERIFY(backend.keys("music").at(3).toMap().value("empty").toBool()); // refused: nothing written
    }

    // ---- profiles: the editor works on the active one (daemon/Profiles.h) ----

    static QByteArray fileBytes(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
    }

    void profilesAreOffUnlessTheyAreTurnedOn()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file); // a preview, or one pages file asked for on the command line
        QVERIFY(!backend.profilesAvailable());
        QCOMPARE(backend.file(), file);
        QCOMPARE(backend.profiles(), QStringList{"default"});
        QVERIFY(!backend.setProfile("default").value("ok").toBool());
        QVERIFY(!backend.createProfile("gaming", "default").value("ok").toBool());
        QVERIFY(!backend.renameProfile("a", "b").value("ok").toBool());
        QVERIFY(!backend.deleteProfile("a").value("ok").toBool());
        QVERIFY(!QFileInfo::exists(dir.filePath("profiles")));
        QVERIFY(!QFileInfo::exists(dir.filePath("profile-active.json"))); // nothing written
    }

    void theEditorWorksOnTheActiveProfileAndOnlyOnIt()
    {
        const QTemporaryDir dir;
        const QString base = dir.filePath("pages.json");
        QVERIFY(writeFile(base, twoThemes()));
        bosun::BosunBackend backend(base);
        backend.useProfiles();
        QVERIFY(backend.profilesAvailable());
        QCOMPARE(backend.activeProfile(), QStringLiteral("default"));
        QCOMPARE(backend.file(), base);
        QVERIFY(backend.createProfile("gaming", "default").value("ok").toBool());
        QCOMPARE(backend.profiles(), (QStringList{"default", "gaming"}));
        QCOMPARE(backend.activeProfile(), QStringLiteral("default")); // a new profile is not made active by being made
        const QByteArray baseBefore = fileBytes(base);

        QVERIFY(backend.setProfile("gaming").value("ok").toBool());
        QCOMPARE(backend.activeProfile(), QStringLiteral("gaming"));
        QCOMPARE(backend.file(), dir.filePath("profiles/gaming.json"));
        QVERIFY(backend.setKey("music", 3, {{"type", "media"}, {"command", "volume"}, {"step", -10}, {"label", "Quieter"}}).isEmpty());
        QCOMPARE(backend.keys("music").at(3).toMap().value("label").toString(), QStringLiteral("Quieter"));
        QCOMPARE(fileBytes(base), baseBefore); // the base profile was not touched
        QVERIFY(fileBytes(dir.filePath("profiles/gaming.json")).contains("Quieter"));

        QVERIFY(backend.setProfile("default").value("ok").toBool());
        QCOMPARE(backend.file(), base);
        QVERIFY(backend.keys("music").at(3).toMap().value("label").toString() != QStringLiteral("Quieter")); // each profile has its own keys
    }

    void aProfileThatDoesNotExistCannotBeChosen()
    {
        const QTemporaryDir dir;
        const QString base = dir.filePath("pages.json");
        QVERIFY(writeFile(base, twoThemes()));
        bosun::BosunBackend backend(base);
        backend.useProfiles();
        for (const QString &bad : {QStringLiteral("nope"), QStringLiteral("../pages"), QStringLiteral("Gaming"), QStringLiteral(""), QStringLiteral("a/b")}) {
            const QVariantMap answer = backend.setProfile(bad);
            QVERIFY2(!answer.value("ok").toBool(), qPrintable(bad));
            QVERIFY(!answer.value("error").toString().isEmpty());
        }
        QCOMPARE(backend.activeProfile(), QStringLiteral("default"));
        QCOMPARE(backend.file(), base);
        QVERIFY(!QFileInfo::exists(dir.filePath("profile-active.json"))); // a refused choice is not remembered
    }

    void theChosenProfileIsRememberedAndAnotherWindowStartsOnIt()
    {
        const QTemporaryDir dir;
        const QString base = dir.filePath("pages.json");
        QVERIFY(writeFile(base, twoThemes()));
        {
            bosun::BosunBackend backend(base);
            backend.useProfiles();
            QVERIFY(backend.createProfile("gaming", "default").value("ok").toBool());
            QVERIFY(backend.setProfile("gaming").value("ok").toBool());
        }
        bosun::BosunBackend again(base);
        again.useProfiles();
        QCOMPARE(again.activeProfile(), QStringLiteral("gaming"));
        QCOMPARE(again.file(), dir.filePath("profiles/gaming.json"));
    }

    void theWindowFollowsTheProfileThatGalleondShows()
    {
        const QTemporaryDir dir;
        const QString base = dir.filePath("pages.json");
        QVERIFY(writeFile(base, twoThemes()));
        bosun::BosunBackend backend(base);
        backend.useProfiles();
        QVERIFY(backend.createProfile("gaming", "default").value("ok").toBool());
        const QSignalSpy changed(&backend, &bosun::BosunBackend::profilesChanged);
        // A key of the module changed the profile: galleond remembers it in profile-active.json, and the window edits that one from then on.
        QVERIFY(galleond::writeActiveProfile(dir.path(), "gaming"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.activeProfile(), QStringLiteral("gaming"), 3000);
        QCOMPARE(backend.file(), dir.filePath("profiles/gaming.json"));
        QVERIFY(!changed.isEmpty());
    }

    void theActiveProfileIsNeitherRenamedNorDeletedAndADeletedOneIsKept()
    {
        const QTemporaryDir dir;
        const QString base = dir.filePath("pages.json");
        QVERIFY(writeFile(base, twoThemes()));
        bosun::BosunBackend backend(base);
        backend.useProfiles();
        QVERIFY(backend.createProfile("gaming", "default").value("ok").toBool());
        QVERIFY(backend.createProfile("work", "default").value("ok").toBool());
        QVERIFY(backend.setProfile("gaming").value("ok").toBool());
        QVERIFY(!backend.renameProfile("gaming", "play").value("ok").toBool()); // the file of the profile in use is not taken away
        QVERIFY(!backend.deleteProfile("gaming").value("ok").toBool());
        QVERIFY(QFileInfo::exists(dir.filePath("profiles/gaming.json")));
        QVERIFY(!backend.renameProfile("default", "base").value("ok").toBool());
        QVERIFY(!backend.deleteProfile("default").value("ok").toBool());

        QVERIFY(backend.renameProfile("work", "desk").value("ok").toBool());
        QCOMPARE(backend.profiles(), (QStringList{"default", "desk", "gaming"}));
        QVERIFY(backend.deleteProfile("desk").value("ok").toBool());
        QCOMPARE(backend.profiles(), (QStringList{"default", "gaming"})); // no longer listed...
        const QStringList kept = QDir(dir.filePath("profiles/.deleted")).entryList({"desk-*.json"}, QDir::Files);
        QCOMPARE(kept.size(), 1); // ...and not erased
    }

    void theFoldersOfTheVideosAndIconsStayTheConfigurationFolderWhateverProfileIsActive()
    {
        const QTemporaryDir dir;
        const QString base = dir.filePath("pages.json");
        QVERIFY(writeFile(base, twoThemes()));
        QVERIFY(writeFile(dir.filePath("clip.mp4"), "not really a video, but a file"));
        bosun::BosunBackend backend(base, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        backend.useProfiles();
        QVERIFY(backend.createProfile("gaming", "default").value("ok").toBool());
        QVERIFY(backend.setProfile("gaming").value("ok").toBool());
        // A video named by a relative path is looked for next to pages.json, as for every profile, not in profiles/.
        backend.inspect("clip.mp4");
        QCOMPARE(backend.candidate().value("path").toString(), dir.filePath("clip.mp4")); // found, and found there
    }

    void aTabIsAddedRenamedMovedAndRemovedThroughTheBackend()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file);
        QVERIFY(backend.addTheme("Création Musicale", "#ab47bc").isEmpty());
        QCOMPARE(backend.themes().size(), 3);
        QCOMPARE(backend.themes().at(2).toMap().value("page").toString(), QStringLiteral("creation-musicale")); // the page name is made from the name
        QCOMPARE(backend.themes().at(2).toMap().value("color").toString(), QStringLiteral("#ab47bc"));
        QVERIFY(backend.addTheme("Création Musicale", "#ab47bc").isEmpty()); // same name again: its own page
        QCOMPARE(backend.themes().at(3).toMap().value("page").toString(), QStringLiteral("creation-musicale-2"));
        QCOMPARE(backend.keys("creation-musicale").size(), 12); // the page is there, empty

        QVERIFY(backend.setTheme(2, "Studio", "#00acc1").isEmpty());
        QCOMPARE(backend.themes().at(2).toMap().value("name").toString(), QStringLiteral("Studio"));
        QVERIFY(backend.moveTheme(2, -1).isEmpty());
        QCOMPARE(backend.themes().at(1).toMap().value("name").toString(), QStringLiteral("Studio"));
        QVERIFY(backend.removeTheme(1).isEmpty());
        QCOMPARE(backend.themes().size(), 3);
        QVERIFY(!backend.pageNames().contains("creation-musicale"));
        QVERIFY(!backend.removeTheme(0).isEmpty()); // the home page's tab stays
        QVERIFY(!backend.addTheme("", "#ab47bc").isEmpty());
    }

    void aTabGetsItsPlusPageThroughTheBackend()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file);
        QVERIFY(backend.subPagesOf("music").isEmpty());
        QVERIFY(backend.addSubPage("music").isEmpty());
        QCOMPARE(backend.keys("music").at(10).toMap().value("label").toString(), QStringLiteral("NEXT >"));
        QCOMPARE(backend.keys("music-plus").at(11).toMap().value("label").toString(), QStringLiteral("< BACK"));
        QCOMPARE(backend.subPagesOf("music"), (QStringList{"music-plus"})); // listed with its tab, and only there
        QVERIFY(backend.subPagesOf("main").isEmpty() || !backend.subPagesOf("main").contains("music-plus"));
        // The 12th key of this fixture's "music" is taken (a Back key): the link takes the last free one, the 11th.
        QCOMPARE(backend.keys("music").at(10).toMap().value("pageTarget").toString(), QStringLiteral("music-plus"));
        QCOMPARE(backend.keys("music-plus").at(11).toMap().value("type").toString(), QStringLiteral("back"));
        QCOMPARE(backend.themes().size(), 2); // not a new tab
        QVERIFY(backend.addSubPage("no-such-page").size() > 0);
    }

    void aSubPageTakesTheColourOfTheTabItIsShownIn()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        // "music" is the page of a theme with its own colour; shown in the tab of "main" it takes main's.
        QVERIFY(backend.tile("music", 0, "main").toImage() != backend.tile("music", 0, "music").toImage());
        QVERIFY(backend.tile("music", 0).toImage() == backend.tile("music", 0, "music").toImage());
        bosun::TileProvider provider(&backend);
        QSize size;
        QVERIFY(provider.requestPixmap("music/0?r=7&theme=main", &size, {}).toImage() == backend.tile("music", 0, "main").toImage());
    }

    void aVideoThatCanBeCutShowsWhereTheModuleFallsAndASensibleCrop()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("v.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("v.mp4")"))); // the video is in the list already: it can still be cut
        bosun::BosunBackend backend(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()), .ffmpeg = fakeFfmpeg(dir.path(), "exit 0"),
                                           .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        backend.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        const QVariantMap candidate = backend.candidate();
        QVERIFY(!candidate.value("canAdd").toBool());  // already there
        QVERIFY(candidate.value("canCut").toBool());   // but a cut is a new file
        QCOMPARE(candidate.value("width").toInt(), 1920);
        QCOMPARE(candidate.value("height").toInt(), 1080);
        QCOMPARE(candidate.value("canvasWidth").toInt(), 720);
        QCOMPARE(candidate.value("canvasHeight").toInt(), 1258);
        QCOMPARE(candidate.value("keyRegions").toList().size(), 12);
        QCOMPARE(candidate.value("screen").toMap().value("width").toDouble(), 720.0);
        const QVariantMap crop = candidate.value("crop").toMap();
        QCOMPARE(crop.value("x").toInt(), 651);
        QCOMPARE(crop.value("width").toInt(), 618);
        QCOMPARE(crop.value("height").toInt(), 1080);
    }

    void theCropIsMovedAndZoomedWithinTheVideo()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("v.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend backend(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()), .ffmpeg = fakeFfmpeg(dir.path(), "exit 0"),
                                           .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        // Nothing chosen: what is given comes back.
        const QVariantMap given{{"x", 5}, {"y", 6}, {"width", 7}, {"height", 8}};
        QCOMPARE(backend.cropMoved(given, 10, 10), given);
        QCOMPARE(backend.cropZoomed(given, 2, 0, 0), given);
        QVERIFY(backend.cropCentered().value("width").toInt() == 0);

        backend.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(backend.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        const QVariantMap crop = backend.candidate().value("crop").toMap();
        QCOMPARE(backend.cropMoved(crop, 100, 0).value("x").toInt(), 751);
        QCOMPARE(backend.cropMoved(crop, 99999, 0).value("x").toInt(), 1302); // kept inside the video
        QCOMPARE(backend.cropMoved(crop, -99999, 0).value("x").toInt(), 0);
        const QVariantMap closer = backend.cropZoomed(crop, 2, 960, 540); // around the middle of the video
        QCOMPARE(closer.value("width").toInt(), 309);
        QCOMPARE(closer.value("height").toInt(), 540);
        QCOMPARE(backend.cropZoomed(crop, 0.1, 960, 540).value("width").toInt(), 618); // cannot go wider than the video allows
    }

    void aFullListOrNoFfmpegMeansNoCut()
    {
        const QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("v.mp4"), "x"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, saverPages(R"("a.mp4")")));
        bosun::BosunBackend noFfmpeg(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()), .ffmpeg = "/nonexistent/none",
                                            .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        noFfmpeg.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(noFfmpeg.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        QVERIFY(!noFfmpeg.candidate().value("canCut").toBool());
        QVERIFY(!noFfmpeg.candidate().value("cutWhy").toString().isEmpty());
        QVERIFY(noFfmpeg.candidate().value("canAdd").toBool()); // as it is still works
        QVERIFY(!noFfmpeg.startConversion(651, 0, 618, 1080, "x").isEmpty());

        QStringList names;
        for (int i = 0; i < galleond::MaxScreensaverVideos; ++i)
            names << QStringLiteral(R"("v%1.mp4")").arg(i);
        QVERIFY(writeFile(file, saverPages(names.join(','))));
        bosun::BosunBackend full(file, {.ffprobe = fakeProbe(dir.path(), wideProbe()), .ffmpeg = fakeFfmpeg(dir.path(), "exit 0"),
                                        .thumbnailFolder = dir.filePath("thumbs"), .convertedFolder = dir.filePath("converted")});
        full.inspect(dir.filePath("v.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(full.candidate().value("state").toString(), QStringLiteral("ready"), 8000);
        QVERIFY(!full.candidate().value("canCut").toBool());
        QVERIFY(full.candidate().value("cutWhy").toString().contains("full"));
    }

    void withTheTrayIconClosingTheWindowOnlyHidesIt()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        window->setProperty("hideOnClose", true);
        window->show();
        QVERIFY(window->isVisible());
        QVERIFY(window->close() || !window->isVisible());
        QVERIFY(!window->isVisible());          // hidden...
        window->show();                         // ...and it can come back: it was not destroyed
        QVERIFY(window->isVisible());
        // Without the tray the window closes like any window (nothing keeps it).
        window->setProperty("hideOnClose", false);
        window->close();
        QVERIFY(!window->isVisible());
    }

    void aTabShowsOnlyTheSubPagesItsOwnKeysLeadTo()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        // main -> sub-a -> sub-b; music -> sub-c; games -> main (a theme's page: not a sub-page); an orphan page nobody leads to.
        QVERIFY(writeFile(file, QByteArray(R"({"version": 1, "home": "main",
          "themes": [{"name": "Control", "page": "main", "color": "#ffd600"}, {"name": "Music", "page": "music", "color": "#e53935"},
                     {"name": "Games", "page": "games", "color": "#3949ab"}],
          "pages": {
            "main": {"keys": [{"key": 0, "label": "A", "action": {"type": "page", "page": "sub-a"}}]},
            "sub-a": {"keys": [{"key": 0, "label": "B", "action": {"type": "page", "page": "sub-b"}}, {"key": 1, "label": "Home", "action": {"type": "back"}}]},
            "sub-b": {"keys": [{"key": 0, "label": "Loop", "action": {"type": "page", "page": "sub-a"}}]},
            "music": {"keys": [{"key": 0, "label": "C", "action": {"type": "page", "page": "sub-c"}}]},
            "sub-c": {"keys": []},
            "games": {"keys": [{"key": 0, "label": "Main", "action": {"type": "page", "page": "main"}}]},
            "orphan": {"keys": []}}})")));
        const bosun::BosunBackend backend(file);
        QVERIFY2(backend.problem().isEmpty(), qPrintable(backend.problem()));
        QCOMPARE(backend.subPagesOf("main"), (QStringList{"sub-a", "sub-b"}));   // two levels, a loop does not repeat
        QCOMPARE(backend.subPagesOf("music"), (QStringList{"sub-c"}));            // not main's
        QVERIFY(backend.subPagesOf("games").isEmpty());                           // main is a theme's page: it has its tab
        QVERIFY(backend.subPagesOf("orphan").isEmpty());
        QVERIFY(backend.subPagesOf("no-such-page").isEmpty());
    }

    void selectedTabKeepsItsTitleVisibleWithoutMovingLanguagePicker()
    {
        const QTemporaryDir folder;
        const auto file = folder.filePath("pages.json");
        QJsonArray themes;
        QJsonObject pages;
        for (int i = 0; i < 8; ++i) {
            const auto page = QStringLiteral("page%1").arg(i);
            themes.append(QJsonObject{{"name", QString::number(i) + QString(22, QLatin1Char('W'))},
                                      {"page", page}, {"color", "#80e5d1"}});
            pages.insert(page, QJsonObject{{"keys", QJsonArray{}}});
        }
        QVERIFY(writeFile(file, QJsonDocument(QJsonObject{{"version", 1}, {"home", "page0"},
                                                         {"themes", themes}, {"pages", pages}}).toJson()));
        const bosun::BosunBackend backend(file);
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = folder.filePath("own"), .settingsFile = folder.filePath("galleond.conf")});
        bosun::LanguageSettings languages({});
        languages.setPreference("de");
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.setInitialProperties({{"backend", QVariant::fromValue(&backend)}, {"daemon", QVariant::fromValue(&daemon)},
                                     {"library", QVariant::fromValue(&library)}, {"languages", QVariant::fromValue(&languages)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->setWidth(1000);
        auto *picker = window->findChild<QQuickItem *>("languageMenu");
        auto *viewport = window->findChild<QQuickItem *>("tabViewport");
        auto *bar = window->findChild<QQuickItem *>("tabBar");
        QVERIFY(picker && viewport && bar);
        QTRY_VERIFY(picker->x() > 0); // Wait for the initial window anchors.
        const auto pickerPosition = picker->position();
        const auto pickerSize = picker->size();
        for (const int index : {7, 13}) {
            window->setProperty("currentTab", index);
            QPointer<QQuickItem> selected;
            for (auto *item : bar->childItems())
                if (item->property("current").toBool()) selected = item;
            QVERIFY(selected);
            const auto target = viewport->property("tabWidths").toList().at(index).toDouble();
            const auto initialWidth = selected->width();
            QTRY_VERIFY(selected && selected->property("resizing").toBool());
            QTest::qWait(200);
            QVERIFY(selected && selected->width() > initialWidth && selected->width() < target);
            QTRY_VERIFY(selected && qAbs(selected->width() - target) < 0.5);
            QFont font = QGuiApplication::font();
            font.setPixelSize(14);
            const auto title = selected->property("modelData").toMap().value("title").toString();
            QTRY_VERIFY(selected && selected->width() >= QFontMetricsF(font).horizontalAdvance(title) + 8);
            QTRY_VERIFY(selected && selected->mapToItem(viewport, QPointF()).x() >= -1);
            QTRY_VERIFY(selected && selected->mapToItem(viewport, QPointF()).x() + selected->width() <= viewport->width() + 1);
            QCOMPARE(picker->position(), pickerPosition);
            QCOMPARE(picker->size(), pickerSize);
            QVERIFY(viewport->x() + viewport->width() <= picker->x());
        }
    }

    void theKeyboardBrightnessSliderSendsOneStepOfTenPercentWhenLetGo()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *slider = engine.rootObjects().constFirst()->findChild<QQuickItem *>("keyboardBrightness");
        QVERIFY(slider);
        QCOMPARE(slider->property("value").toInt(), -1); // unknown: it cannot read the keyboard
        QVERIFY(!slider->property("enabledLook").toBool()); // galleond is not running: nothing to ask

        const QSignalSpy committed(slider, SIGNAL(committed(int)));
        QVERIFY(QMetaObject::invokeMethod(slider, "choose", Q_ARG(QVariant, 3)));
        QVERIFY(QMetaObject::invokeMethod(slider, "choose", Q_ARG(QVariant, 6)));
        QCOMPARE(committed.size(), 0); // moving shows a value, sends nothing
        QCOMPARE(slider->property("shown").toInt(), 600);
        QVERIFY(QMetaObject::invokeMethod(slider, "commit"));
        QCOMPARE(committed.size(), 1);
        QCOMPARE(committed.constFirst().constFirst().toInt(), 600);
        QCOMPARE(slider->property("value").toInt(), 600);

        QVERIFY(QMetaObject::invokeMethod(slider, "choose", Q_ARG(QVariant, 6))); // let go where it already is: nothing to send
        QVERIFY(QMetaObject::invokeMethod(slider, "commit"));
        QCOMPARE(committed.size(), 1);

        QVERIFY(QMetaObject::invokeMethod(slider, "choose", Q_ARG(QVariant, 0)));
        QVERIFY(QMetaObject::invokeMethod(slider, "commit"));
        QCOMPARE(committed.size(), 2);
        QCOMPARE(committed.constLast().constFirst().toInt(), 0); // 0 % is a stop like any other

        QVERIFY(QMetaObject::invokeMethod(slider, "choose", Q_ARG(QVariant, 10)));
        QVERIFY(QMetaObject::invokeMethod(slider, "commit"));
        QCOMPARE(committed.constLast().constFirst().toInt(), 1000);
    }

    void theBrightnessCurveEditorSavesEachPointItsHandleIsLetGoAtAndTheRadiosChooseWhoIsInCharge()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *editor = root->findChild<QQuickItem *>("brightnessCurveEditor");
        auto *sliderRadio = root->findChild<QQuickItem *>("brightnessModeSlider");
        auto *curveRadio = root->findChild<QQuickItem *>("brightnessModeCurve");
        auto *slider = root->findChild<QQuickItem *>("keyboardBrightness");
        QVERIFY(editor);
        QVERIFY(sliderRadio);
        QVERIFY(curveRadio);
        QVERIFY(slider);
        const QString curveFile = dir.filePath("brightness-curve.json"); // next to the pages file
        QVERIFY(!QFile::exists(curveFile)); // opening the window writes nothing
        QVERIFY(sliderRadio->property("checked").toBool());
        QVERIFY(!curveRadio->property("checked").toBool());

        // Dragging shows a value and sends nothing; letting go commits one point, brought to a step of 10 %.
        const QSignalSpy committed(editor, SIGNAL(committed(int, int)));
        QVERIFY(QMetaObject::invokeMethod(editor, "choose", Q_ARG(QVariant, 3), Q_ARG(QVariant, 640)));
        QCOMPARE(editor->property("previewHour").toInt(), 3);
        QCOMPARE(editor->property("previewValue").toInt(), 600);
        QCOMPARE(committed.size(), 0);
        QVERIFY(!QFile::exists(curveFile));
        QVERIFY(QMetaObject::invokeMethod(editor, "commit"));
        QCOMPARE(committed.size(), 1);
        QCOMPARE(committed.constFirst().at(0).toInt(), 3);
        QCOMPARE(committed.constFirst().at(1).toInt(), 600);
        QCOMPARE(galleond::readBrightnessCurve(curveFile).value_or(galleond::BrightnessCurve{}).hours.at(3), 600);
        QCOMPARE(editor->property("previewHour").toInt(), -1);

        // Letting go where the point already is sends nothing.
        QVERIFY(QMetaObject::invokeMethod(editor, "choose", Q_ARG(QVariant, 3), Q_ARG(QVariant, 604)));
        QVERIFY(QMetaObject::invokeMethod(editor, "commit"));
        QCOMPARE(committed.size(), 1);

        // The radio buttons choose who is in charge; the slider gives way to the curve.
        QVERIFY(QMetaObject::invokeMethod(curveRadio, "chosen"));
        QTRY_VERIFY(curveRadio->property("checked").toBool());
        QVERIFY(!sliderRadio->property("checked").toBool());
        QCOMPARE(galleond::readBrightnessCurve(curveFile).value_or(galleond::BrightnessCurve{}).mode, galleond::BrightnessCurve::Mode::Curve);
        QVERIFY(!slider->property("enabledLook").toBool());
        QVERIFY(QMetaObject::invokeMethod(sliderRadio, "chosen"));
        QTRY_VERIFY(sliderRadio->property("checked").toBool());
        QCOMPARE(galleond::readBrightnessCurve(curveFile).value_or(galleond::BrightnessCurve{}).mode, galleond::BrightnessCurve::Mode::Slider);
    }

    void theModeBarStaysInSightWhileThePageScrollsAndNeverLeavesItsPlace()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *scroll = root->findChild<QQuickItem *>("keyboardScroll");
        auto *bar = root->findChild<QQuickItem *>("keyboardModes");
        auto *place = root->findChild<QQuickItem *>("keyboardModeRail");
        QVERIFY(scroll && bar && place);
        QVERIFY(root->setProperty("currentTab", 3));
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("lighting"))); // the long page
        // The firmware warning and the Elgato download are in the page, beside the bar, never above it.
        auto *firmware = qobject_cast<galleond::HomeWidgets *>(qvariant_cast<QObject *>(backend.property("homeWidgets")));
        QVERIFY(firmware);
        firmware->simulateOldFirmware();
        auto *notes = root->findChild<QQuickItem *>("firmwareNotes");
        auto *download = root->findChild<QQuickItem *>("downloadElgatoStreamDeck");
        QVERIFY(notes && download);
        QTRY_VERIFY_WITH_TIMEOUT(notes->isVisible() && download->isVisible(), 3000);
        auto *why = root->findChild<QQuickItem *>("firmwareWhy"); // the reason to update, not only how
        QVERIFY(why && why->isVisible());
        QVERIFY(why->property("text").toString().contains(QStringLiteral("3.06.006")));
        QVERIFY(bar->mapToItem(scroll, QPointF(0, 0)).y() <= download->mapToItem(scroll, QPointF(0, 0)).y()); // nothing of the notes is above the bar
        QVERIFY(download->mapToItem(scroll, QPointF(0, 0)).x() >= bar->width());
        QVERIFY(root->setProperty("height", 600));
        QTRY_VERIFY(scroll->property("contentHeight").toDouble() > scroll->height() + 400);

        // The title and the firmware line are pinned under the tabs: they are not in what scrolls, and they stay where they are.
        auto *header = root->findChild<QQuickItem *>("keyboardHeader");
        QVERIFY(header);
        const double headerY = header->mapToScene(QPointF(0, 0)).y();
        QVERIFY(header->height() > 20);
        QVERIFY(header->mapToScene(QPointF(0, header->height())).y() <= scroll->mapToScene(QPointF(0, 0)).y()); // the page scrolls below it
        // The title is the first line of the page, beside the bar (not above it), and scrolls with the page.
        auto *title = root->findChild<QQuickItem *>("keyboardTitle");
        QVERIFY(title);
        const double home = bar->mapToItem(scroll, QPointF(0, 0)).y();
        QVERIFY(home >= 0);
        QVERIFY(title->mapToItem(scroll, QPointF(0, 0)).x() >= bar->width()); // beside the bar
        QVERIFY(qAbs(title->mapToItem(scroll, QPointF(0, 0)).y() - home) < 8.0); // the same top
        // Scrolled well down, the bar is still in sight, at the same place, whole; the header has not moved; the title went up with the page.
        for (const double y : {1.0, 3.0, 6.0, 40.0, 400.0}) {
            QVERIFY(scroll->setProperty("contentY", y));
            QTRY_COMPARE_WITH_TIMEOUT(bar->mapToItem(scroll, QPointF(0, 0)).y(), home, 1000);
        }
        QVERIFY(title->mapToItem(scroll, QPointF(0, 0)).y() < 0);
        QCOMPARE(header->mapToScene(QPointF(0, 0)).y(), headerY);
        // The titles of the Corsair mode are the size of the title of the page, not bigger.
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("brightness")));
        const auto sizeOf = [root](const char *name) {
            auto *item = root->findChild<QQuickItem *>(QString::fromLatin1(name));
            return item ? item->property("font").value<QFont>().pixelSize() : -1;
        };
        QTRY_VERIFY_WITH_TIMEOUT(sizeOf("brightnessTitle") > 0, 3000);
        QCOMPARE(sizeOf("brightnessTitle"), sizeOf("keyboardTitle"));
        QCOMPARE(sizeOf("webHubTitle"), sizeOf("keyboardTitle"));
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("lighting"))); // the long page again
        // It never goes below the end of its place (the pages beside it).
        const double travel = scroll->property("contentHeight").toDouble() - scroll->height();
        QVERIFY(scroll->setProperty("contentY", travel));
        QTRY_VERIFY(bar->mapToItem(place, QPointF(0, bar->height())).y() <= place->height() + 1.0);
        // Back at the top, back in its place.
        QVERIFY(scroll->setProperty("contentY", 0.0));
        QTRY_COMPARE_WITH_TIMEOUT(bar->mapToItem(scroll, QPointF(0, 0)).y(), home, 1000);
    }

    void theKeyboardTabScrollsWhenItIsTallerThanTheWindowSoNothingIsOutOfReach()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *scroll = root->findChild<QQuickItem *>("keyboardScroll");
        auto *rail = root->findChild<QQuickItem *>("keyboardScrollRail");
        auto *editor = root->findChild<QQuickItem *>("brightnessCurveEditor");
        QVERIFY(scroll);
        QVERIFY(rail);
        QVERIFY(editor);

        // The Keyboard tab is after the two themes and the "+" tab.
        QVERIFY(root->setProperty("currentTab", 3));
        // A short window: more is below than fits, and the bar is there to reach it.
        QVERIFY(root->setProperty("height", 520));
        QTRY_VERIFY(scroll->property("contentHeight").toDouble() > scroll->height() + 1);
        QVERIFY(rail->property("needed").toBool());
        QTRY_VERIFY(rail->isVisible());

        // At the end of its travel the bottom of the curve editor is in view.
        const double travel = scroll->property("contentHeight").toDouble() - scroll->height();
        QVERIFY(scroll->setProperty("contentY", travel));
        QTRY_VERIFY(editor->mapToItem(scroll, QPointF(0, editor->height())).y() <= scroll->height() + 1);

        // The window is wide enough for everything: no bar at the bottom (it is there for wider content to come).
        auto *horizontalRail = root->findChild<QQuickItem *>("keyboardScrollRailHorizontal");
        QVERIFY(horizontalRail);
        QVERIFY(!horizontalRail->property("needed").toBool());

        // A window tall enough for everything needs no bar.
        QVERIFY(root->setProperty("height", 2600));
        QTRY_VERIFY(!rail->property("needed").toBool());
    }

    void aKeyWhoseApplicationIsNotInstalledShowsASymbolAndTheEditorSaysSo()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes())); // the key 1 of the first theme names an application that does not exist
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 0));
        // Exactly one key of this theme names an application, and it is missing: one symbol, on a visible key.
        QTRY_VERIFY_WITH_TIMEOUT(!namedItems(root, "missingApp").isEmpty(), 3000); // one per key, shown for the one that needs it
        QCOMPARE(namedItems(root, "missingApp").size(), 12);
        int shown = 0;
        for (const auto *badge : namedItems(root, "missingApp")) {
            if (badge->isVisible())
                ++shown;
        }
        QCOMPARE(shown, 1);
        // Selecting it: the editor of the key says that the application is missing.
        QVERIFY(root->setProperty("selectedKey", 1));
        auto *note = root->findChild<QQuickItem *>("missingAppNote");
        QVERIFY(note);
        QTRY_VERIFY_WITH_TIMEOUT(note->isVisible(), 3000);
        QVERIFY(root->setProperty("selectedKey", 0)); // a media key: no note
        QTRY_VERIFY_WITH_TIMEOUT(!note->isVisible(), 3000);
    }

    void theTwelveKeysEndAboveTheStatusBarInALowWindowAndKeepTheirSizeInATallOne()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 0));
        const auto page = namedItems(root, "themePage");
        QCOMPARE(page.size(), 1);
        const auto lowestKeyBottom = [&] {
            double bottom = 0;
            for (const QQuickItem *cell : namedItems(root, "keyCell"))
                bottom = std::max(bottom, cell->mapToScene(QPointF(0, cell->height())).y());
            return bottom;
        };
        const auto pageBottom = [&] { return page.constFirst()->mapToScene(QPointF(0, page.constFirst()->height())).y(); };

        QVERIFY(root->setProperty("height", 700)); // lower than the four rows of 140 px and what is above them
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, "keyCell").size() == 12, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, "keyCell").constFirst()->height() < 140, 3000);
        // The grid lays its keys out a moment after they changed size: wait for the final place.
        QTRY_VERIFY2_WITH_TIMEOUT(lowestKeyBottom() <= pageBottom() + 1,
                                  qPrintable(QStringLiteral("the last row of keys is under the status bar: keys end at %1, the page at %2, a key is %3")
                                                 .arg(lowestKeyBottom()).arg(pageBottom()).arg(namedItems(root, "keyCell").constFirst()->height())), 3000);

        QVERIFY(root->setProperty("height", 1200));
        QTRY_COMPARE_WITH_TIMEOUT(namedItems(root, "keyCell").constFirst()->height(), 140.0, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(lowestKeyBottom() <= pageBottom() + 1, 3000);
    }

    void aWallpaperThatArrivedAfterTheLibraryWasReadIsStillShownAsTheThumbnailOfItsTab()
    {
        // What happens when a theme is installed: the library of wallpapers was read when Bosun started, the theme brings its own
        // picture afterwards, and the tab is shown after that.
        const QTemporaryDir dir;
        const QString own = dir.filePath("own");
        QVERIFY(QDir().mkpath(own));
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = own, .settingsFile = dir.filePath("galleond.conf")});
        QVERIFY(QDir().mkpath(own + "/son"));
        QImage picture(720, 384, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(own + "/son/late.jpg", "JPEG"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main",
            "themes": [{"name": "Son", "page": "main", "color": "#e53935", "wallpaper": "son/late.jpg"}],
            "pages": {"main": {"keys": []}}})"));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 0));
        QTRY_VERIFY_WITH_TIMEOUT(!namedItems(root, "tabWallpaperThumbnail").isEmpty(), 3000);
        QQuickItem *thumbnail = namedItems(root, "tabWallpaperThumbnail").constFirst();
        QTRY_COMPARE_WITH_TIMEOUT(thumbnail->property("status").toInt(), 1, 3000); // Image.Ready
    }

    void aTabWhosePictureIsNotInTheListSaysThereIsNoPreviewInsteadOfAnEmptyFrame()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main",
            "themes": [{"name": "Son", "page": "main", "color": "#e53935", "wallpaper": "son/not-there.jpg"}],
            "pages": {"main": {"keys": []}}})"));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 0));
        QTRY_VERIFY_WITH_TIMEOUT(!namedItems(root, "tabWallpaperMissing").isEmpty(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, "tabWallpaperMissing").constFirst()->isVisible(), 3000);
    }

    void theThumbnailFollowsTheTabEvenWhenThePagesWereReadAgainWhileAnotherTabWasShown()
    {
        // What happens when a theme is installed: the pages file is read again while the tab on screen has no wallpaper, then the new
        // tab (which has one) is shown. The thumbnail must follow it.
        const QTemporaryDir dir;
        const QString own = dir.filePath("own");
        QVERIFY(QDir().mkpath(own + "/son"));
        QImage picture(720, 384, QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(own + "/son/after.jpg", "JPEG"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main",
            "themes": [{"name": "Plain", "page": "main", "color": "#ffd600"},
                       {"name": "Son", "page": "other", "color": "#e53935", "wallpaper": "son/after.jpg"}],
            "pages": {"main": {"keys": []}, "other": {"keys": []}}})"));
        bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = own, .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 0)); // the tab with no wallpaper
        QTest::qWait(100);
        backend.reload(); // the pages are read again, as after an install
        QTest::qWait(100);
        QVERIFY(root->setProperty("currentTab", 1)); // the tab with one
        const auto thumbnail = [&]() -> QQuickItem * {
            const auto found = namedItems(root, "tabWallpaperThumbnail");
            return found.isEmpty() ? nullptr : found.constFirst();
        };
        QTRY_VERIFY_WITH_TIMEOUT(thumbnail() != nullptr && thumbnail()->isVisible(), 3000);
        QTRY_COMPARE_WITH_TIMEOUT(thumbnail()->property("status").toInt(), 1, 3000); // Image.Ready
    }

    void aTabWithItsOwnWallpaperShowsItsThumbnailAndOneWithoutShowsNone()
    {
        const QTemporaryDir dir;
        const QString own = dir.filePath("own");
        QVERIFY(QDir().mkpath(own + "/son"));
        QImage picture(720, 384, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(own + "/son/pic.jpg", "JPEG"));
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, R"({"version": 1, "home": "main",
            "themes": [{"name": "Son", "page": "main", "color": "#e53935", "wallpaper": "son/pic.jpg"},
                       {"name": "Plain", "page": "other", "color": "#ffd600"}],
            "pages": {"main": {"keys": []}, "other": {"keys": []}}})"));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = own, .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 0));
        const auto thumbnail = [&]() -> QQuickItem * {
            const auto found = namedItems(root, "tabWallpaperThumbnail");
            return found.isEmpty() ? nullptr : found.constFirst();
        };
        QTRY_VERIFY_WITH_TIMEOUT(thumbnail() != nullptr, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(thumbnail()->isVisible(), 3000);
        QTRY_COMPARE_WITH_TIMEOUT(thumbnail()->property("status").toInt(), 1, 3000); // Image.Ready: the picture was found
        QVERIFY(root->setProperty("currentTab", 1)); // the tab with no wallpaper of its own
        QTRY_VERIFY_WITH_TIMEOUT(!thumbnail()->isVisible(), 3000);
    }

    void everyTabHasItsScrollBarAndOnlyTheShownTabShowsOne()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        // The tabs after the two themes: the "+" tab (2), the keyboard (3), then the pages below.
        const QList<QPair<int, QString>> tabs = {{1, "themeScrollRail"}, {4, "wallpapersPageScrollRail"}, {5, "widgetsPageScrollRail"},
                                                 {6, "gamingPageScrollRail"}, {7, "screensaversPageScrollRail"}};
        QVERIFY(root->setProperty("height", 520));
        for (const auto &[index, shown] : tabs) {
            QVERIFY(root->setProperty("currentTab", index));
            for (const auto &[otherIndex, name] : tabs) {
                auto *rail = root->findChild<QQuickItem *>(name);
                QVERIFY2(rail, qPrintable(name));
                if (name != shown)
                    QTRY_VERIFY2(!rail->isVisible(), qPrintable(name + " is shown on tab " + QString::number(index)));
            }
            auto *rail = root->findChild<QQuickItem *>(shown);
            // Shown exactly when its page has something out of sight.
            QTRY_COMPARE(rail->isVisible(), rail->property("needed").toBool());
            if (index == 6)
                QVERIFY2(rail->property("needed").toBool(), qPrintable(shown + " should be needed in a 520 px window"));
        }
    }

    void theDialsPageScrollsWhenTheWindowIsTooSmallToShowAllOfIt()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("height", 300));
        QVERIFY(root->setProperty("currentTab", 8)); // after the screensavers
        auto *page = root->findChild<QQuickItem *>("dialsPage");
        auto *rail = root->findChild<QQuickItem *>("dialsPageScrollRail");
        QVERIFY(page);
        QVERIFY(rail);
        QTRY_VERIFY(page->isVisible());
        QVERIFY2(page->property("contentHeight").toDouble() > page->height(), "the content should be taller than a 300 px window");
        QTRY_VERIFY(rail->isVisible());
        // The end of the page can be reached.
        QVERIFY(page->setProperty("contentY", page->property("contentHeight").toDouble() - page->height()));
        QVERIFY(rail->property("travel").toDouble() > 0);
    }

    void aScrollRailFollowsItsFlickableInBothDirectionsAndOnlyShowsWhenSomethingIsOutOfView()
    {
        QQmlEngine engine;
        QQmlComponent flickableComponent(&engine);
        flickableComponent.setData("import QtQuick\nFlickable { width: 300; height: 200; contentWidth: 900; contentHeight: 100 }", QUrl());
        const QScopedPointer<QObject> flickable(flickableComponent.create());
        QVERIFY(flickable);
        QQmlComponent railComponent(&engine, QUrl(QStringLiteral("qrc:/bosun/qml/ScrollRail.qml")));
        QVERIFY2(railComponent.status() == QQmlComponent::Ready, qPrintable(railComponent.errorString()));
        const QScopedPointer<QObject> horizontal(railComponent.createWithInitialProperties(
            {{QStringLiteral("flickable"), QVariant::fromValue(flickable.data())}, {QStringLiteral("orientation"), Qt::Horizontal},
             {QStringLiteral("width"), 300}, {QStringLiteral("height"), 10}}));
        const QScopedPointer<QObject> vertical(railComponent.createWithInitialProperties(
            {{QStringLiteral("flickable"), QVariant::fromValue(flickable.data())}, {QStringLiteral("width"), 10}, {QStringLiteral("height"), 200}}));
        QVERIFY(horizontal);
        QVERIFY(vertical);

        // 900 wide in 300: the bar is needed, its handle is a third of the track, at the start.
        QVERIFY(horizontal->property("needed").toBool());
        QCOMPARE(horizontal->property("handleLength").toDouble(), 100.0);
        QCOMPARE(horizontal->property("handleOffset").toDouble(), 0.0);
        // 100 high in 200: nothing is out of view vertically, so no vertical bar.
        QVERIFY(!vertical->property("needed").toBool());

        // At the end of the travel the handle is at the end of the track.
        QVERIFY(flickable->setProperty("contentX", 600.0));
        QCOMPARE(horizontal->property("handleOffset").toDouble(), 200.0);
        QVERIFY(QMetaObject::invokeMethod(horizontal.data(), "moveTo", Q_ARG(QVariant, 150.0)));
        QCOMPARE(flickable->property("contentX").toDouble(), 150.0);

        // Content that fits needs no bar.
        QVERIFY(flickable->setProperty("contentWidth", 250.0));
        QVERIFY(!horizontal->property("needed").toBool());
    }

    void eachKeyColourOfTheDrawingIsWrittenToTheAppearanceFileAndTheBrightnessSaysItIsSuspendedWithTheLiveLightingOn()
    {
        const QString connectionName = QStringLiteral("fake-galleond-for-the-preview");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
        LightingEndpoint endpoint;
        QVERIFY(bus.registerObject("/org/galleoncore/Lighting", &endpoint, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(bus.registerService(bosun::DaemonStatus::BusName));
        const auto cleanUp = qScopeGuard([&] {
            bus.unregisterObject("/org/galleoncore/Lighting");
            bus.unregisterService(bosun::DaemonStatus::BusName);
            QDBusConnection::disconnectFromBus(connectionName);
        });

        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const QString appearanceFile = dir.filePath("lighting-appearance.json");
        const bosun::AppearanceStore appearance(appearanceFile);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.lightingActive(), 3000); // the daemon says that it holds the keyboard
        QVERIFY(root->setProperty("currentTab", 3));
        auto *board = root->findChild<QQuickItem *>("keyboardMap");
        QVERIFY(board);

        // The keys show the drawing: it is not greyed.
        QCOMPARE(board->opacity(), 1.0);

        // The note under the brightness says that it is suspended.
        auto *note = root->findChild<QQuickItem *>("brightnessSuspendedNote");
        QVERIFY(note);
        QVERIFY(note->isVisible());
        root->setProperty("keyboardView", QStringLiteral("lighting")); // the live lighting half of the tab

        // A colour chosen for a key of the drawing goes to the keyboard at once, as that key's LED and nothing else.
        const auto caps = root->findChild<QQuickItem *>("keyboardMap")->property("map").toMap().value(QStringLiteral("caps")).toList();
        QVariantMap q; // the key engraved Q on this French drawing: it lights LED 4 (the A of a QWERTY)
        int qIndex = -1;
        for (int i = 0; i < caps.size(); ++i) {
            if (caps.at(i).toMap().value(QStringLiteral("label")).toString() == QLatin1String("Q")) {
                q = caps.at(i).toMap();
                qIndex = i;
            }
        }
        QVERIFY(qIndex >= 0);
        QCOMPARE(q.value(QStringLiteral("led")).toInt(), 4);
        const QVariantList lamps = q.value(QStringLiteral("lamps")).toList();
        QVERIFY(!lamps.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(board, "capClicked", Q_ARG(int, qIndex), Q_ARG(QVariant, QVariant(lamps))));
        auto *swatches = root->findChild<QQuickItem *>("lampSwatches");
        QVERIFY(swatches);
        QVERIFY(QMetaObject::invokeMethod(swatches, "picked", Q_ARG(QString, QStringLiteral("#e53935"))));
        // The key's LED and its colour are in the file, as a retouch over a dark base, and nothing else.
        const auto oneKey = galleond::readAppearance(appearanceFile);
        QVERIFY(oneKey.has_value());
        QCOMPARE(oneKey.value_or(galleon::keyboard::Appearance{}).retouches.size(), std::size_t{1});
        QCOMPARE(oneKey.value_or(galleon::keyboard::Appearance{}).retouches.front().led, 4);
        QCOMPARE(oneKey.value_or(galleon::keyboard::Appearance{}).retouches.front().colour.red, 229);
        QCOMPARE(oneKey.value_or(galleon::keyboard::Appearance{}).retouches.front().colour.green, 57);
        QCOMPARE(oneKey.value_or(galleon::keyboard::Appearance{}).retouches.front().colour.blue, 53);
        QCOMPARE(oneKey.value_or(galleon::keyboard::Appearance{}).colour.red, 0);

        // Given to every key: one colour for the base, no retouch left.
        auto *all = root->findChild<QQuickItem *>("lampsColourAll");
        QVERIFY(all);
        QVERIFY(QMetaObject::invokeMethod(all, "clicked"));
        const auto everyKey = galleond::readAppearance(appearanceFile);
        QVERIFY(everyKey.has_value());
        QVERIFY(everyKey.value_or(galleon::keyboard::Appearance{}).retouches.empty());
        QCOMPARE(everyKey.value_or(galleon::keyboard::Appearance{}).colour.red, 229);

        // Cleared: dark keys, nothing left over.
        auto *clear = root->findChild<QQuickItem *>("lampsClear");
        QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        const auto cleared = galleond::readAppearance(appearanceFile);
        QVERIFY(cleared.has_value());
        QVERIFY(cleared.value_or(galleon::keyboard::Appearance{}).retouches.empty());
        QCOMPARE(cleared.value_or(galleon::keyboard::Appearance{}).colour.red, 0);
        QVERIFY(endpoint.ledLists.isEmpty()); // the drawing no longer goes through the tool calls: the file is the way
    }

    static int columnsOf(QObject *root)
    {
        const auto pages = root->findChildren<QObject *>(QStringLiteral("modePages"));
        return pages.isEmpty() ? 0 : pages.constFirst()->property("columns").toInt();
    }

    void theWebHubButtonIsOnlyInTheLegacyModeAndTheSectionsKeepTheirOrderOfReadingInOneOrTwoColumns()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        FakeCalibrationLights lights;
        const bosun::KeyCalibration calibration(lights, dir.filePath("keymap.json"));
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("keyCalibration"), QVariant::fromValue(&calibration)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3));
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window)); // the layout of the tab is done once the window is on the screen
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, "openWebHub").size() == 1, 3000);
        const auto sceneY = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 ? found.constFirst()->mapToScene(QPointF(0, 0)).y() : -1.0;
        };
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };

        // One mode at a time: the Corsair (Legacy) one first, the live lighting after the choice. Corsair's Web Hub belongs to the Legacy mode only.
        QCOMPARE(root->property("keyboardView").toString(), QStringLiteral("brightness"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keyboardBrightness"), 3000);
        QVERIFY(!shown("lightingToggle"));
        QVERIFY(!shown("keyboardMap"));
        QVERIFY(!shown("calibrationBegin"));
        QVERIFY(sceneY("keyboardBrightness") >= 0);
        QVERIFY(shown("openWebHub"));
        QVERIFY(sceneY("openWebHub") > sceneY("keyboardBrightness"));

        // The other modes do not carry it.
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("lightingToggle"), 3000);
        QVERIFY(!shown("openWebHub"));
        QVERIFY(!shown("keyboardBrightness"));
        root->setProperty("keyboardView", QStringLiteral("effects"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("lightingToggle"), 3000);
        QVERIFY(!shown("openWebHub"));
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("lightingToggle"), 3000);

        // A narrow window: one column, the sections one under the other in the order of reading.
        window->resize(900, 900);
        QTRY_VERIFY_WITH_TIMEOUT(!namedItems(root, "keyboardModes").isEmpty() && columnsOf(root) == 1, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(sceneY("calibrationBegin") >= 0, 3000);
        const double lighting = sceneY("lightingToggle");
        const double appearanceRow = sceneY("appearanceUniform");
        const double level = sceneY("appearanceLevel");
        const double drawing = sceneY("keyboardMap");
        const double calibrationY = sceneY("calibrationBegin");
        QVERIFY(lighting >= 0 && appearanceRow >= 0 && level >= 0 && drawing >= 0 && calibrationY >= 0);
        QVERIFY(lighting < appearanceRow);
        QVERIFY(appearanceRow < drawing);
        QVERIFY(drawing < level); // the level is under the drawing: the settings and the result are seen together
        QVERIFY(level < calibrationY);

        // A wide window: two columns. The live lighting section stays on the left, the appearance comes to its right, the calibration under the first.
        window->resize(1700, 1000);
        QTRY_COMPARE_WITH_TIMEOUT(columnsOf(root), 2, 3000);
        const auto sceneX = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 ? found.constFirst()->mapToScene(QPointF(0, 0)).x() : -1.0;
        };
        QTRY_VERIFY_WITH_TIMEOUT(sceneX("appearanceUniform") > sceneX("lightingToggle") + 200, 3000);
        QVERIFY(sceneY("calibrationBegin") > sceneY("lightingToggle"));
        QVERIFY(sceneX("calibrationBegin") < sceneX("appearanceUniform"));

        // A very wide window: three columns. The drawing of the keyboard is wider than in two columns.
        const double drawingWide = namedItems(root, QStringLiteral("keyboardMap")).constFirst()->width();
        window->resize(2600, 1200);
        QTRY_COMPARE_WITH_TIMEOUT(columnsOf(root), 3, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, QStringLiteral("keyboardMap")).constFirst()->width() > drawingWide + 50, 3000);
    }

    // Which page the module is asked to follow: the one of the open theme tab, only while the window is shown. Leaving it asks for nothing.
    // (galleond is not running here: what is checked is the decision, which the window keeps in `previewedPage`.)
    void theModuleIsAskedToFollowTheThemeTabThatIsOpenAndNothingElse()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto previewed = [root] { return root->property("previewedPage").toString(); };
        QCOMPARE(previewed(), QStringLiteral("main")); // the first theme's tab is open
        QVERIFY(root->setProperty("currentTab", 1));
        QCOMPARE(previewed(), QStringLiteral("music"));
        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard tab: not a theme
        QCOMPARE(previewed(), QString());
        QVERIFY(root->setProperty("currentTab", 0));
        QCOMPARE(previewed(), QStringLiteral("main"));
        window->hide(); // hidden in the notification area: nothing is given back (the module stays on the last theme), but the next show asks again
        QTRY_COMPARE_WITH_TIMEOUT(previewed(), QString(), 3000);
        window->show();
        QTRY_COMPARE_WITH_TIMEOUT(previewed(), QStringLiteral("main"), 3000);
        QVERIFY(root->setProperty("padFollowsTabs", false)); // a picture or a simulation must not touch the module
        QVERIFY(QMetaObject::invokeMethod(root, "followTab"));
        QCOMPARE(previewed(), QString());
        QVERIFY(root->setProperty("currentTab", 1));
        QCOMPARE(previewed(), QString());
    }

    // "Put the live lighting back when galleond starts": a choice that is off until it is made, written to the file galleond reads.
    void theLightingIsPutBackAtStartOnlyOnceChosenAndTheChoiceIsWrittenForGalleond()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        bosun::LightingRestoreStore restore(dir.filePath("lighting-restore.json")); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("lightingRestore"), QVariant::fromValue(&restore)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("lightingRestoreToggle"), 3000);
        QVERIFY(shown("lightingRestoreNote"));
        QQuickItem *toggle = namedItems(root, QStringLiteral("lightingRestoreToggle")).constFirst();
        QVERIFY(!toggle->property("selected").toBool()); // off until chosen
        QVERIFY(!restore.restore());
        QVERIFY(!QFile::exists(dir.filePath("lighting-restore.json"))); // looking at the tab writes nothing
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(restore.restore());
        QVERIFY(toggle->property("selected").toBool());
        QCOMPARE(galleond::readLightingRestore(dir.filePath("lighting-restore.json")).value_or(false), true); // what galleond reads
        QVERIFY(!QFile::exists(dir.filePath("lighting-memory.json"))); // the window never writes what galleond remembers
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(!restore.restore());
    }

    // "Other programs may light keys": a choice that is off until it is made, written to the file galleond reads, and shown either way.
    // ---- "Try a signal": the request another program would make, from the drawing of the keyboard ----

    void theTryASignalPanelAsksGalleondForTheKeyChosenOnTheDrawingAndShowsWhyItRefused()
    {
        const QString connectionName = QStringLiteral("fake-galleond-for-the-signal-panel");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
        KeySignalsEndpoint endpoint;
        LightingEndpoint lighting;
        QVERIFY(bus.registerObject("/org/galleoncore/KeySignals", &endpoint, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerObject("/org/galleoncore/Lighting", &lighting, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(bus.registerService(bosun::DaemonStatus::BusName));
        const auto cleanUp = qScopeGuard([&] {
            bus.unregisterObject("/org/galleoncore/KeySignals");
            bus.unregisterObject("/org/galleoncore/Lighting");
            bus.unregisterService(bosun::DaemonStatus::BusName);
            QDBusConnection::disconnectFromBus(connectionName);
        });
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        bosun::KeySignalsStore allowing(dir.filePath("key-signals.json")); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keySignals"), QVariant::fromValue(&allowing)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.running(), 3000);
        QVERIFY(root->setProperty("currentTab", 3));
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("lighting")));
        const auto named = [root](const char *name) -> QQuickItem * {
            const auto found = namedItems(root, QString::fromLatin1(name)); // also what a Repeater makes
            return found.size() == 1 ? found.constFirst() : nullptr;
        };
        QQuickItem *panel = named("keySignalPanel");
        QVERIFY(panel);
        QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), 3000);
        // Nothing chosen: no key to light, and the box above is not ticked.
        QVERIFY(!named("keySignalLight")->property("enabledLook").toBool());
        QVERIFY(named("keySignalNeedsBox")->isVisible());
        QVERIFY(allowing.setAllow(true).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!named("keySignalNeedsBox")->isVisible(), 3000);
        // The cap of F3 chosen on the drawing (the LED 60).
        int cap = -1;
        for (int index = 0; index < 200 && cap < 0; ++index) {
            QVariant led;
            QVERIFY(QMetaObject::invokeMethod(root, "ledOfCap", Q_RETURN_ARG(QVariant, led), Q_ARG(QVariant, index)));
            if (led.toInt() == 60)
                cap = index;
        }
        QVERIFY2(cap >= 0, "no cap of the drawing is on the LED 60");
        QVERIFY(root->setProperty("selectedCap", cap));
        QTRY_VERIFY_WITH_TIMEOUT(named("keySignalLight")->property("enabledLook").toBool(), 3000);
        QVERIFY2(named("keySignalTarget")->property("text").toString().contains(QStringLiteral("F3")), "the key is not named");
        // The colour, the effect and the time are the ones chosen.
        QVERIFY(QMetaObject::invokeMethod(named("keySignalSwatches"), "picked", Q_ARG(QString, QStringLiteral("#e53935"))));
        QVERIFY(QMetaObject::invokeMethod(named("keySignalPulse"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(named("keySignalDuration600"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(named("keySignalLight"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(endpoint.sets.size(), 1, 3000);
        const KeySignalsEndpoint::Call call = endpoint.sets.constFirst();
        QCOMPARE(call.key, QStringLiteral("F3"));
        QCOMPARE(call.red, 0xe5);
        QCOMPARE(call.green, 0x39);
        QCOMPARE(call.blue, 0x35);
        QCOMPARE(call.effect, QStringLiteral("pulse"));
        QCOMPARE(call.seconds, 600.0);
        // The steady one with another time.
        QVERIFY(QMetaObject::invokeMethod(named("keySignalSteady"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(named("keySignalDuration10"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(named("keySignalLight"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(endpoint.sets.size(), 2, 3000);
        QCOMPARE(endpoint.sets.constLast().effect, QStringLiteral("steady"));
        QCOMPARE(endpoint.sets.constLast().seconds, 10.0);
        // A refusal of galleond is told in its own words.
        endpoint.answer = QStringLiteral("Other programs are not allowed to light keys: the person allows it in Bosun.");
        QVERIFY(QMetaObject::invokeMethod(named("keySignalLight"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(root->property("message").toString() == endpoint.answer, 3000);
        QVERIFY(root->property("messageIsError").toBool());
        // Clearing one key, then all of them.
        QVERIFY(QMetaObject::invokeMethod(named("keySignalClear"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(endpoint.clears, (QStringList{QStringLiteral("F3")}), 3000);
        QVERIFY(QMetaObject::invokeMethod(named("keySignalClearAll"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(endpoint.clearAlls, 1, 3000);
    }

    void aPlaceWithoutAMeasuredLightCannotBeAskedForAndNothingIsSent()
    {
        const QString connectionName = QStringLiteral("fake-galleond-for-the-signal-refusals");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
        KeySignalsEndpoint endpoint;
        QVERIFY(bus.registerObject("/org/galleoncore/KeySignals", &endpoint, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(bosun::DaemonStatus::BusName));
        const auto cleanUp = qScopeGuard([&] {
            bus.unregisterObject("/org/galleoncore/KeySignals");
            bus.unregisterService(bosun::DaemonStatus::BusName);
            QDBusConnection::disconnectFromBus(connectionName);
        });
        bosun::DaemonStatus daemon("/nonexistent/systemctl");
        QTRY_VERIFY_WITH_TIMEOUT(daemon.running(), 3000);
        QVERIFY(!daemon.lightKey(139, QStringLiteral("#ffffff"), false, 60).isEmpty()); // a section of the strip
        QVERIFY(!daemon.lightKey(-1, QStringLiteral("#ffffff"), false, 60).isEmpty());
        QVERIFY(!daemon.lightKey(60, QStringLiteral("white"), false, 60).isEmpty());   // not #rrggbb
        QVERIFY(!daemon.lightKey(60, QStringLiteral("#ffffff"), false, 0).isEmpty());   // no time
        QVERIFY(!daemon.clearKey(139).isEmpty());
        QTest::qWait(300);
        QCOMPARE(endpoint.sets.size(), 0);
        QCOMPARE(endpoint.clears.size(), 0);
    }

    void withoutGalleondTheTryASignalPanelSaysSoAndSendsNothing()
    {
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        QVERIFY(!daemon.running());
        // const method needs no daemon: the name of the key of a LED
        QCOMPARE(daemon.keyNameOfLed(60), QStringLiteral("F3"));
        bosun::DaemonStatus asking("/nonexistent/systemctl");
        QVERIFY(!asking.lightKey(60, QStringLiteral("#ffffff"), false, 60).isEmpty());
        QVERIFY(!asking.clearKey(60).isEmpty());
        QVERIFY(!asking.clearKeys().isEmpty());
    }

    void otherProgramsMayLightKeysOnlyOnceChosenAndTheChoiceIsWrittenForGalleond()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        bosun::KeySignalsStore allowing(dir.filePath("key-signals.json")); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keySignals"), QVariant::fromValue(&allowing)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("keySignalsToggle"), 3000);
        QVERIFY(shown("keySignalsNote"));
        QQuickItem *toggle = namedItems(root, QStringLiteral("keySignalsToggle")).constFirst();
        QVERIFY(!toggle->property("selected").toBool()); // off until chosen
        QVERIFY(!allowing.allow());
        QVERIFY(!QFile::exists(dir.filePath("key-signals.json"))); // looking at the tab writes nothing
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(allowing.allow());
        QVERIFY(toggle->property("selected").toBool());
        QCOMPARE(galleond::keySignalsAllowed(dir.filePath("key-signals.json")), true); // what galleond reads
        QVERIFY(!QFile::exists(dir.filePath("lighting-restore.json"))); // and it is not the choice of putting the lighting back
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(!allowing.allow());
    }

    void everyDrawingOfTheKeyboardShowsTheSameModuleFromTheOneState()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        bosun::KeysFxStore effects(dir.filePath("keys-fx")); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto drawings = [root] {
            QList<QQuickItem *> maps;
            for (const char *name : {"keyboardMap", "gameKeysMap", "keysFxPreview"})
                maps += namedItems(root, QString::fromLatin1(name));
            return maps;
        };
        // each drawing of the keyboard of the window takes the module from the one state: the same theme, colour and pictures
        QVERIFY(root->setProperty("lastTheme", 1));
        QTRY_COMPARE_WITH_TIMEOUT(drawings().size(), 3, 3000);
        for (auto *map : drawings()) {
            QCOMPARE(map->property("themeName").toString(), QStringLiteral("Music"));
            QCOMPARE(map->property("themeColor").value<QColor>(), QColor("#e53935"));
            const auto tileSource = map->property("tileSource").value<QJSValue>(); // a function, not a method
            QVERIFY(tileSource.isCallable());
            QVERIFY(tileSource.call({QJSValue(0)}).toString().startsWith(QStringLiteral("image://tiles/")));
        }
        // and they all follow it when it changes
        QVERIFY(root->setProperty("lastTheme", 0));
        for (auto *map : drawings())
            QTRY_COMPARE_WITH_TIMEOUT(map->property("themeName").toString(), QStringLiteral("Control"), 3000);
    }

    void theKeyboardEffectsPanelAddsUsesStopsAndRemovesEffectsAndNeverTouchesTheChoiceOfTheGlow()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        const QString folder = dir.filePath("keys-fx");
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("effects"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxPanel"), 3000);
        QVERIFY(shown("keysFxEmpty")); // nothing yet: it says what to do
        QVERIFY(!QDir(folder).exists()); // looking at the panel writes nothing
        QVERIFY(click("keysFxPreset0")); // Ocean
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, QStringLiteral("keysFxRow")).size() == 1, 3000);
        QVERIFY(QFile::exists(QDir(folder).filePath("ocean.keys-fx")));
        QVERIFY(!QFile::exists(QDir(folder).filePath("active.keys-fx"))); // adding does not play it
        QVERIFY(!shown("keysFxEmpty"));
        QVERIFY(click("keysFxUse"));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(QDir(folder).filePath("active.keys-fx")), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, QStringLiteral("keysFxActive")).constFirst()->property("text").toString().contains("Ocean"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxStop"), 3000);
        QVERIFY(click("keysFxStop"));
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(QDir(folder).filePath("active.keys-fx")), 3000);
        QVERIFY(click("keysFxUninstall"));
        QTest::qWait(100);
        QCOMPARE(namedItems(root, QStringLiteral("keysFxRow")).size(), 1); // one click only asks
        QVERIFY(QFile::exists(QDir(folder).filePath("ocean.keys-fx")));
        QVERIFY(click("keysFxUninstall")); // the second click does it
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, QStringLiteral("keysFxRow")).isEmpty(), 3000);
        QVERIFY(!QFile::exists(QDir(folder).filePath("ocean.keys-fx")));
        // an effect never makes the choice of the glow: nothing about it was written
        QVERIFY(!QFile::exists(dir.filePath("key-glow.json")));
    }

    void theKeyboardTabHasThreeModesOnTheLeftAndEachShowsItsOwnPageAndChoosingOneSwitchesNothingOn()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        bosun::KeysFxStore effects(dir.filePath("keys-fx")); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3));
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QVERIFY(shown("keyboardModes"));
        QVERIFY(shown("viewBrightness"));
        QVERIFY(shown("viewLighting"));
        QVERIFY(shown("viewEffects"));
        QVERIFY(click("viewBrightness"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("brightnessView") && !shown("lightingView") && !shown("effectsView"), 3000);
        QVERIFY(click("viewLighting"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("brightnessView") && shown("lightingView") && !shown("effectsView"), 3000);
        QVERIFY(!shown("keysFxPanel")); // the effects are no longer in the GalleonCore page
        QVERIFY(click("viewEffects"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("brightnessView") && !shown("lightingView") && shown("effectsView") && shown("keysFxPanel"), 3000);
        QVERIFY(!QDir(dir.filePath("keys-fx")).exists()); // looking at the modes writes nothing
    }

    void theKeyboardEffectEditorChangesTheFieldsRefusesWhatBreaksTheFormatAndSavesOverTheFile()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        const QString folder = dir.filePath("keys-fx");
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        bosun::KeysFxEditor editor(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)}, {QStringLiteral("keysFxEditor"), QVariant::fromValue(&editor)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3));
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("effects"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxPanel"), 3000);
        QVERIFY(!shown("keysFxEditorForm"));
        QVERIFY(click("keysFxPreset0")); // Ocean
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxEdit"), 3000);
        QVERIFY(click("keysFxEdit"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxEditorForm"), 3000);
        QVERIFY(editor.editing());
        QVERIFY(shown("keysFxColours") && shown("keysFxTimeline"));
        // the preview: the drawing plays the colours of the draft (Ocean: #000040 at the start, half way to #0030a0 at 2.5 s), and the timeline shows where it is
        QCOMPARE(editor.colourAt(0), QStringLiteral("#000040"));
        QCOMPARE(editor.colourAt(2.5), QStringLiteral("#001870"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxPreview") && shown("keysFxPlayhead"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, QStringLiteral("keysFxPreview")).constFirst()->property("colour").toString() != QStringLiteral("#000000"), 3000);
        QVERIFY(!shown("keysFxEditSave") || !editor.dirty()); // nothing changed yet
        {
            const auto xOf = [root](const char *name) { return namedItems(root, QString::fromLatin1(name)).constFirst()->mapToScene(QPointF(0, 0)).x(); };
            const auto yOf = [root](const char *name) { return namedItems(root, QString::fromLatin1(name)).constFirst()->mapToScene(QPointF(0, 0)).y(); };
            window->resize(2600, 1200); // library, general settings and colours side by side
            QTRY_VERIFY_WITH_TIMEOUT(xOf("keysFxEditorForm") > xOf("keysFxLibrary") + 300 && xOf("keysFxColours") > xOf("keysFxEditorForm") + 300, 3000);
            window->resize(900, 900); // one column: one under the other
            QTRY_VERIFY_WITH_TIMEOUT(yOf("keysFxEditorForm") > yOf("keysFxLibrary") && yOf("keysFxColours") > yOf("keysFxEditorForm"), 3000);
        }
        // a change goes through the checks: a name that is not plain ASCII is refused and the draft stays as it was
        const QString before = editor.name();
        QVERIFY(!editor.setName(QStringLiteral("\u00e9t\u00e9")).isEmpty());
        QCOMPARE(editor.name(), before);
        QVERIFY(!editor.dirty());
        QVERIFY(editor.setName(QStringLiteral("Deep sea")).isEmpty());
        QVERIFY(editor.dirty());
        const qsizetype frames = editor.keyframes().size();
        QVERIFY(click("keysFxAddKeyframe"));
        QTRY_COMPARE(editor.keyframes().size(), frames + 1);
        QVERIFY(click("keysFxEditSave"));
        QTRY_VERIFY_WITH_TIMEOUT(!editor.dirty(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, QStringLiteral("keysFxName")).constFirst()->property("text").toString().contains("Deep sea"), 3000);
        QVERIFY(click("keysFxEditClose"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("keysFxEditorForm"), 3000);
        QVERIFY(!editor.editing());
        // editing never plays anything and never touches the choice of the glow
        QVERIFY(!QFile::exists(QDir(folder).filePath("active.keys-fx")));
        QVERIFY(!QFile::exists(dir.filePath("key-glow.json")));
    }

    void thePicturesOfAnEffectAreChosenUnderAColourInThePanelAndTheDrawingGoesKeyByKey()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        const QString folder = dir.filePath("keys-fx");
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        bosun::KeysFxEditor editor(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)}, {QStringLiteral("keysFxEditor"), QVariant::fromValue(&editor)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3));
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("effects"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxPanel"), 3000);
        QVERIFY(click("keysFxPreset0"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxEdit"), 3000);
        QVERIFY(click("keysFxEdit"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxColours"), 3000);
        QVERIFY(!shown("keysFxPictureChoice")); // no picture yet: nothing to choose from
        QVERIFY(!shown("keysFxAddPicture"));    // and no file chooser in this test: adding is not offered
        const auto leds = [root] { return namedItems(root, QStringLiteral("keysFxPreview")).constFirst()->property("leds").toMap(); };
        QVERIFY(leds().isEmpty()); // an effect of colours only is drawn in one colour

        const QString halves = dir.filePath("halves.svg");
        QVERIFY(writeFile(halves, svgsamples::LeftRedRightBlue));
        QVERIFY(editor.addTexture(halves).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxPictureChoice"), 3000);
        QVERIFY(click("keysFxKeyframePicture")); // the first colour shows it
        QTRY_COMPARE(editor.keyframes().constFirst().toMap().value("texture").toString(), QStringLiteral("halves"));
        QTRY_VERIFY_WITH_TIMEOUT(!leds().isEmpty(), 3000); // the drawing is now key by key
        QVERIFY(click("keysFxKeyframePictureNone"));
        QTRY_VERIFY_WITH_TIMEOUT(leds().isEmpty(), 3000);
        QVERIFY(shown("keysFxPicture")); // the picture is listed, with its own Remove
        QVERIFY(click("keysFxPictureRemove"));
        QTRY_VERIFY_WITH_TIMEOUT(editor.textures().isEmpty(), 3000);
        QVERIFY(!shown("keysFxPictureChoice"));
    }

    void aKeyboardEffectGivenAsAFileIsShownInTheWindowAndAddedOnlyWhenThePersonSaysYes()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        const QString folder = dir.filePath("keys-fx");
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto text = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 ? found.constFirst()->property("text").toString() : QString();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QVERIFY(!shown("keysFxIncoming")); // nothing is asked until a file arrives

        // An effect of four pictures arrives: the window shows what it holds and waits.
        QVERIFY(writeFile(dir.filePath("OnTheBeach.keys-fx"), galleond::encodeKeysFx(fourPictureEffect("OnTheBeach"))));
        effects.offerFile(dir.filePath("OnTheBeach.keys-fx"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxIncoming"), 3000);
        QCOMPARE(text("keysFxIncomingName"), QStringLiteral("OnTheBeach"));
        QVERIFY(text("keysFxIncomingDetails").contains(QStringLiteral("4 pictures")));
        QVERIFY(!shown("keysFxIncomingTaken"));
        QVERIFY(shown("keysFxIncomingAdd"));
        QVERIFY(QDir(folder).entryList({"*.keys-fx"}, QDir::Files).isEmpty()); // nothing added by being shown

        // Cancel: nothing is added.
        QVERIFY(click("keysFxIncomingCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("keysFxIncoming"), 3000);
        QVERIFY(QDir(folder).entryList({"*.keys-fx"}, QDir::Files).isEmpty());

        // The same file again, then Add: it joins the list and the window says so.
        effects.offerFile(dir.filePath("OnTheBeach.keys-fx"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxIncoming"), 3000);
        QVERIFY(click("keysFxIncomingAdd"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("keysFxIncoming"), 3000);
        QCOMPARE(QDir(folder).entryList({"*.keys-fx"}, QDir::Files), QStringList{QStringLiteral("onthebeach.keys-fx")});
        QVERIFY(root->property("message").toString().contains(QStringLiteral("OnTheBeach")));

        // Once more, with a name that is taken: it is said, and the first one is kept.
        effects.offerFile(dir.filePath("OnTheBeach.keys-fx"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxIncomingTaken"), 3000);
        QVERIFY(text("keysFxIncomingTaken").contains(QStringLiteral("OnTheBeach (2)")));
        QVERIFY(click("keysFxIncomingAdd"));
        QTRY_COMPARE(QDir(folder).entryList({"*.keys-fx"}, QDir::Files).size(), 2);

        // A file that is not an effect: the reason is shown, with a Close and no Add.
        QVERIFY(writeFile(dir.filePath("bad.keys-fx"), QByteArrayLiteral("not an effect")));
        effects.offerFile(dir.filePath("bad.keys-fx"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxIncomingError"), 3000);
        QVERIFY(text("keysFxIncomingError").startsWith(QStringLiteral("this is not an effect that can be used")));
        QVERIFY(!shown("keysFxIncomingAdd"));
        QVERIFY(click("keysFxIncomingCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("keysFxIncoming"), 3000);
        QCOMPARE(QDir(folder).entryList({"*.keys-fx"}, QDir::Files).size(), 2);
    }

    void aThemeGivenAsAFileIsShownInTheWindowAndInstalledOnlyWhenThePersonSaysYes()
    {
        const QTemporaryDir dir;
        const QString source = dir.filePath("source/pages.json");
        QVERIFY(QDir().mkpath(dir.filePath("source")));
        QVERIFY(writeFile(source, QByteArrayLiteral(R"({"version": 1, "home": "mine", "themes": [{"name": "Mine", "page": "mine", "color": "#336699"}],
            "pages": {"mine": {"keys": [{"key": 0, "label": "Next", "action": {"type": "media", "command": "next"}}]}},
            "dials": {"0": {"turn": {"type": "media", "command": "volume", "step": 7}}}})")));
        bosun::BosunBackend from(source, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        const QVariantMap exported = from.exportTheme(0, dir.filePath("mine"), {{"author", "A. Person"}, {"license", "CC-BY-SA-4.0"}, {"includeDials", true}});
        QVERIFY(exported.value("ok").toBool());

        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend::Tools tools{.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs"),
                                               .wallpaperRoot = dir.filePath("wallpapers")};
        bosun::BosunBackend backend(file, tools);
        bosun::ThemeOffer offer(backend); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("themeOffer"), QVariant::fromValue(&offer)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto text = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 ? found.constFirst()->property("text").toString() : QString();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QVERIFY(!shown("themeIncoming"));

        offer.offerFile(exported.value("file").toString());
        QTRY_VERIFY_WITH_TIMEOUT(shown("themeIncoming"), 3000);
        QCOMPARE(text("themeIncomingName"), QStringLiteral("Mine"));
        QVERIFY(text("themeIncomingDetails").contains(QStringLiteral("A. Person")));
        QVERIFY(!text("themeIncomingDetails").contains(QRegularExpression(QStringLiteral("(^|\\D)1 (keys|pictures|wallpapers)")))); // a count of one is never plural
        QVERIFY(shown("themeIncomingDials")); // the theme says what the dials do: the box is offered, unticked
        QCOMPARE(backend.themes().size(), 2); // nothing installed by being shown

        QVERIFY(click("themeIncomingCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("themeIncoming"), 3000);
        QCOMPARE(backend.themes().size(), 2);

        offer.offerFile(exported.value("file").toString());
        QTRY_VERIFY_WITH_TIMEOUT(shown("themeIncoming"), 3000);
        QVERIFY(click("themeIncomingInstall"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("themeIncoming"), 3000);
        QCOMPARE(backend.themes().size(), 3);
        QVERIFY(root->property("message").toString().contains(QStringLiteral("Mine")));

        QVERIFY(writeFile(dir.filePath("bad.gctheme"), QByteArrayLiteral("not a theme")));
        offer.offerFile(dir.filePath("bad.gctheme"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("themeIncomingError"), 3000);
        QVERIFY(!shown("themeIncomingInstall"));
        QVERIFY(click("themeIncomingCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown("themeIncoming"), 3000);
        QCOMPARE(backend.themes().size(), 3);
    }

    void aPictureIsAddedToAnEffectChosenUnderAColourDrawnKeyByKeyAndSavedWithTheEffect()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("keys-fx");
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        bosun::KeysFxEditor editor(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        QString file;
        QVERIFY(galleond::createKeysFx(folder, &file).isEmpty());
        QVERIFY(editor.open(file).isEmpty());
        QVERIFY(!editor.usesTextures());
        QVERIFY(editor.ledColoursAt(0.0).isEmpty()); // no picture: the drawing is one colour, as before

        const QString halves = dir.filePath("Left Right!.svg");
        QVERIFY(writeFile(halves, svgsamples::LeftRedRightBlue));
        QVERIFY2(editor.addTexture(halves).isEmpty(), "a picture on the list is added");
        QCOMPARE(editor.textures().size(), qsizetype{1});
        QCOMPARE(editor.textures().constFirst().toMap().value("id").toString(), QStringLiteral("left-right")); // the id comes from the name of the file
        QVERIFY(editor.dirty());
        QVERIFY(!editor.usesTextures()); // added, but no colour shows it yet
        QVERIFY(editor.setKeyframeTexture(0, QStringLiteral("left-right")).isEmpty());
        QVERIFY(editor.usesTextures());
        QCOMPARE(editor.keyframes().constFirst().toMap().value("texture").toString(), QStringLiteral("left-right"));

        // each LED has the colour of its place: the far left is in the red half, the far right in the blue one
        const auto &places = galleond::builtInLedPositions();
        const auto left = std::ranges::min_element(places, {}, &galleon::keyboard::LedPosition::x);
        const auto right = std::ranges::max_element(places, {}, &galleon::keyboard::LedPosition::x);
        const QVariantMap leds = editor.ledColoursAt(0.0);
        QCOMPARE(static_cast<std::size_t>(leds.size()), places.size()); // one colour for every LED that has a place
        QCOMPARE(leds.value(QString::number(left->led)).toString(), QStringLiteral("#ff0000"));
        QCOMPARE(leds.value(QString::number(right->led)).toString(), QStringLiteral("#0000ff"));

        // refused, with the reason, and the draft stays as it was
        QVERIFY(!editor.removeTexture(0).isEmpty()); // a colour shows it
        QVERIFY(!editor.setKeyframeTexture(0, QStringLiteral("none-such")).isEmpty());
        const QString evil = dir.filePath("evil.svg");
        QVERIFY(writeFile(evil, R"(<svg viewBox="0 0 1 1"><script>alert(1)</script></svg>)"));
        QVERIFY(editor.addTexture(evil).contains(QStringLiteral("cannot be used")));
        QVERIFY(!editor.addTexture(dir.path()).isEmpty());                 // a folder
        QVERIFY(!editor.addTexture(dir.filePath("absent.svg")).isEmpty()); // nothing there
        const QString big = dir.filePath("big.svg");
        QVERIFY(writeFile(big, QByteArray(static_cast<qsizetype>(galleon::keyboard::MaxSvgTextureBytes) + 1, ' ')));
        QVERIFY(editor.addTexture(big).contains(QStringLiteral("too big")));
        QCOMPARE(editor.textures().size(), qsizetype{1});

        // saved with the effect (as a version 2 file), and open again with the picture
        QVERIFY(editor.save().isEmpty());
        editor.close();
        QVERIFY(editor.open(file).isEmpty());
        QCOMPARE(editor.textures().size(), qsizetype{1});
        QVERIFY(editor.usesTextures());
        // taken away from under the colour first, then removed
        QVERIFY(editor.setKeyframeTexture(0, QString()).isEmpty());
        QVERIFY(!editor.usesTextures());
        QVERIFY(editor.removeTexture(0).isEmpty());
        QVERIFY(editor.textures().isEmpty());
        QVERIFY(!QFile::exists(QDir(folder).filePath("active.keys-fx"))); // none of this plays anything
    }

    void creatingAnEffectFromThePanelAddsItAndOpensItAndTheStoreImportsAndExportsFilesStrictly()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        const QString folder = dir.filePath("keys-fx");
        bosun::KeysFxStore effects(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        bosun::KeysFxEditor editor(folder); // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("keysFx"), QVariant::fromValue(&effects)}, {QStringLiteral("keysFxEditor"), QVariant::fromValue(&editor)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3));
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("effects"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        const auto click = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && QMetaObject::invokeMethod(found.constFirst(), "clicked");
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("keysFxCreate"), 3000);
        QVERIFY(!shown("keysFxImport")); // no file chooser here: import and export are not offered
        QVERIFY(shown("keysFxFindOnWebsite")); // the way to the published effects needs no file chooser
        QVERIFY(click("keysFxCreate"));
        QTRY_VERIFY_WITH_TIMEOUT(editor.editing() && shown("keysFxEditorForm"), 3000); // the new effect is open to be set
        QCOMPARE(editor.name(), QStringLiteral("My effect"));
        QVERIFY(QFile::exists(QDir(folder).filePath("my-effect.keys-fx")));
        QVERIFY(!QFile::exists(QDir(folder).filePath("active.keys-fx"))); // creating does not play it
        editor.close();

        // the two effects that come with the program for a start are on offer
        const QStringList presets = effects.presetNames();
        QVERIFY(presets.contains(QStringLiteral("Breathing")) && presets.contains(QStringLiteral("RGB cycle")));

        // an effect from another place: strict, saved again under our own name, never played
        const QString source = dir.filePath("given.keys-fx");
        QVERIFY(writeFile(source, R"({"format":"galleon-keys-fx","version":1,"name":"Given","duration":4,"loop":true,)"
                                  R"("keyframes":[{"at":0,"colour":"#102030","blend":"fade"},{"at":2,"colour":"#304050","blend":"step"}],"instructions":[]})"));
        QVERIFY(effects.importFrom(source).isEmpty());
        QCOMPARE(effects.lastFile(), QStringLiteral("given.keys-fx"));
        QVERIFY(!QFile::exists(QDir(folder).filePath("active.keys-fx")));
        QVERIFY(writeFile(dir.filePath("bad.keys-fx"), "{ \"format\": \"something else\" }"));
        QVERIFY(!effects.importFrom(dir.filePath("bad.keys-fx")).isEmpty());
        QVERIFY(!effects.importFrom(dir.filePath("absent.keys-fx")).isEmpty());
        // and one of ours written out
        const QString out = dir.filePath("out.keys-fx");
        QVERIFY(effects.exportTo(QStringLiteral("given.keys-fx"), out).isEmpty());
        QVERIFY(QFile::exists(out));
        QVERIFY(!effects.exportTo(QStringLiteral("given.keys-fx"), dir.filePath("out.txt")).isEmpty()); // not named .keys-fx
        QVERIFY(!effects.exportTo(QStringLiteral("../pages.json"), out).isEmpty()); // never a path
    }

    void theKeysGlowUnderTheFingersOnlyOnceChosenAndTheChoiceIsWrittenForGalleondAndNothingIsOfferedWhereItCannotBeDone()
    {
        for (const bool supported : {true, false}) {
            const QTemporaryDir dir;
            const QString file = dir.filePath("pages.json");
            QVERIFY(writeFile(file, twoThemes()));
            const bosun::BosunBackend backend(file);
            QQmlApplicationEngine engine;
            engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
            const bosun::DaemonStatus daemon("/nonexistent/systemctl");
            const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
            engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
            engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
            engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
            const bosun::AppearanceStore appearance{QString()};
            bosun::KeyGlowStore glow(dir.filePath("key-glow.json"), supported); // NOLINT(misc-const-correctness): the QML calls its non-const methods
            engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                         {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                         {QStringLiteral("keyGlow"), QVariant::fromValue(&glow)},
                                         {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
            engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
            QVERIFY(!engine.rootObjects().isEmpty());
            QObject *root = engine.rootObjects().constFirst();
            QVERIFY(root->setProperty("currentTab", 3)); // the keyboard
            auto *window = qobject_cast<QQuickWindow *>(root);
            QVERIFY(window);
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            root->setProperty("keyboardView", QStringLiteral("lighting"));
            const auto shown = [root](const char *name) {
                const auto found = namedItems(root, QString::fromLatin1(name));
                return found.size() == 1 && found.constFirst()->isVisible();
            };
            QTRY_VERIFY_WITH_TIMEOUT(shown("lightingToggle"), 3000); // the view is up
            if (!supported) {
                QVERIFY(!shown("keyGlowToggle"));
                QVERIFY(!shown("keyGlowNote"));
                continue;
            }
            QTRY_VERIFY_WITH_TIMEOUT(shown("keyGlowToggle"), 3000);
            QVERIFY(shown("keyGlowNote"));
            QVERIFY(!shown("keyGlowSwatches")); // the colour is chosen once the glow is on: there is nothing to colour before
            QVERIFY(!shown("keyGlowColourLabel"));
            QQuickItem *toggle = namedItems(root, QStringLiteral("keyGlowToggle")).constFirst();
            QVERIFY(!toggle->property("selected").toBool()); // off until chosen
            QVERIFY(!glow.allow());
            QVERIFY(!QFile::exists(dir.filePath("key-glow.json"))); // looking at the tab writes nothing
            QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
            QVERIFY(glow.allow());
            QVERIFY(toggle->property("selected").toBool());
            QCOMPARE(galleond::keyGlowAllowed(dir.filePath("key-glow.json")), true); // what galleond reads
            QVERIFY(!QFile::exists(dir.filePath("key-signals.json"))); // and it is not the choice of other programs
            QTRY_VERIFY_WITH_TIMEOUT(shown("keyGlowSwatches"), 3000); // now the colour of the keys you press can be chosen, as for the keyboard
            QVERIFY(shown("keyGlowColourLabel"));
            QQuickItem *swatches = namedItems(root, QStringLiteral("keyGlowSwatches")).constFirst();
            QVERIFY(QMetaObject::invokeMethod(swatches, "picked", Q_ARG(QString, QStringLiteral("#e53935"))));
            QCOMPARE(glow.colour(), QStringLiteral("#e53935"));
            QCOMPARE(galleond::keyGlowChoice(dir.filePath("key-glow.json")).colour, (galleon::keyboard::Rgb{0xe5, 0x39, 0x35})); // what galleond reads
            QVERIFY(glow.allow()); // choosing a colour does not change the choice of the glow
            QTRY_VERIFY_WITH_TIMEOUT(shown("keyGlowStyles"), 3000); // the style is chosen once the effect is on
            QVERIFY(!shown("keyGlowSpeeds"));                       // and the speed only matters for the ripple
            QQuickItem *rippleStyle = namedItems(root, QStringLiteral("keyGlowStyleripple")).constFirst();
            QVERIFY(!rippleStyle->property("selected").toBool());
            QVERIFY(QMetaObject::invokeMethod(rippleStyle, "clicked"));
            QCOMPARE(glow.style(), QStringLiteral("ripple"));
            QCOMPARE(galleond::keyGlowChoice(dir.filePath("key-glow.json")).style, galleond::KeyGlowStyle::Ripple); // what galleond reads
            QTRY_VERIFY_WITH_TIMEOUT(shown("keyGlowSpeeds"), 3000);
            QVERIFY(namedItems(root, QStringLiteral("keyGlowStyleripple")).constFirst()->property("selected").toBool());
            QQuickItem *fast = namedItems(root, QStringLiteral("keyGlowSpeed600")).constFirst();
            QVERIFY(QMetaObject::invokeMethod(fast, "clicked"));
            QCOMPARE(glow.speed(), 600);
            QVERIFY(glow.allow()); // neither the style nor the speed switch the effect on or off
            QVERIFY(QMetaObject::invokeMethod(namedItems(root, QStringLiteral("keyGlowStyleglow")).constFirst(), "clicked"));
            QTRY_VERIFY_WITH_TIMEOUT(!shown("keyGlowSpeeds"), 3000); // back to the glow: no speed to choose
            QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
            QVERIFY(!glow.allow());
            QCOMPARE(galleond::keyGlowAllowed(dir.filePath("key-glow.json")), false);
            QTRY_VERIFY_WITH_TIMEOUT(!shown("keyGlowSwatches"), 3000); // switched off: no colour to choose
            QVERIFY(!shown("keyGlowStyles"));                          // nor style
            QCOMPARE(glow.colour(), QStringLiteral("#e53935")); // and the colour is kept for the next time
        }
    }

    void theOptionsOfEachModeAreUnderTheAppearanceButtonsAndTheColoursAreOnlyForOneColour()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        bosun::AppearanceStore appearance{QString()}; // NOLINT(misc-const-correctness): the QML calls its non-const methods
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("padFollowsTabs"), false},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        const auto item = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 ? found.constFirst() : nullptr;
        };
        const auto shown = [&item](const char *name) {
            const QQuickItem *found = item(name);
            return found != nullptr && found->isVisible();
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("appearanceUniform"), 3000);
        // One colour: its colours are under the buttons of the appearance (where the options of the other modes are), not in the block of the live lighting above.
        QVERIFY(QMetaObject::invokeMethod(item("appearanceUniform"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("lightingSwatches"), 3000);
        QVERIFY(!shown("rainbowSpeeds"));
        QVERIFY(!shown("skyAnimated"));
        const auto top = [&item](const char *name) { return item(name)->mapToScene(QPointF(0, 0)).y(); };
        QVERIFY(top("lightingSwatches") > top("appearanceUniform"));
        QVERIFY(top("lightingSwatches") < top("keyboardMap"));
        QVERIFY(top("lightingToggle") < top("appearanceUniform")); // the live lighting block is above the appearance: the colours are not in it
        // The rainbow: its speed, and no colours (they would not be used).
        QVERIFY(QMetaObject::invokeMethod(item("appearanceRainbow"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("rainbowSpeeds"), 3000);
        QVERIFY(!shown("lightingSwatches"));
        QVERIFY(!shown("skyAnimated"));
        // The sky: its own options, and no colours.
        QVERIFY(QMetaObject::invokeMethod(item("appearanceSky"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("skyAnimated"), 3000);
        QVERIFY(!shown("lightingSwatches"));
        QVERIFY(!shown("rainbowSpeeds"));
        // Back to one colour: choosing one sets it, and the colours show the one that is in force.
        QVERIFY(QMetaObject::invokeMethod(item("appearanceUniform"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("lightingSwatches"), 3000);
        QVERIFY(QMetaObject::invokeMethod(item("lightingSwatches"), "picked", Q_ARG(QString, QStringLiteral("#ff9800"))));
        QCOMPARE(appearance.colour().name(), QStringLiteral("#ff9800"));
        QTRY_COMPARE_WITH_TIMEOUT(item("lightingSwatches")->property("color").toString().toLower(), QStringLiteral("#ff9800"), 3000);
    }

    void theKeyCalibrationIsNotOnTheKeyboardTabUnlessBosunWasStartedForIt()
    {
        // Without --mapkeys Bosun is given no calibration: the lighting view shows no trace of it.
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)},
                                     {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QVERIFY(root->setProperty("currentTab", 3));
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        const auto shown = [root](const char *name) {
            const auto found = namedItems(root, QString::fromLatin1(name));
            return found.size() == 1 && found.constFirst()->isVisible();
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown("lightingToggle"), 3000); // the view is up, the rest of its tools are there
        QVERIFY(shown("keyboardMap"));
        QVERIFY(!shown("lightingRestoreToggle")); // no store of the choice given: nothing is offered
        QVERIFY(!shown("keySignalsToggle"));
        for (const char *name : {"calibrationBegin", "calibrationRestart", "calibrationNeedsLighting", "calibrationPanel"})
            QVERIFY2(!shown(name), name);
    }

    void theDrawingOfTheKeyboardMovesAsTheKeysDoAndOnlyWhileItIsOnScreenAndShowsWhatTheKeysShow()
    {
        const QString connectionName = QStringLiteral("fake-galleond-for-the-moving-drawing");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
        LightingEndpoint endpoint;
        QVERIFY(bus.registerObject("/org/galleoncore/Lighting", &endpoint, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(bus.registerService(bosun::DaemonStatus::BusName));
        const auto cleanUp = qScopeGuard([&] {
            bus.unregisterObject("/org/galleoncore/Lighting");
            bus.unregisterService(bosun::DaemonStatus::BusName);
            QDBusConnection::disconnectFromBus(connectionName);
        });
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        bosun::AppearanceStore appearance(dir.filePath("lighting-appearance.json"));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.lightingState() == QStringLiteral("holding"), 3000);
        QVERIFY(root->setProperty("currentTab", 3)); // the keyboard tab
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("lighting")));
        auto *clock = root->findChild<QObject *>(QStringLiteral("previewClock"));
        QVERIFY(clock);

        // One colour: a still drawing, no clock.
        QVERIFY(appearance.setUniform(10, 20, 30).isEmpty());
        QVERIFY(!clock->property("running").toBool());

        // A rainbow with a speed: eight images a second, and the colours really change.
        QVERIFY(appearance.setRainbow(300).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(clock->property("running").toBool(), 2000);
        QCOMPARE(clock->property("interval").toInt(), 125);
        const QVariantMap first = root->property("lampColors").toMap();
        QTRY_VERIFY_WITH_TIMEOUT(root->property("lampColors").toMap() != first, 3000);

        // A rainbow standing still does not need a clock; the sky follows the hour each minute, or shimmers eight times a second.
        QVERIFY(appearance.setRainbow(0).isEmpty());
        QVERIFY(!clock->property("running").toBool());
        QVERIFY(appearance.setSky().isEmpty());
        QVERIFY(clock->property("running").toBool());
        QCOMPARE(clock->property("interval").toInt(), 125);
        QVERIFY(appearance.setSkyAnimated(false).isEmpty());
        QCOMPARE(clock->property("interval").toInt(), 60000);
        QVERIFY(appearance.setSkyAnimated(true).isEmpty());
        QCOMPARE(clock->property("interval").toInt(), 125);

        // The other half of the tab, or another tab: nothing to draw, nothing to redraw.
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("brightness")));
        QVERIFY(!clock->property("running").toBool());
        QVERIFY(root->setProperty("keyboardView", QStringLiteral("lighting")));
        QVERIFY(clock->property("running").toBool());
        QVERIFY(root->setProperty("currentTab", 0));
        QVERIFY(!clock->property("running").toBool());
    }

    void theDialsTabPutsTheRingsOutOrSetsTheirLevelAndWritesTheFileThatGalleondReads()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const QString ringsFile = dir.filePath("dial-rings.json");
        const bosun::RingStore rings(ringsFile);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("rings"), QVariant::fromValue(&rings)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        const auto tabs = root->property("tabs").toList();
        QCOMPARE(tabs.constLast().toMap().value("kind").toString(), QStringLiteral("dials")); // after the screensavers
        auto *page = root->findChild<QQuickItem *>("dialsPage");
        QVERIFY(page);
        QVERIFY(!page->isVisible()); // only on its own tab
        QVERIFY(root->setProperty("currentTab", static_cast<int>(tabs.size()) - 1));
        QVERIFY(page->isVisible());

        auto *lit = root->findChild<QQuickItem *>("ringsLit");
        auto *out = root->findChild<QQuickItem *>("ringsOut");
        auto *level = root->findChild<QQuickItem *>("ringsLevel");
        QVERIFY(lit);
        QVERIFY(out);
        QVERIFY(level);
        QVERIFY(lit->property("selected").toBool()); // as they always were
        QVERIFY(!out->property("selected").toBool());
        QCOMPARE(level->property("value").toInt(), 1000);
        QVERIFY(level->property("enabledLook").toBool());

        QVERIFY(QMetaObject::invokeMethod(level, "committed", Q_ARG(int, 400)));
        QCOMPARE(galleond::readRingSettings(ringsFile).value_or(galleond::RingSettings{}), (galleond::RingSettings{.lit = true, .level = 400}));

        QVERIFY(QMetaObject::invokeMethod(out, "clicked"));
        QVERIFY(out->property("selected").toBool());
        QVERIFY(!lit->property("selected").toBool());
        QVERIFY(!level->property("enabledLook").toBool()); // a level means nothing while they are out
        QCOMPARE(galleond::readRingSettings(ringsFile).value_or(galleond::RingSettings{}), (galleond::RingSettings{.lit = false, .level = 400}));

        QVERIFY(QMetaObject::invokeMethod(lit, "clicked"));
        QCOMPARE(galleond::readRingSettings(ringsFile).value_or(galleond::RingSettings{}), (galleond::RingSettings{.lit = true, .level = 400}));
        QCOMPARE(level->property("value").toInt(), 400); // the file's level is shown again

        // The colour of each ring: "follow the theme" (left) and "white" (right) are in force as they always were, and no swatch is marked.
        auto *leftDefault = root->findChild<QQuickItem *>("leftRingDefault");
        auto *rightDefault = root->findChild<QQuickItem *>("rightRingDefault");
        auto *leftSwatches = root->findChild<QQuickItem *>("leftRingSwatches");
        auto *rightSwatches = root->findChild<QQuickItem *>("rightRingSwatches");
        QVERIFY(leftDefault);
        QVERIFY(rightDefault);
        QVERIFY(leftSwatches);
        QVERIFY(rightSwatches);
        QVERIFY(leftDefault->property("selected").toBool());
        QVERIFY(rightDefault->property("selected").toBool());
        QCOMPARE(leftSwatches->property("color").toString(), QString());
        QVERIFY(!leftSwatches->property("showField").toBool()); // swatches only: no free #rrggbb field for the rings

        // A swatch picked for the left ring: written for galleond, the left one is no longer "follow the theme", and the right one is untouched.
        QVERIFY(QMetaObject::invokeMethod(leftSwatches, "picked", Q_ARG(QString, QStringLiteral("#1e88e5"))));
        QCOMPARE(galleond::readRingSettings(ringsFile).value_or(galleond::RingSettings{}),
                 (galleond::RingSettings{.lit = true, .level = 400, .left = 0x1e88e5U, .right = std::nullopt}));
        QVERIFY(!leftDefault->property("selected").toBool());
        QCOMPARE(leftSwatches->property("color").toString(), QStringLiteral("#1e88e5"));
        QVERIFY(rightDefault->property("selected").toBool());

        // The same for the right ring, then each goes back to its default by its own button.
        QVERIFY(QMetaObject::invokeMethod(rightSwatches, "picked", Q_ARG(QString, QStringLiteral("#ffd600"))));
        QVERIFY(!rightDefault->property("selected").toBool());
        QCOMPARE(galleond::readRingSettings(ringsFile).value_or(galleond::RingSettings{}),
                 (galleond::RingSettings{.lit = true, .level = 400, .left = 0x1e88e5U, .right = 0xffd600U}));
        QVERIFY(QMetaObject::invokeMethod(leftDefault, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(rightDefault, "clicked"));
        QVERIFY(leftDefault->property("selected").toBool());
        QVERIFY(rightDefault->property("selected").toBool());
        QCOMPARE(galleond::readRingSettings(ringsFile).value_or(galleond::RingSettings{}), (galleond::RingSettings{.lit = true, .level = 400}));
    }

    void theLightStripIsSevenEqualSectionsEachLitByItsOwnLedAndColouredLikeAKey()
    {
        const QString connectionName = QStringLiteral("fake-galleond-for-the-strip");
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
        LightingEndpoint endpoint;
        QVERIFY(bus.registerObject("/org/galleoncore/Lighting", &endpoint, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(bus.registerService(bosun::DaemonStatus::BusName));
        const auto cleanUp = qScopeGuard([&] {
            bus.unregisterObject("/org/galleoncore/Lighting");
            bus.unregisterService(bosun::DaemonStatus::BusName);
            QDBusConnection::disconnectFromBus(connectionName);
        });
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const QString appearanceFile = dir.filePath("lighting-appearance.json");
        const bosun::AppearanceStore appearance(appearanceFile);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.lightingActive(), 3000);
        QVERIFY(root->setProperty("currentTab", 3));

        // Seven sections in a row, equal, the first at the left end of the bar, the fourth in the middle, the seventh at the right end.
        QList<QQuickItem *> sections;
        for (int position = 1; position <= 7; ++position) {
            const auto found = namedItemsInKeyboardTab(root, QStringLiteral("stripSection%1").arg(position));
            QCOMPARE(found.size(), 1);
            sections << found.constFirst();
        }
        const double width = sections.constFirst()->width();
        for (int i = 1; i < 7; ++i) {
            QCOMPARE(sections.at(i)->width(), width);
            QVERIFY(sections.at(i)->x() > sections.at(i - 1)->x());
            QCOMPARE(sections.at(i)->y(), sections.constFirst()->y());
        }
        const double step = sections.at(1)->x() - sections.at(0)->x();
        for (int i = 2; i < 7; ++i)
            QVERIFY(qAbs((sections.at(i)->x() - sections.at(i - 1)->x()) - step) < 0.6); // regular divisions
        root->setProperty("keyboardView", QStringLiteral("lighting")); // the live lighting half of the tab
        auto *board = root->findChild<QQuickItem *>("keyboardMap");
        QVERIFY(board);
        const double middle = sections.at(3)->x() + width / 2;
        QVERIFY(qAbs(middle - (sections.constFirst()->x() + sections.constLast()->x() + width) / 2) < 0.6); // the fourth is in the middle

        // A real click on the fourth section chooses it, and a colour then goes to LED 142, the fourth LED of the strip, alone.
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        // The drawing is down the tab: scroll to it first, as a person would.
        auto *scroll = root->findChild<QQuickItem *>("keyboardScroll");
        QVERIFY(scroll);
        auto *content = scroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        // The drawing answers clicks only while galleond holds the keys, and the state that the fake daemon reports (it comes by the bus) changes
        // the text above the drawing, so the layout moves: wait for the state first, then scroll and aim until the aim holds still.
        QTRY_VERIFY_WITH_TIMEOUT(root->property("keysShowTheDrawing").toBool(), 5000);
        QPoint centre;
        const auto aim = [&] {
            scroll->setProperty("contentY", qMax(0.0, sections.at(3)->mapToItem(content, QPointF(0, 0)).y() - 60));
            const QPoint now = sections.at(3)->mapToScene(QPointF(sections.at(3)->width() / 2, sections.at(3)->height() / 2)).toPoint();
            const bool still = now == centre;
            centre = now;
            return still && window->contentItem()->boundingRect().contains(centre) && sections.at(3)->isEnabled();
        };
        QTRY_VERIFY_WITH_TIMEOUT(aim(), 5000);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre);
        QCOMPARE(root->property("selectedCap").toInt(), 104);
        QCOMPARE(root->property("selectedLamps").toList(), (QVariantList{1004}));
        auto *swatches = root->findChild<QQuickItem *>("lampSwatches");
        QVERIFY(swatches);
        QVERIFY(QMetaObject::invokeMethod(swatches, "picked", Q_ARG(QString, QStringLiteral("#1e88e5"))));
        const auto written = galleond::readAppearance(appearanceFile);
        QVERIFY(written.has_value());
        QCOMPARE(written.value_or(galleon::keyboard::Appearance{}).retouches.size(), std::size_t{1});
        QCOMPARE(written.value_or(galleon::keyboard::Appearance{}).retouches.front().led, 142); // the fourth LED of the strip, alone
        QCOMPARE(written.value_or(galleon::keyboard::Appearance{}).retouches.front().colour.red, 30);
        QCOMPARE(written.value_or(galleon::keyboard::Appearance{}).retouches.front().colour.green, 136);
        QCOMPARE(written.value_or(galleon::keyboard::Appearance{}).retouches.front().colour.blue, 229);
    }

    void theKeyCalibrationScreenReadsTheKeysOfItsWindowOnlyWhileItIsOpen()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        FakeCalibrationLights lights;
        bosun::KeyCalibration calibration(lights, dir.filePath("keymap.json"));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("keyCalibration"), QVariant::fromValue(&calibration)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *window = qobject_cast<QQuickWindow *>(root);
        QVERIFY(window);
        window->show();
        const QVariantList tabs = root->property("tabs").toList();
        for (int i = 0; i < tabs.size(); ++i) {
            if (tabs.at(i).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("keyboard"))
                root->setProperty("currentTab", i); // the calibration is on the keyboard tab
        }
        root->setProperty("keyboardView", QStringLiteral("lighting")); // the live lighting half of the tab
        auto *panel = root->findChild<QQuickItem *>("calibrationPanel");
        QVERIFY(panel);
        QVERIFY(root->findChild<QQuickItem *>("calibrationBegin"));
#ifdef Q_OS_WIN
        constexpr quint32 codeA = 0x1E;
#else
        constexpr quint32 codeA = 38;
#endif
        const auto press = [window](quint32 nativeScanCode) {
            QKeyEvent event(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, nativeScanCode, 0, 0, QStringLiteral("a"));
            QCoreApplication::sendEvent(window, &event);
        };

        // Not started: the screen is not there and a key press reaches nothing.
        QVERIFY(!panel->isVisible());
        press(codeA);
        QCOMPARE(calibration.passed(), 0);
        QVERIFY(lights.ledsLit.isEmpty());

        // Started: the first LED is lit alone, the key of the window answers it, and the next LED is lit.
        QVERIFY(calibration.begin(false).isEmpty());
        QTRY_VERIFY(panel->isVisible());
        QCOMPARE(lights.ledsLit, (QList<int>{0}));
        QTRY_VERIFY(panel->hasActiveFocus());
        press(codeA);
        QCOMPARE(calibration.currentLed(), 1);
        QCOMPARE(lights.ledsLit, (QList<int>{0, 1}));
        QVERIFY(QFile::exists(dir.filePath("keymap.json")));

        // The buttons answer too: nothing lit up, back.
        auto *none = root->findChild<QQuickItem *>("calibrationNone");
        auto *back = root->findChild<QQuickItem *>("calibrationBack");
        QVERIFY(none);
        QVERIFY(back);
        QVERIFY(QMetaObject::invokeMethod(none, "clicked"));
        QCOMPARE(calibration.currentLed(), 2);
        QVERIFY(QMetaObject::invokeMethod(back, "clicked"));
        QCOMPARE(calibration.currentLed(), 1);

        // A key the system keeps can be chosen on the screen instead of pressed (Fn here: it has no code to press).
        QTRY_VERIFY_WITH_TIMEOUT(namedItems(root, "calibrationSpecial65281").size() == 1, 3000); // made by a Repeater
        auto *fn = namedItems(root, "calibrationSpecial65281").constFirst();
        QVERIFY(fn);
        const int before = calibration.currentLed();
        QVERIFY(QMetaObject::invokeMethod(fn, "clicked"));
        QCOMPARE(calibration.currentLed(), before + 1);

        // Stopped: the screen goes away and the keys are ignored again.
        auto *stop = root->findChild<QQuickItem *>("calibrationStop");
        QVERIFY(stop);
        QVERIFY(QMetaObject::invokeMethod(stop, "clicked"));
        QTRY_VERIFY(!panel->isVisible());
        const int passed = calibration.passed();
        press(codeA);
        QCOMPARE(calibration.passed(), passed);
    }

    void aKeyOfTheKeyboardDrawingTakesTheColourPickedForItAndNothingIsSent()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        auto *board = root->findChild<QQuickItem *>("keyboardMap");
        QVERIFY(board);
        // The live lighting is off: the drawing is only a preview, and it is greyed.
        QVERIFY(board->opacity() < 0.6);

        // A key with no colour is out: dark grey, not white (as on the keyboard when the live lighting is switched on).
        const auto noColour = namedItemsInKeyboardTab(root, "cap0");
        QCOMPARE(noColour.size(), 1);
        QVERIFY(noColour.constFirst()->property("light").value<QColor>().lightnessF() < 0.35);

        // The drawing knows the 94 key lamps, and the caps that carry them.
        QCOMPARE(board->property("allLamps").toList().size(), 94);
        QVERIFY(board->property("map").toMap().value("caps").toList().size() > 80);
        QVERIFY(root->property("lampColors").toMap().isEmpty());
        QCOMPARE(root->property("selectedCap").toInt(), -1);

        // Clicking a cap chooses it, with the lamps under it.
        const QVariantMap cap = board->property("map").toMap().value("caps").toList().at(40).toMap();
        const QVariantList lamps = cap.value("lamps").toList();
        QVERIFY(!lamps.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(board, "capClicked", Q_ARG(int, 40), Q_ARG(QVariant, QVariant(lamps))));
        QCOMPARE(root->property("selectedCap").toInt(), 40);
        QCOMPARE(root->property("selectedLamps").toList(), lamps);

        // A colour picked for it goes to its lamps and to no other (it is a retouch of its LED over dark keys).
        auto *swatches = root->findChild<QQuickItem *>("lampSwatches");
        QVERIFY(swatches);
        QVERIFY(QMetaObject::invokeMethod(swatches, "picked", Q_ARG(QString, QStringLiteral("#e53935"))));
        const QVariantMap colours = root->property("lampColors").toMap();
        QVERIFY(colours.size() >= lamps.size());
        QVERIFY(colours.size() < 5); // a key and its other parts (Enter has two), not the keyboard
        for (const QString &lamp : colours.keys())
            QCOMPARE(colours.value(lamp).toString(), QStringLiteral("#e53935"));
        QCOMPARE(colours.value(lamps.constFirst().toString()).toString(), QStringLiteral("#e53935"));
        // The live lighting is off: the colour is kept, but the drawing stays black and grey (and cannot be clicked).
        const auto stillGrey = namedItemsInKeyboardTab(root, "cap40");
        QCOMPARE(stillGrey.size(), 1);
        QVERIFY(stillGrey.constFirst()->property("light").value<QColor>().lightnessF() < 0.35);
        QVERIFY(!board->isEnabled());

        // The rainbow gives every lamp a colour, a different one at each end of the keyboard.
        QVariant rainbow;
        QVERIFY(QMetaObject::invokeMethod(board, "rainbow", Q_RETURN_ARG(QVariant, rainbow)));
        const QVariantMap all = rainbow.toMap();
        QCOMPARE(all.size(), 94 + 7); // the 94 lamps of the keys and the seven sections of the light strip
        QVERIFY(all.value("0").toString() != all.value("85").toString());
        QVERIFY(all.value("1001").toString() != all.value("1007").toString()); // the strip too runs from one colour to another

        // Clearing forgets the colours and the choice.
        auto *clear = root->findChild<QQuickItem *>("lampsClear");
        QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QVERIFY(root->property("lampColors").toMap().isEmpty());
        QCOMPARE(root->property("selectedCap").toInt(), -1);
    }

    void theAppearanceSelectorChoosesTheBaseAndTheSpeedOfTheRainbowAndWritesThem()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const QString appearanceFile = dir.filePath("lighting-appearance.json");
        const bosun::AppearanceStore appearance(appearanceFile);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        const QVariantList tabs = root->property("tabs").toList();
        for (int i = 0; i < tabs.size(); ++i) {
            if (tabs.at(i).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("keyboard"))
                root->setProperty("currentTab", i);
        }
        root->setProperty("keyboardView", QStringLiteral("lighting")); // the live lighting half of the tab
        auto *uniform = root->findChild<QQuickItem *>("appearanceUniform");
        QVERIFY(uniform);
        auto *rainbow = root->findChild<QQuickItem *>("appearanceRainbow");
        QVERIFY(rainbow);
        auto *speeds = root->findChild<QQuickItem *>("rainbowSpeeds");
        QVERIFY(speeds);

        // At the start: one colour, and no choice of speed (there is no rainbow).
        QVERIFY(uniform->property("selected").toBool());
        QVERIFY(!rainbow->property("selected").toBool());
        QVERIFY(!speeds->isVisible());

        // The rainbow is chosen: it is written (fixed), the speeds appear.
        QVERIFY(QMetaObject::invokeMethod(rainbow, "clicked"));
        QVERIFY(rainbow->property("selected").toBool());
        QVERIFY(speeds->property("visible").toBool());
        QCOMPARE(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).base, galleon::keyboard::BaseType::Rainbow);

        // A speed is chosen: it is written and marked.
        const auto mediums = namedItems(root, "rainbowSpeed100");
        QCOMPARE(mediums.size(), 1);
        QQuickItem *medium = mediums.constFirst();
        QVERIFY(QMetaObject::invokeMethod(medium, "clicked"));
        QVERIFY(medium->property("selected").toBool());
        QCOMPARE(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).rainbowSpeed, 100);

        // The level: a slider next to the base; a committed value is written to the file, and the file's value is shown at the start.
        auto *level = root->findChild<QQuickItem *>("appearanceLevel");
        QVERIFY(level);
        QCOMPARE(level->property("value").toInt(), 1000);
        QVERIFY(QMetaObject::invokeMethod(level, "committed", Q_ARG(int, 500)));
        QCOMPARE(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).level, 500);

        // The sky of the hour: written, no speed to choose, the drawing takes its colours (the top row and the strip are not the same colour).
        auto *sky = root->findChild<QQuickItem *>("appearanceSky");
        QVERIFY(sky);
        QVERIFY(QMetaObject::invokeMethod(sky, "clicked"));
        QVERIFY(sky->property("selected").toBool());
        QVERIFY(!speeds->property("visible").toBool());
        QCOMPARE(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).base, galleon::keyboard::BaseType::Sky);
        const QVariantMap skyColours = root->property("lampColors").toMap();
        QVERIFY(skyColours.size() >= 94 + 7); // every lamp of the keys and the seven sections of the strip
        QVERIFY(skyColours.value(QStringLiteral("0")) != skyColours.value(QStringLiteral("1001"))); // the top row and the strip differ

        // Back to one colour: the base changes, the speed is no longer offered.
        QVERIFY(QMetaObject::invokeMethod(uniform, "clicked"));
        QVERIFY(uniform->property("selected").toBool());
        QVERIFY(!speeds->property("visible").toBool());
        QCOMPARE(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).base, galleon::keyboard::BaseType::Uniform);
    }

    void theSkyCanFollowTheSunWithAPlaceFromTheWeatherWidgetOrTypedInItsOwnSettings()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const QString appearanceFile = dir.filePath("lighting-appearance.json");
        const bosun::AppearanceStore appearance(appearanceFile, dir.filePath("widgets.json"));
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        const QVariantList tabs = root->property("tabs").toList();
        for (int i = 0; i < tabs.size(); ++i) {
            if (tabs.at(i).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("keyboard"))
                root->setProperty("currentTab", i);
        }
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        auto *follow = root->findChild<QQuickItem *>("sunFollow");
        QVERIFY(follow);
        auto *place = root->findChild<QQuickItem *>("sunPlace");
        QVERIFY(place);

        // One colour: nothing about the sun is offered.
        QVERIFY(!follow->property("visible").toBool());
        QVERIFY(!place->property("visible").toBool());
        // The sky: the choice is offered, off, and no place is asked yet.
        auto *sky = root->findChild<QQuickItem *>("appearanceSky");
        QVERIFY(sky);
        QVERIFY(QMetaObject::invokeMethod(sky, "clicked"));
        QVERIFY(follow->property("visible").toBool());
        QVERIFY(!follow->property("selected").toBool());
        QVERIFY(!place->property("visible").toBool());
        QVERIFY(!appearance.followSun());

        // The shimmer and the stars: offered with the sky, on at first, switched off by a click.
        auto *animatedPill = root->findChild<QQuickItem *>("skyAnimated");
        QVERIFY(animatedPill);
        QVERIFY(animatedPill->property("visible").toBool());
        QVERIFY(animatedPill->property("selected").toBool());
        QVERIFY(QMetaObject::invokeMethod(animatedPill, "clicked"));
        QVERIFY(!animatedPill->property("selected").toBool());
        QVERIFY(!galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).skyAnimated);
        QVERIFY(QMetaObject::invokeMethod(animatedPill, "clicked"));
        QVERIFY(animatedPill->property("selected").toBool());

        // Followed: the place fields appear, and with no place anywhere the note says that the fixed hours are used.
        QVERIFY(QMetaObject::invokeMethod(follow, "clicked"));
        QVERIFY(follow->property("selected").toBool());
        QVERIFY(place->property("visible").toBool());
        QVERIFY(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).followSun);
        auto *note = root->findChild<QQuickItem *>("sunSourceNote");
        QVERIFY(note);
        QVERIFY(note->property("text").toString().contains(QStringLiteral("fixed hours")));

        // A place typed here is saved and used.
        auto *latitude = root->findChild<QQuickItem *>("skyLatitude");
        auto *longitude = root->findChild<QQuickItem *>("skyLongitude");
        QVERIFY(latitude);
        QVERIFY(longitude);
        QVERIFY(latitude->property("input").value<QObject *>()->setProperty("text", QStringLiteral("48.8566")));
        QVERIFY(longitude->property("input").value<QObject *>()->setProperty("text", QStringLiteral("2.3522")));
        auto *use = root->findChild<QQuickItem *>("skyPlaceSet");
        QVERIFY(use);
        QVERIFY(QMetaObject::invokeMethod(use, "clicked"));
        QCOMPARE(galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).skyPlace.value_or(galleon::keyboard::GeoPlace{}),
                 (galleon::keyboard::GeoPlace{48.8566, 2.3522}));
        QVERIFY(note->property("text").toString().contains(QStringLiteral("typed below")));

        // The place of the weather widget comes first: once it exists, the note says so.
        QFile widgets(dir.filePath("widgets.json"));
        QVERIFY(widgets.open(QIODevice::WriteOnly));
        widgets.write(R"({"location":{"latitude":-33.8688,"longitude":151.2093}})");
        widgets.close();
        QVERIFY(QMetaObject::invokeMethod(root, "refreshPreview"));
        QVERIFY(note->property("text").toString().contains(QStringLiteral("weather widget")));

        // Forgotten, and the sun no longer followed: the place leaves the file.
        auto *forget = root->findChild<QQuickItem *>("skyPlaceForget");
        QVERIFY(forget);
        QVERIFY(QMetaObject::invokeMethod(forget, "clicked"));
        QVERIFY(!galleond::readAppearance(appearanceFile).value_or(galleon::keyboard::Appearance{}).skyPlace.has_value());
        QVERIFY(QMetaObject::invokeMethod(follow, "clicked"));
        QVERIFY(!place->property("visible").toBool());
    }

    void theLiveLightingHalfSaysWhatTheKeyboardBrightnessIsAndThatItIsNotChangedThere()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        const auto say = [root](int value) {
            QVariant text;
            [&] { QVERIFY(QMetaObject::invokeMethod(root, "liveBrightnessText", Q_RETURN_ARG(QVariant, text), Q_ARG(QVariant, value))); }();
            return text.toString();
        };

        // The value in the keyboard's unit is shown as a percentage, with the rule that it is not changed while the lighting is on.
        const QString twenty = say(200);
        QVERIFY(twenty.contains(QStringLiteral("20 %")));
        QVERIFY(twenty.contains(QStringLiteral("stays as it is")));
        QVERIFY(say(1000).contains(QStringLiteral("100 %")));
        QVERIFY(say(0).contains(QStringLiteral("0 %"))); // a keyboard at 0 is a value, not an unknown one
        const QString unknown = say(-1);
        QVERIFY(unknown.contains(QStringLiteral("not known yet")));
        QVERIFY(!unknown.contains(QStringLiteral("%1")));

        // The note is in the live lighting half, and only there.
        const QVariantList tabs = root->property("tabs").toList();
        for (int i = 0; i < tabs.size(); ++i) {
            if (tabs.at(i).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("keyboard"))
                root->setProperty("currentTab", i);
        }
        auto *note = root->findChild<QQuickItem *>("liveBrightnessNote");
        QVERIFY(note);
        QVERIFY(!note->property("visible").toBool());
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        QVERIFY(note->property("visible").toBool());
    }

    void theLevelOfTheColoursHasItsOwnCurveSeparateFromTheKeyboardBrightnessCurve()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const bosun::BosunBackend backend(file);
        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        const bosun::AppearanceStore appearance{QString()};
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)}, {QStringLiteral("appearance"), QVariant::fromValue(&appearance)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *root = engine.rootObjects().constFirst();
        const QVariantList tabs = root->property("tabs").toList();
        for (int i = 0; i < tabs.size(); ++i) {
            if (tabs.at(i).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("keyboard"))
                root->setProperty("currentTab", i);
        }
        auto *levelEditor = root->findChild<QQuickItem *>("levelCurveEditor");
        QVERIFY(levelEditor);
        auto *brightnessEditor = root->findChild<QQuickItem *>("brightnessCurveEditor");
        QVERIFY(brightnessEditor);

        // Each half of the tab shows its own curve and only that one.
        QVERIFY(brightnessEditor->property("visible").toBool());
        QVERIFY(!levelEditor->property("visible").toBool());
        root->setProperty("keyboardView", QStringLiteral("lighting"));
        QVERIFY(levelEditor->property("visible").toBool());
        QVERIFY(!brightnessEditor->property("visible").toBool());

        // The level curve is its own file next to the pages file; choosing the curve and a point writes it, and the brightness curve is untouched.
        auto *level = qobject_cast<bosun::BrightnessCurveModel *>(qvariant_cast<QObject *>(backend.property("levelCurve")));
        auto *brightness = qobject_cast<bosun::BrightnessCurveModel *>(qvariant_cast<QObject *>(backend.property("brightnessCurve")));
        QVERIFY(level);
        QVERIFY(brightness);
        QVERIFY(level->setMode(QStringLiteral("curve")).isEmpty());
        QVERIFY(level->setHour(10, 300).isEmpty());
        QVERIFY(QFile::exists(dir.filePath("lighting-level-curve.json")));
        QVERIFY(!QFile::exists(dir.filePath("brightness-curve.json")));
        QCOMPARE(brightness->mode(), QStringLiteral("slider"));
        QCOMPARE(level->mode(), QStringLiteral("curve"));
    }

    // ---- the profile menu at the top of the window ----

    void theProfileMenuIsOnlyThereWhenProfilesAre()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file); // a preview: no profiles
        const ProfileWindow w(backend, dir.path());
        QVERIFY(w.window);
        QVERIFY(w.menu);
        QCOMPARE(w.menu->property("visible").toBool(), false);
        backend.useProfiles();
        QTRY_COMPARE(w.menu->property("visible").toBool(), true);
    }

    void theKeyEditorOffersProfilesOnlyWhenTheyAreInUseAndSavesTheChoice()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file); // a preview: no profiles
        const ProfileWindow w(backend, dir.path());
        QVERIFY(w.window);
        QVERIFY(w.window->setProperty("selectedKey", 0));
        auto *editor = w.window->findChild<QObject *>("keyEditor");
        auto *kind = w.window->findChild<QQuickItem *>("kindProfile");
        QVERIFY(editor);
        QVERIFY(kind);
        QVERIFY(!kind->isVisible());
        backend.useProfiles();
        QTRY_VERIFY(kind->isVisible());

        // Choosing the kind alone is not enough: a profile, or a step, has to be chosen.
        QVERIFY(QMetaObject::invokeMethod(editor, "kindPicked", Q_ARG(QVariant, QStringLiteral("profile"))));
        QCOMPARE(editor->property("complete").toBool(), false);
        QVERIFY(QMetaObject::invokeMethod(editor, "profilePicked", Q_ARG(QVariant, QString()), Q_ARG(QVariant, -1)));
        QCOMPARE(editor->property("complete").toBool(), true);

        // What is written is read back by the editor as it was chosen.
        const QVariantMap spec = editor->property("spec").toMap();
        QVERIFY2(backend.setKey(window_page(w), 0, spec).isEmpty(), "the key is saved");
        const QVariantMap saved = backend.keys(window_page(w)).at(0).toMap();
        QCOMPARE(saved.value("type").toString(), QStringLiteral("profile"));
        QCOMPARE(saved.value("profileStep").toInt(), -1);
        QCOMPARE(saved.value("profile").toString(), QString());
    }

    void theProfileMenuCreatesSwitchesRenamesAndDeletes()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file);
        backend.useProfiles();
        ProfileWindow w(backend, dir.path());
        QVERIFY(w.menu);
        QCOMPARE(w.menu->property("active").toString(), QStringLiteral("default"));

        // A new profile is a copy of the one in use, and is shown at once.
        w.call("ask", "create");
        QCOMPARE(w.menu->property("dialog").toString(), QStringLiteral("create"));
        w.call("confirm", " gaming ");
        QCOMPARE(w.menu->property("dialog").toString(), QString()); // answered: the question is closed
        QCOMPARE(backend.profiles(), (QStringList{"default", "gaming"}));
        QCOMPARE(backend.activeProfile(), QStringLiteral("gaming"));
        QVERIFY(window_message(w).contains("gaming"));
        QCOMPARE(fileBytes(dir.filePath("profiles/gaming.json")), fileBytes(file)); // a copy of the base profile

        // A name that is taken or not valid is refused, with the reason, and the question stays.
        w.call("ask", "create");
        w.call("confirm", "gaming");
        QCOMPARE(w.menu->property("dialog").toString(), QStringLiteral("create"));
        QVERIFY(w.menu->property("reason").toString().contains("already exists"));
        w.call("confirm", "Not Valid");
        QVERIFY(!w.menu->property("reason").toString().isEmpty());
        QCOMPARE(backend.profiles(), (QStringList{"default", "gaming"}));
        QVERIFY(QMetaObject::invokeMethod(w.menu, "cancel"));
        QCOMPARE(w.menu->property("dialog").toString(), QString());

        // Choosing a profile of the list.
        w.call("choose", "default");
        QCOMPARE(backend.activeProfile(), QStringLiteral("default"));
        w.call("choose", "gaming");
        QCOMPARE(backend.activeProfile(), QStringLiteral("gaming"));

        // The profile in use is renamed: the window goes back to the base profile for the time of it, then shows the new name.
        w.call("ask", "rename");
        w.call("confirm", "play");
        QCOMPARE(backend.profiles(), (QStringList{"default", "play"}));
        QCOMPARE(backend.activeProfile(), QStringLiteral("play"));
        QVERIFY(QFileInfo::exists(dir.filePath("profiles/play.json")));
        QVERIFY(!QFileInfo::exists(dir.filePath("profiles/gaming.json")));

        // And deleted: moved to the deleted ones, and the base profile is shown.
        w.call("ask", "delete");
        w.call("confirm", "");
        QCOMPARE(backend.profiles(), QStringList{"default"});
        QCOMPARE(backend.activeProfile(), QStringLiteral("default"));
        QCOMPARE(QDir(dir.filePath("profiles/.deleted")).entryList({"play-*.json"}, QDir::Files).size(), 1);
        QVERIFY(window_message(w).contains("play"));
    }

    void theBaseProfileCannotBeRenamedOrDeletedFromTheMenu()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file);
        backend.useProfiles();
        ProfileWindow w(backend, dir.path());
        QVERIFY(w.menu);
        const QByteArray before = fileBytes(file);
        for (const char *kind : {"rename", "delete"}) {
            w.call("ask", kind);
            w.call("confirm", "other");
            // Nothing happens, and nothing is said either: the rows are not offered for the base profile, so no refusal of the backend should be reached.
            QVERIFY(w.menu->property("reason").toString().isEmpty());
            QCOMPARE(backend.activeProfile(), QStringLiteral("default"));
            QCOMPARE(backend.profiles(), QStringList{"default"});
            QCOMPARE(fileBytes(file), before);
            QVERIFY(QMetaObject::invokeMethod(w.menu, "cancel"));
        }
        // The rows are shown as not available too.
        QVERIFY(w.menu->property("onDefault").toBool());
    }

    void theWindowHasATabPerThemeAndTheFixedOnes()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file);
        bosun::LanguageSettings languages({});
        languages.setPreference("en");
        QQmlApplicationEngine engine;
        connect(&languages, &bosun::LanguageSettings::changed, &engine, &QQmlApplicationEngine::retranslate);
        connect(&languages, &bosun::LanguageSettings::changed, &backend, [&backend] { Q_EMIT backend.changed(); });
        engine.addImageProvider(QStringLiteral("tiles"), new bosun::TileProvider(&backend));
        const bosun::DaemonStatus daemon("/nonexistent/systemctl");
        const bosun::WallpaperLibrary library({.roots = {}, .userRoot = dir.filePath("own"), .settingsFile = dir.filePath("galleond.conf")});
        engine.addImageProvider(QStringLiteral("wallpapers"), new bosun::WallpaperThumbnails(&library));
        engine.addImageProvider(QStringLiteral("wallpaperpreview"), new bosun::WallpaperPreview(&library));
        engine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}, {QStringLiteral("daemon"), QVariant::fromValue(&daemon)},
                                     {QStringLiteral("library"), QVariant::fromValue(&library)},
                                     {QStringLiteral("languages"), QVariant::fromValue(&languages)}});
        engine.load(QUrl(QStringLiteral("qrc:/bosun/qml/Bosun.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        QObject *window = engine.rootObjects().constFirst();
        // The window must be able to call what it is given (the daemon's start, the backend's edits).
        QVERIFY(qvariant_cast<QObject *>(window->property("daemon")) != nullptr);
        QVERIFY(qvariant_cast<QObject *>(window->property("backend")) != nullptr);
        QCOMPARE(window->property("tabs").toList().size(), 2 + 7); // themes, new tab, keyboard, wallpapers, widgets, gaming, screensavers, dials
        auto *firmware = window->findChild<QObject *>("firmwareVersion");
        auto *firmwareWarning = window->findChild<QObject *>("firmwareWarning");
        QVERIFY(firmware);
        QVERIFY(firmwareWarning);
        QVERIFY(window->findChild<QObject *>("firmwareStatusBar"));
        auto *home = qobject_cast<galleond::HomeWidgets *>(qvariant_cast<QObject *>(backend.property("homeWidgets")));
        QVERIFY(home);
        home->setFirmwareVersion("3.06.005");
        QTRY_VERIFY(firmware->property("text").toString().contains("3.06.005"));
        QCOMPARE(firmwareWarning->property("visible").toBool(), false); // keyboard tab is not selected
        home->setFirmwareVersion("3.06.006");
        QTRY_VERIFY(firmware->property("text").toString().contains("3.06.006"));
        QCOMPARE(window->property("keys").toList().size(), 12);
        QVERIFY(window->property("selected").toMap().isEmpty()); // nothing chosen yet
        window->setProperty("selectedKey", 0);
        QCOMPARE(window->property("selected").toMap().value("label").toString(), QStringLiteral("Play"));
        // Unrelated backend notifications must not discard an unfinished shortcut.
        auto *editor = window->findChild<QObject *>("keyEditor");
        QVERIFY(editor);
        QVERIFY(QMetaObject::invokeMethod(editor, "change", Q_ARG(QVariant, QVariant("label")),
                                        Q_ARG(QVariant, QVariant("Unfinished shortcut"))));
        backend.reload();
        QVERIFY(QMetaObject::invokeMethod(&backend, "changed"));
        QCoreApplication::processEvents();
        QCOMPARE(editor->property("spec").toMap().value("label").toString(), QStringLiteral("Unfinished shortcut"));
        QCOMPARE(window->property("selectedKey").toInt(), 0);
        auto *languageMenu = window->findChild<QObject *>("languageMenu");
        QVERIFY(languageMenu);
        languageMenu->setProperty("expanded", true);
        QVERIFY(QMetaObject::invokeMethod(languageMenu, "choose", Q_ARG(QVariant, QStringLiteral("fr"))));
        QCOMPARE(languageMenu->property("expanded").toBool(), false);
        QCOMPARE(window->property("tabs").toList().at(3).toMap().value("title").toString(), QStringLiteral("Clavier"));
        QCOMPARE(window->property("tabs").toList().first().toMap().value("title").toString(), QStringLiteral("Control"));
        // The tab of the settings of the game mode is "Mode Jeu" in French: "Jeu" alone was taken for the "Jeu Vidéo" theme tab.
        QCOMPARE(window->property("tabs").toList().at(6).toMap().value("title").toString(), QStringLiteral("Mode Jeu"));
        QCOMPARE(editor->property("spec").toMap().value("label").toString(), QStringLiteral("Unfinished shortcut"));
        QCOMPARE(backend.mediaCommands().first().toMap().value("label").toString(), QStringLiteral("Lecture / pause"));
        languages.setPreference("en");
        window->setProperty("selectedKey", 1);
        QVERIFY(editor->property("spec").toMap().value("label").toString() != QStringLiteral("Unfinished shortcut"));
        // Another tab forgets the selection; a fixed tab has no keys.
        window->setProperty("currentTab", 1);
        QCOMPARE(window->property("selectedKey").toInt(), -1);
        QCOMPARE(window->property("keys").toList().size(), 12);
        window->setProperty("currentTab", 5);
        QVERIFY(window->property("keys").toList().isEmpty());
        const auto tabs = window->property("tabs").toList();
        for (int i = 0; i < tabs.size(); ++i) {
            const auto kind = tabs[i].toMap().value("kind").toString();
            if (kind != "widgets" && kind != "gaming") continue;
            window->setProperty("currentTab", i);
            auto *widgets = window->findChild<QQuickItem *>(kind == "gaming" ? "gamingPage" : "widgetsPage");
            QVERIFY(widgets);
            QVERIFY(widgets->isVisible());
            if (kind == "gaming") {
                const auto *mode = window->findChild<QQuickItem *>("gameModePage");
                QVERIFY(mode && widgets->isAncestorOf(mode));
                const auto *show = window->findChild<QQuickItem *>("showGamingOnPad");
                QVERIFY(show && !show->isVisible());
                const auto *pad = window->findChild<QQuickItem *>("gamingPadButtons");
                QVERIFY(pad && !pad->isVisible());
                const auto *launch = window->findChild<QQuickItem *>("steamFpsLaunchCommand");
                QVERIFY(launch);
                QVERIFY(launch->property("text").toString().contains("mangohud %command%"));
                const auto *pol = window->findChild<QQuickItem *>("polFpsLaunchCommand");
                QVERIFY(pol && pol->property("text").toString().contains("export BEFORE_WINE="));
                QVERIFY(!pol->property("text").toString().contains("%command%"));
                const auto *flatpak = window->findChild<QQuickItem *>("flatpakFpsAccess");
                QVERIFY(flatpak && !flatpak->isVisible());
                auto *manualHelp = window->findChild<QQuickItem *>("manualLauncherHelp");
                auto *toggleHelp = window->findChild<QQuickItem *>("toggleManualLauncherHelp");
                QVERIFY(manualHelp && toggleHelp);
                QVERIFY(!manualHelp->isVisible());
                QVERIFY(toggleHelp->property("text").toString().startsWith("▶"));
                QVERIFY(QMetaObject::invokeMethod(toggleHelp, "clicked"));
                QVERIFY(manualHelp->isVisible());
                QVERIFY(flatpak->isVisible());
                QVERIFY(toggleHelp->property("text").toString().startsWith("▼"));
                QVERIFY(QMetaObject::invokeMethod(toggleHelp, "clicked"));
                QVERIFY(!manualHelp->isVisible());
                const auto *refresh = window->findChild<QQuickItem *>("configureMangoHudButton");
                QVERIFY(refresh);
            }
            QTest::qWait(100);
            const auto screenshot = qobject_cast<QQuickWindow *>(window)->grabWindow();
            QVERIFY(!screenshot.isNull());
            auto *other = window->findChild<QQuickItem *>(kind == "gaming" ? "widgetsPage" : "gamingPage");
            QVERIFY(other);
            QVERIFY(!other->isVisible());
            const auto output = qEnvironmentVariable(kind == "gaming" ? "GALLEON_GAMING_SCREENSHOT" : "GALLEON_WIDGETS_SCREENSHOT");
            if (!output.isEmpty()) QVERIFY(screenshot.save(output));
            const auto helpOutput = qEnvironmentVariable("GALLEON_GAMING_HELP_SCREENSHOT");
            if (kind == "gaming" && !helpOutput.isEmpty()) {
                auto *help = window->findChild<QQuickItem *>("linuxLauncherHelp");
                auto *contentItem = qvariant_cast<QQuickItem *>(widgets->property("contentItem"));
                QVERIFY(help && contentItem);
                widgets->setProperty("contentY", help->mapToItem(contentItem, QPointF()).y());
                QTest::qWait(100);
                QVERIFY(qobject_cast<QQuickWindow *>(window)->grabWindow().save(helpOutput));
                widgets->setProperty("contentY", 0);
            }

        }
        // A window that is not shown has no picture, but a shown one grabs: the pictures load.
        window->setProperty("currentTab", 0);
        auto *quick = qobject_cast<QQuickWindow *>(window);
        QVERIFY(quick);
        QVERIFY(!quick->grabWindow().isNull());
    }

    // ---- sharing themes (.gctheme) ----

    void aThemeExportedFromOneWindowCanBeInstalledInAnother()
    {
        const QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.filePath("source")));
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString source = dir.filePath("source/pages.json");
        QVERIFY(writeFile(source, R"({"version": 1, "home": "mine",
            "themes": [{"name": "Mine", "page": "mine", "color": "#336699"}],
            "pages": {"mine": {"keys": [{"key": 0, "label": "Next", "action": {"type": "media", "command": "next"}}]}}})"));
        bosun::BosunBackend from(source, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        const QVariantMap exported = from.exportTheme(0, dir.filePath("mine"), {{"author", "A. Person"}, {"license", "CC-BY-SA-4.0"}});
        QVERIFY2(exported.value("ok").toBool(), qPrintable(exported.value("errors").toStringList().join(';')));
        QCOMPARE(exported.value("file").toString(), dir.filePath("mine.gctheme")); // the extension is added

        const QString target = dir.filePath("target/pages.json");
        QVERIFY(writeFile(target, twoThemes()));
        bosun::BosunBackend into(target, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs"),
                                          .wallpaperRoot = dir.filePath("wallpapers")});
        const QSignalSpy installed(&into, &bosun::BosunBackend::themeInstalled);
        const QVariantMap result = into.importTheme(QUrl::fromLocalFile(exported.value("file").toString()).toString(), false);
        QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("errors").toStringList().join(';')));
        QCOMPARE(result.value("themeIndex").toInt(), 2);
        QCOMPARE(into.themes().size(), 3);
        QCOMPARE(installed.size(), 1);
        QCOMPARE(installed.constFirst().at(0).toInt(), 2);
        QCOMPARE(installed.constFirst().at(1).toString(), QStringLiteral("mine"));
    }

    void aFileThatIsNotAThemeLeavesTheWindowAsItWas()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        const QString bad = dir.filePath("bad.gctheme");
        QVERIFY(writeFile(bad, "this is not a theme"));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        const QSignalSpy installed(&backend, &bosun::BosunBackend::themeInstalled);
        const QVariantMap result = backend.importTheme(bad, false);
        QVERIFY(!result.value("ok").toBool());
        QVERIFY(!result.value("errors").toStringList().isEmpty());
        QCOMPARE(backend.themes().size(), 2);
        QCOMPARE(installed.size(), 0);
    }

    void aThemeWithoutALicenseIsNotExported()
    {
        const QTemporaryDir dir;
        const QString file = dir.filePath("pages.json");
        QVERIFY(writeFile(file, twoThemes()));
        bosun::BosunBackend backend(file, {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = dir.filePath("thumbs")});
        const QVariantMap result = backend.exportTheme(1, dir.filePath("music"), {{"author", "A. Person"}});
        QVERIFY(!result.value("ok").toBool());
        QVERIFY(!QFile::exists(dir.filePath("music.gctheme")));
    }
};

} // namespace

int main(int argc, char *argv[])
{
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    const QGuiApplication app(argc, argv);
    TestBosun test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_bosun.moc"
