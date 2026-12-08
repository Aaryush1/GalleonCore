// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <InitialPages.h>

#include "AppsBackend.h"
#include "DesktopEntries.h"
#include "PlatformBackends.h"
#include "PagesConfig.h"
#include "PagesController.h"
#include "KeyInjector.h"
#include "PageOrder.h"
#include "PagesEditor.h"
#include "MatrixRainController.h"
#include "ScreensaverController.h"
#include "LedPositions.h"
#include "ScreensaverFollowAccess.h"
#include "ScreensaverFollower.h"
#include "ScreensaverSplitter.h"
#include "VideoThumbnails.h"
#include "AppearanceFile.h"
#include "BrightnessScheduler.h"
#include "InputActivity.h"
#include "LightingLevelScheduler.h"
#include "LightingSkyDay.h"
#include "WeatherPlace.h"
#include "KeyboardController.h"
#include "LightingAppearanceApplier.h"
#include "KeysFxApplier.h"
#include "RingSettings.h"
#include "RingSettingsApplier.h"
#include "KeyGlowAccess.h"
#include "KeyGlowDriver.h"
#include "KeySignalsAccess.h"
#include "KeySignalsLocal.h"
#include "SessionEnding.h"
#include "GameKeysLighting.h"
#include "KeySignalsService.h"
#include "LightingController.h"
#include "LightingGlowTarget.h"
#include "LightingRestore.h"
#include "NightController.h"
#include "NightMode.h"
#include "Profiles.h"
#include "LightingState.h"
#include "LightingStatePublisher.h"
#include "ProcessWatchdog.h"
#include "TransportTrace.h"
#ifdef Q_OS_WIN
#include "WindowsPowerEvents.h"
#include "WindowsRawKeyPressSource.h"
#else
#include "HidrawKeyPressSource.h"
#include "KeySignalsBus.h"
#include "LogindPowerEvents.h"
#include "QuitOnSignals.h"
#include <csignal>
#endif
#include "KeyboardState.h"
#include "KeyboardStatePublisher.h"
#include "Wiring.h"
#include "ScreenController.h"
#include "ScreenRenderer.h"
#include "TileRenderer.h"
#include "WallpaperCatalog.h"

#include <galleon/Protocol.h>
#include <galleon/keyboard/GameKeys.h>
#include <galleon/keyboard/KeySignals.h>
#include <galleon/StreamDeck.h>

#include <QCommandLineParser>
#include <QJsonObject>
#include "GameInstallations.h"
#include <QJsonDocument>
#include <cstdio>
#ifdef Q_OS_WIN
#include "LocalControl.h"
#include <QLockFile>
#else
#include <QDBusConnection>
#endif
#include <QDateTime>
#include <QDebug>
#include <QImage>
#include <QPainter>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QBuffer>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QTimer>
#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QFont>
#include <QProcess>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <QTextStream>
#include <QTime>
#endif

#include <memory>

namespace {

// A key picture for the hardware test: the key number on a colour that depends
// on it; `lit` is the white version shown while the key is held down.
// A picture that changes with `frame` and has some detail, so that its JPEG is
// about the size of a video frame's.
QImage throughputImage(const QSize &size, int frame)
{
    QImage image(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            const int noise = static_cast<int>(QRandomGenerator::global()->bounded(24U));
            image.setPixel(x, y, qRgb((x + frame * 7) % 256, (y * 2 + frame * 3) % 256, ((x ^ y) + frame * 5 + noise) % 256));
        }
    }
    return image;
}

// Sends bursts of pictures and times them, for data/devices/*.json. Prints
// frames per second; the JPEG encoding is part of the time, as it is in use.
// Stop galleond first: two writers would disturb the figures.
int measureThroughput(galleon::StreamDeck &deck)
{
    constexpr int ScreenFrames = 40;
    constexpr int KeyRounds = 10;
    constexpr int BothRounds = 10;
    const QSize screen(galleon::protocol::ScreenWidth, galleon::protocol::ScreenHeight);
    const QSize key(galleon::protocol::KeyImageSize, galleon::protocol::KeyImageSize);

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < ScreenFrames; ++i) {
        if (!deck.setScreenImage(throughputImage(screen, i)))
            return 1;
    }
    const qint64 screenMs = timer.elapsed();

    timer.restart();
    for (int i = 0; i < KeyRounds; ++i) {
        for (int k = 0; k < galleon::protocol::KeyCount; ++k) {
            if (!deck.setKeyImage(k, throughputImage(key, (i * 12) + k)))
                return 1;
        }
    }
    const qint64 keysMs = timer.elapsed();

    timer.restart();
    for (int i = 0; i < BothRounds; ++i) {
        if (!deck.setScreenImage(throughputImage(screen, i)))
            return 1;
        for (int k = 0; k < galleon::protocol::KeyCount; ++k) {
            if (!deck.setKeyImage(k, throughputImage(key, (i * 12) + k)))
                return 1;
        }
    }
    const qint64 bothMs = timer.elapsed();

    // The encoding alone, to tell the module's limit from this machine's.
    timer.restart();
    for (int i = 0; i < ScreenFrames; ++i) {
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        throughputImage(screen, i).save(&buffer, "JPEG", 90);
    }
    const qint64 encodeMs = timer.elapsed();

    const auto fps = [](int frames, qint64 ms) { return ms > 0 ? 1000.0 * frames / static_cast<double>(ms) : 0.0; };
    qInfo().noquote() << QStringLiteral("screen only      : %1 frames in %2 ms = %3 fps")
                             .arg(ScreenFrames).arg(screenMs).arg(fps(ScreenFrames, screenMs), 0, 'f', 1);
    qInfo().noquote() << QStringLiteral("12 keys          : %1 rounds in %2 ms = %3 rounds/s")
                             .arg(KeyRounds).arg(keysMs).arg(fps(KeyRounds, keysMs), 0, 'f', 1);
    qInfo().noquote() << QStringLiteral("screen + 12 keys : %1 rounds in %2 ms = %3 rounds/s")
                             .arg(BothRounds).arg(bothMs).arg(fps(BothRounds, bothMs), 0, 'f', 1);
    qInfo().noquote() << QStringLiteral("JPEG encoding of the screen picture alone: %1 ms each")
                             .arg(static_cast<double>(encodeMs) / ScreenFrames, 0, 'f', 1);
    return 0;
}

// Lights ONE segment of a dial ring at a time, white, for two seconds each, to see where each of the four segments is around the ring (which is at the top, and
// the way they go): the report numbers them 0 to 3 but does not say where they are. Sends only ring colours (what the daemon sends all the time). Stop the
// galleond service first.
int walkRingSegments(galleon::StreamDeck &deck)
{
    const auto wait = [](int ms) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20); // keeps the keep-alive going
            QThread::msleep(5);
        }
    };
    qInfo() << "galleond: look at the rings: each segment lights white for 2 s, one at a time. Note, for each, where it is on the ring (top, right, bottom, left or between).";
    for (int dial = 0; dial < galleon::protocol::DialCount; ++dial) {
        for (int segment = 0; segment < galleon::protocol::DialRingLeds; ++segment) {
            deck.setDialRing(0, 0, 0, 0);
            deck.setDialRing(1, 0, 0, 0);
            deck.setDialRingSegment(dial, segment, 255, 255, 255);
            qInfo().noquote() << QStringLiteral("dial %1 (%2), segment %3 of 0 to 3 is lit now")
                                     .arg(dial)
                                     .arg(dial == 0 ? QStringLiteral("left") : QStringLiteral("right"))
                                     .arg(segment);
            wait(2000);
        }
    }
    deck.setDialRing(0, 0, 0, 0);
    deck.setDialRing(1, 0, 0, 0);
    qInfo() << "galleond: done: the rings are dark again";
    return 0;
}

// Flips the dial rings and the screen together, back and forth, to film: the gap between
// the two on the video is how late the screen shows what it was sent. Sends only pictures
// and ring colours (what the daemon sends all the time). Stop the galleond service first.
int measureDisplayLag(galleon::StreamDeck &deck)
{
    // Three ways of sending a picture, three times each, so that one video shows which one is
    // shown at once: A = once (what galleond does), B = the same picture sent twice in a row,
    // C = once, then a keep-alive report right after it.
    constexpr int Flips = 9;
    constexpr int HoldMs = 2500;
    const QSize screen(galleon::protocol::ScreenWidth, galleon::protocol::ScreenHeight);
    const auto frame = [&screen](const QColor &colour, const QString &text) {
        QImage image(screen, QImage::Format_RGB32);
        image.fill(colour);
        QPainter painter(&image);
        painter.setPen(Qt::white);
        QFont font = painter.font();
        font.setPixelSize(150);
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(image.rect(), Qt::AlignCenter, text);
        return image;
    };
    const auto wait = [](int ms) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20); // keeps the keep-alive going
            QThread::msleep(5);
        }
    };

    qInfo() << "galleond: film the module now: 3 s, then" << Flips << "flips of the rings and the screen, together";
    deck.setDialRing(0, 0, 0, 255);
    deck.setDialRing(1, 0, 0, 255);
    deck.setScreenImage(frame(QColor(0, 0, 200), QStringLiteral("0")));
    wait(3000);
    QElapsedTimer clock;
    clock.start();
    for (int i = 1; i <= Flips; ++i) {
        const bool red = i % 2 == 1;
        const int variant = (i - 1) / 3; // 0, 1, 2
        const QChar letter = QLatin1Char(static_cast<char>('A' + variant));
        // The rings first, then the screen: the calls are a few milliseconds apart.
        deck.setDialRing(0, red ? 255 : 0, 0, red ? 0 : 255);
        deck.setDialRing(1, red ? 255 : 0, 0, red ? 0 : 255);
        const qint64 ringsAt = clock.elapsed();
        const QImage picture = frame(red ? QColor(200, 0, 0) : QColor(0, 0, 200), QString(letter) + QString::number(i));
        deck.setScreenImage(picture);
        if (variant == 1)
            deck.setScreenImage(picture);
        if (variant == 2)
            deck.sendKeepAliveNow();
        const qint64 doneAt = clock.elapsed();
        qInfo().noquote() << QStringLiteral("flip %1 variant %2 (%3): rings at %4 ms, all sent at %5 ms")
                                 .arg(i).arg(letter).arg(red ? "red" : "blue").arg(ringsAt).arg(doneAt);
        wait(HoldMs);
    }
    return 0;
}

// Draws one picture of a screensaver video cut for the screen and the 12 keys, laid out like the
// module (screen on top, keys below), into a PNG. Does not touch the hardware.
bool renderSaverTo(const QString &pagesFile, const QString &pngFile, int videoNumber, double atSeconds)
{
    QFile file(pagesFile);
    if (!file.open(QIODevice::ReadOnly)) {
        qCritical() << "galleond: cannot read" << pagesFile;
        return false;
    }
    const galleond::PagesParseResult parsed = galleond::parsePagesConfig(file.read(galleond::MaxPagesFileBytes + 1));
    if (!parsed.config || !parsed.config->screensaver.enabled()) {
        qCritical() << "galleond: the pages file is not valid or has no screensaver with its geometry";
        return false;
    }
    const galleond::ScreensaverConfig &saver = parsed.config->screensaver;
    if (videoNumber < 1 || videoNumber > saver.videos.size()) {
        qCritical() << "galleond: the screensaver has" << saver.videos.size() << "videos";
        return false;
    }
    QString path = saver.videos.at(videoNumber - 1);
    if (path.startsWith(QLatin1String("~/")))
        path = QDir::homePath() + path.mid(1);
    if (QDir::isRelativePath(path))
        path = QDir(QFileInfo(pagesFile).absolutePath()).absoluteFilePath(path);
    if (!QFileInfo(path).isFile() || !galleond::VideoThumbnails::isVideoFile(path)) {
        qCritical() << "galleond: not a video file:" << path;
        return false;
    }
    const galleond::ScreensaverSplitter splitter(saver);
    if (!splitter.isValid())
        return false;
    const QSize canvas = splitter.canvasSize();
    QProcess ffmpeg;
    ffmpeg.start(QStringLiteral("ffmpeg"),
                 {QStringLiteral("-nostdin"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-protocol_whitelist"),
                  QStringLiteral("file"), QStringLiteral("-ss"), QString::number(atSeconds), QStringLiteral("-i"), path,
                  QStringLiteral("-an"), QStringLiteral("-sn"), QStringLiteral("-dn"), QStringLiteral("-frames:v"), QStringLiteral("1"),
                  QStringLiteral("-vf"),
                  QStringLiteral("scale=%1:%2:force_original_aspect_ratio=increase,crop=%1:%2").arg(canvas.width()).arg(canvas.height()),
                  QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"), QStringLiteral("rgb24"), QStringLiteral("-")});
    if (!ffmpeg.waitForFinished(30000) || ffmpeg.exitCode() != 0) {
        qCritical() << "galleond: FFmpeg could not read the picture";
        return false;
    }
    const QByteArray raw = ffmpeg.readAllStandardOutput();
    const QImage frame = galleond::ScreensaverSplitter::imageFromRgb888(raw, canvas);
    if (frame.isNull()) {
        qCritical() << "galleond: FFmpeg gave an unexpected amount of data";
        return false;
    }
    const auto parts = splitter.split(frame);
    if (!parts.isValid())
        return false;

    constexpr int tile = galleon::protocol::KeyImageSize;
    constexpr int gap = 14;
    const int gridWidth = (3 * tile) + (2 * gap);
    QImage sheet(galleon::protocol::ScreenWidth, galleon::protocol::ScreenHeight + 24 + (4 * tile) + (3 * gap), QImage::Format_RGB32);
    sheet.fill(QColor(0x10, 0x10, 0x10));
    QPainter painter(&sheet);
    painter.drawImage(0, 0, parts.screen);
    const int left = (sheet.width() - gridWidth) / 2;
    for (int key = 0; key < galleon::protocol::KeyCount; ++key)
        painter.drawImage(left + ((key % 3) * (tile + gap)), galleon::protocol::ScreenHeight + 24 + ((key / 3) * (tile + gap)),
                          parts.keys.at(static_cast<std::size_t>(key)));
    painter.end();
    return sheet.save(pngFile);
}

// Lights the screen and the 12 keys in plain white, the dial rings in white too, and keeps them for
// a minute: the lit areas of a photo taken from above show the exact shapes and the gaps, to measure
// the module with a known object next to it (a bank card is 85.6 x 54 mm). Stop the service first.
int showCalibration(galleon::StreamDeck &deck)
{
    QImage white(galleon::protocol::ScreenWidth, galleon::protocol::ScreenHeight, QImage::Format_RGB32);
    white.fill(Qt::white);
    QImage keyWhite(galleon::protocol::KeyImageSize, galleon::protocol::KeyImageSize, QImage::Format_RGB32);
    keyWhite.fill(Qt::white);
    deck.setDialRing(0, 255, 255, 255);
    deck.setDialRing(1, 255, 255, 255);
    deck.setScreenImage(white);
    for (int key = 0; key < galleon::protocol::KeyCount; ++key)
        deck.setKeyImage(key, keyWhite);
    qInfo() << "galleond: calibration pattern shown for 90 s: take the photo from straight above, with a bank card laid flat next to the keys";
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 90000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20); // keeps the keep-alive going
        QThread::msleep(10);
    }
    return 0;
}

QImage keyTestImage(int index, bool lit)
{
    constexpr int size = galleon::protocol::KeyImageSize;
    QImage image(size, size, QImage::Format_RGB32);
    image.fill(lit ? QColor(Qt::white) : QColor::fromHsv(index * 30, 200, 120));
    QPainter painter(&image);
    painter.setPen(lit ? QColor(Qt::black) : QColor(Qt::white));
    QFont font = painter.font();
    font.setPixelSize(size / 2);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(image.rect(), Qt::AlignCenter, QString::number(index));
    return image;
}

void drawKeyTest(galleon::StreamDeck &deck)
{
    for (int key = 0; key < galleon::protocol::KeyCount; ++key) {
        if (!deck.setKeyImage(key, keyTestImage(key, false)))
            qWarning() << "galleond: could not draw key" << key;
    }
}

// First of `candidates` that exists as a directory/file, or an empty string.
QString firstExisting(const QStringList &candidates, bool wantFile)
{
    for (const QString &path : candidates) {
        const QFileInfo info(path);
        if (!path.isEmpty() && (wantFile ? info.isFile() : info.isDir()))
            return info.absoluteFilePath();
    }
    return {};
}

QString defaultPagesFile(const QString &fromCommandLine)
{
    if (!fromCommandLine.isEmpty())
        return QFileInfo(fromCommandLine).absoluteFilePath();
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/galleoncore/pages.json");
}

// The 12 keys of the first page in one PNG (3 columns, 4 rows, like the module),
// for checking the icons without the hardware.
bool renderKeysTo(const QString &pagesFile, const QString &pngFile, const QString &state, const QString &pageName)
{
    QByteArray json = galleond::initialPagesJson();
    QFile file(pagesFile);
    if (file.exists() && file.open(QIODevice::ReadOnly))
        json = file.read(galleond::MaxPagesFileBytes + 1);
    const galleond::PagesParseResult parsed = galleond::parsePagesConfig(json);
    if (!parsed.config) {
        for (const QString &line : parsed.errors)
            qCritical().noquote() << "galleond:" << line;
        return false;
    }
    const galleond::TileRenderer tiles(QFileInfo(pagesFile).absolutePath());
    constexpr int tile = galleon::protocol::KeyImageSize;
    constexpr int gap = 12;
    QImage sheet((3 * tile) + (2 * gap), (4 * tile) + (3 * gap), QImage::Format_RGB32);
    sheet.fill(QColor(0x10, 0x10, 0x10));
    QPainter painter(&sheet);
    const QString shown = pageName.isEmpty() ? parsed.config->home : pageName;
    // The page as the module shows it: in order of use, with the menu applications and the Steam games.
    const galleond::UsageStats usage(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                                     + QStringLiteral("/galleoncore/usage.json"));
    const galleond::Page &fromFile = parsed.config->pages.value(shown);
    galleond::ArrangeSources sources;
    sources.installedSteam = galleond::SteamLibrary::installedGames();
    sources.playedSteam = galleond::SteamLibrary::playedGames();
    if (fromFile.menuMax > 0) {
        sources.menu = galleond::DesktopEntries::listCategory(fromFile.menuCategory);
        for (const galleond::DesktopApp &app : galleond::DesktopEntries::list()) {
            if (app.steamAppId > 0)
                sources.steamOfApp.insert(app.id, app.steamAppId);
        }
    }
    const galleond::ArrangedPage arranged = galleond::arrangePage(fromFile, usage, sources);
    const galleond::Page &page = arranged.page;
    // The theme of that page tints the keys, as on the module.
    qint64 tint = -1;
    for (const galleond::Theme &theme : parsed.config->themes) {
        if (theme.page == shown) {
            tint = theme.rgb;
            break;
        }
    }
    for (int key = 0; key < galleon::protocol::KeyCount; ++key) {
        const auto &configured = page.keys.at(static_cast<std::size_t>(key));
        QImage image = galleond::TileRenderer::blank(tint);
        if (configured) {
            QString iconFile;
            const galleond::KeyConfig effective = galleond::TileRenderer::effectiveKey(
                *configured, configured->action.type == galleond::ActionType::App
                                 ? galleond::DesktopEntries::lookup(configured->action.desktop) : galleond::DesktopApp{},
                iconFile);
            if (configured->action.type == galleond::ActionType::Steam && configured->icon.name.isEmpty())
                iconFile = galleond::SteamLibrary::coverImage(configured->action.appid);
            image = tiles.render(effective, state, false, iconFile, tint, key == arranged.highlightKey);
        }
        painter.drawImage((key % 3) * (tile + gap), (key / 3) * (tile + gap), image);
    }
    painter.end();
    return sheet.save(pngFile);
}

QStringList defaultWallpaperRoots(const QString &fromCommandLine)
{
#ifdef GALLEON_SOURCE_WALLPAPERS
    return galleond::WallpaperCatalog::defaultRoots(fromCommandLine, QStringLiteral(GALLEON_SOURCE_WALLPAPERS)); // and the source tree, when running from the build
#else
    return galleond::WallpaperCatalog::defaultRoots(fromCommandLine);
#endif
}

QString defaultWidgetFile(const QString &fromCommandLine)
{
    const QString name = QStringLiteral("/WallpaperClock.qml");
    QStringList candidates{fromCommandLine.isEmpty() ? QString() : fromCommandLine + name};
    if (!qEnvironmentVariable("GALLEONCORE_WIDGETS").isEmpty())
        candidates << qEnvironmentVariable("GALLEONCORE_WIDGETS") + name;
    for (const QString &base : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
        candidates << base + QStringLiteral("/galleoncore/widgets") + name;
#ifdef Q_OS_WIN
    candidates << QCoreApplication::applicationDirPath() + QStringLiteral("/../share/galleoncore/widgets") + name;
#endif
#ifdef GALLEON_SOURCE_WIDGETS
    candidates << QStringLiteral(GALLEON_SOURCE_WIDGETS) + name;
#endif
    return firstExisting(candidates, true);
}

} // namespace

int main(int argc, char *argv[])
{
    const QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("galleond"));
    QGuiApplication::setApplicationVersion(QStringLiteral(PROJECT_VERSION_STRING));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("GalleonCore daemon for the Corsair Galleon 100 SD"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption previewOption(QStringLiteral("preview"),
                                           QStringLiteral("Open the window to pick the screen wallpaper."));
    const QCommandLineOption wallpapersOption(QStringLiteral("wallpapers"),
                                              QStringLiteral("Folder of wallpapers, one sub-folder per style."),
                                              QStringLiteral("dir"));
    const QCommandLineOption widgetsOption(QStringLiteral("widgets"),
                                           QStringLiteral("Folder holding WallpaperClock.qml."),
                                           QStringLiteral("dir"));
    const QCommandLineOption wallpaperOption(QStringLiteral("wallpaper"),
                                             QStringLiteral("Show this wallpaper now, e.g. manga-classic/manga-classic-01.jpg."),
                                             QStringLiteral("name"));
    const QCommandLineOption renderOption(QStringLiteral("render-to"),
                                          QStringLiteral("Draw the screen for --wallpaper into this PNG file and exit. Does not touch the hardware."),
                                          QStringLiteral("file"));
    const QCommandLineOption traceOption(QStringLiteral("trace-input"),
                                         QStringLiteral("Print the first bytes of every key and dial report the module sends."));
    const QCommandLineOption testKeysOption(QStringLiteral("test-keys"),
                                            QStringLiteral("Draw the key numbers on the 12 keys; a key turns white while pressed."));
    const QCommandLineOption measureOption(QStringLiteral("measure-throughput"),
                                           QStringLiteral("Send bursts of pictures to the screen and the keys, print the frame rates and exit. Stop the galleond service first."));
    const QCommandLineOption displayLagOption(QStringLiteral("measure-display-lag"),
                                              QStringLiteral("Flip the dial rings and the screen together 8 times, to film how late the screen shows a picture. Stop the galleond service first."));
    const QCommandLineOption ringWalkOption(QStringLiteral("ring-walk"),
                                            QStringLiteral("Light one segment of each dial ring at a time (white, 2 s), to see where the four segments are around the ring, then exit. Stop the galleond service first."));
    const QCommandLineOption renderSaverOption(QStringLiteral("render-saver"),
                                               QStringLiteral("Draw one picture of a screensaver video, cut for the screen and the keys, into this PNG file and exit. Does not touch the hardware."),
                                               QStringLiteral("file"));
    const QCommandLineOption saverVideoOption(QStringLiteral("saver-video"),
                                              QStringLiteral("The video for --render-saver, 1 for the first (default 1)."),
                                              QStringLiteral("number"), QStringLiteral("1"));
    const QCommandLineOption saverAtOption(QStringLiteral("saver-at"),
                                           QStringLiteral("The moment in seconds for --render-saver (default 2)."),
                                           QStringLiteral("seconds"), QStringLiteral("2"));
    const QCommandLineOption calibrationOption(QStringLiteral("show-calibration"),
                                               QStringLiteral("Light the screen, the 12 keys and the rings in plain white for 90 s, to photograph and measure the module. Stop the galleond service first."));
    const QCommandLineOption pagesOption(QStringLiteral("pages"),
                                         QStringLiteral("Pages file (default: ~/.config/galleoncore/pages.json)."),
                                         QStringLiteral("file"));
    const QCommandLineOption noPagesOption(QStringLiteral("no-pages"),
                                           QStringLiteral("Do not put the button pages on the keys."));
    const QCommandLineOption keyboardOnlyOption(QStringLiteral("keyboard-only"),
                                                QStringLiteral("Run only the keyboard side (live lighting, key signals, the night for the keyboard): the Stream Deck module is never opened, written to or kept alive, so another program, such as the Elgato Stream Deck app, can keep it."));
    const QCommandLineOption renderKeysOption(QStringLiteral("render-keys"),
                                              QStringLiteral("Draw the keys of the first page into this PNG file and exit. Does not touch the hardware."),
                                              QStringLiteral("file"));
    const QCommandLineOption stateOption(QStringLiteral("state"),
                                         QStringLiteral("Player state shown by --render-keys: playing, paused or stopped."),
                                         QStringLiteral("state"), QStringLiteral("paused"));
    const QCommandLineOption renderNowPlayingOption(QStringLiteral("render-now-playing"),
                                                    QStringLiteral("Draw a sample 'now playing' screen into this PNG file and exit (the cover is the --wallpaper image). Does not touch the hardware."),
                                                    QStringLiteral("file"));
    const QCommandLineOption appsOption(QStringLiteral("apps"),
                                        QStringLiteral("Open the window to put an application on a key. Does not touch the hardware."));
    const QCommandLineOption listAppsOption(QStringLiteral("list-apps"),
                                            QStringLiteral("List the installed applications (desktop file ID and name) and exit."));
    const QCommandLineOption filterOption(QStringLiteral("filter"),
                                          QStringLiteral("With --list-apps: only the applications whose name or ID contains this text."),
                                          QStringLiteral("text"));
    const QCommandLineOption assignOption(QStringLiteral("assign-app"),
                                          QStringLiteral("Put this application (a desktop file ID such as firefox.desktop) on the key given by --key."),
                                          QStringLiteral("desktop"));
    const QCommandLineOption keyOption(QStringLiteral("key"), QStringLiteral("The key, 0 to 11, row by row from the top left."),
                                       QStringLiteral("number"));
    const QCommandLineOption pageOption(QStringLiteral("page"), QStringLiteral("The page to edit (default: the home page)."),
                                        QStringLiteral("name"));
    const QCommandLineOption clearKeyOption(QStringLiteral("clear-key"), QStringLiteral("Empty this key of the page."),
                                            QStringLiteral("number"));
    parser.addOptions({previewOption, wallpapersOption, widgetsOption, wallpaperOption, renderOption, traceOption, testKeysOption,
                       pagesOption, noPagesOption, keyboardOnlyOption, renderKeysOption, stateOption, renderNowPlayingOption, appsOption,
                       listAppsOption, filterOption, assignOption, keyOption, pageOption, clearKeyOption, measureOption, displayLagOption, ringWalkOption, renderSaverOption, saverVideoOption, saverAtOption, calibrationOption});
    const QCommandLineOption launcherInfo(QStringLiteral("launcher-info"),
        QStringLiteral("Read bounded launcher metadata and exit without opening HID."), QStringLiteral("reference"));
    parser.addOption(launcherInfo);
#ifndef Q_OS_WIN
    // --version and --help are answered here and main() returns, instead of QCommandLineParser::process() calling exit(): exit() ends the process
    // while `app` is still alive on this stack, so Qt's per-thread storage is destroyed before the end of the thread ("QThreadStorage: entry N
    // destroyed before end of thread"). A bad command line still goes through process() below, which reports it as before.
    if (parser.parse(QCoreApplication::arguments())) {
        if (parser.isSet(QStringLiteral("version"))) {
            QTextStream(stdout) << QCoreApplication::applicationName() << ' ' << QCoreApplication::applicationVersion() << Qt::endl;
            return 0;
        }
        if (parser.isSet(QStringLiteral("help"))) {
            QTextStream(stdout) << parser.helpText();
            return 0;
        }
    }
#endif
    parser.process(app);
    if (parser.isSet(launcherInfo)) {
        const QString reference = parser.value(launcherInfo);
        QJsonObject result;
        if (reference == QStringLiteral("galleon:installed-games")) {
            result = galleond::GameInstallations::scanMetadata();
        } else if (reference.startsWith(QStringLiteral("steam:"))) {
            bool valid = false;
            const int id = reference.mid(6).toInt(&valid);
            if (valid && id > 0)
                result = {{QStringLiteral("name"), QString()}, {QStringLiteral("icon"), galleond::SteamLibrary::coverImage(id).left(4096)}};
        } else {
            const auto entry = galleond::DesktopEntries::lookup(reference);
            if (entry.isValid())
                result = {{QStringLiteral("name"), entry.name.left(galleond::MaxLabelLength)}, {QStringLiteral("icon"), entry.iconPath.left(4096)}};
        }
        QFile output;
        if (!output.open(stdout, QIODevice::WriteOnly))
            return 1;
        const QByteArray bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
        return output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
    }

    const QStringList wallpaperRoots = defaultWallpaperRoots(parser.value(wallpapersOption));
    const QString widgetFile = defaultWidgetFile(parser.value(widgetsOption));
    // ---- applications on the keys: no deck, no daemon, only the pages file.
    if (parser.isSet(listAppsOption)) {
        const QString filter = parser.value(filterOption).trimmed();
        for (const galleond::DesktopApp &listed : galleond::DesktopEntries::list()) {
            if (filter.isEmpty() || listed.name.contains(filter, Qt::CaseInsensitive) || listed.id.contains(filter, Qt::CaseInsensitive))
                qInfo().noquote() << QString(listed.id + QLatin1Char(0x09) + listed.name);
        }
        return 0;
    }
    if (parser.isSet(assignOption) || parser.isSet(clearKeyOption)) {
        const QString file = defaultPagesFile(parser.value(pagesOption));
        QString page = parser.value(pageOption);
        if (page.isEmpty()) {
            page = QStringLiteral("main"); // else the home page of the file
            if (QFile pages(file); pages.open(QIODevice::ReadOnly)) {
                if (const auto parsed = galleond::parsePagesConfig(pages.read(galleond::MaxPagesFileBytes + 1)); parsed.config)
                    page = parsed.config->home;
            }
        }
        bool numberOk = false;
        const int key = (parser.isSet(assignOption) ? parser.value(keyOption) : parser.value(clearKeyOption)).toInt(&numberOk);
        if (!numberOk) {
            qCritical() << "galleond: give the key number (0 to 11) with --key";
            return 2;
        }
        const galleond::EditResult result = parser.isSet(assignOption)
            ? galleond::PagesEditor::assignApp(file, page, key, parser.value(assignOption))
            : galleond::PagesEditor::clearKey(file, page, key);
        if (!result.ok) {
            for (const QString &line : result.errors)
                qCritical().noquote() << "galleond:" << line;
            return 1;
        }
        qInfo().noquote() << (parser.isSet(assignOption) ? QStringLiteral("galleond: key %1 of page '%2' now starts %3")
                                                               .arg(key).arg(page, parser.value(assignOption))
                                                         : QStringLiteral("galleond: key %1 of page '%2' is empty").arg(key).arg(page))
                          << "(" << file << ", previous version in .bak )";
        return 0;
    }
    if (parser.isSet(appsOption)) {
        const galleond::AppsBackend backend(defaultPagesFile(parser.value(pagesOption)));
        QQmlApplicationEngine appsEngine;
        appsEngine.addImageProvider(QStringLiteral("themeicon"), new galleond::ThemeIconProvider);
        appsEngine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&backend)}});
        appsEngine.load(QUrl(QStringLiteral("qrc:/galleond/qml/Apps.qml")));
        if (appsEngine.rootObjects().isEmpty())
            return 1;
        return QGuiApplication::exec();
    }

    // The editing commands above need no widget; everything below draws.
    if (widgetFile.isEmpty()) {
        qCritical() << "galleond: WallpaperClock.qml not found (see --widgets)";
        return 1;
    }
    if (wallpaperRoots.isEmpty())
        qWarning() << "galleond: no wallpaper folder found (see --wallpapers)";

    if (parser.isSet(renderSaverOption)) {
        const bool ok = renderSaverTo(defaultPagesFile(parser.value(pagesOption)), parser.value(renderSaverOption),
                                      parser.value(saverVideoOption).toInt(), parser.value(saverAtOption).toDouble());
        if (ok)
            qInfo() << "galleond: wrote" << parser.value(renderSaverOption);
        return ok ? 0 : 1;
    }

    if (parser.isSet(renderKeysOption)) {
        const bool ok = renderKeysTo(defaultPagesFile(parser.value(pagesOption)), parser.value(renderKeysOption),
                                     parser.value(stateOption), parser.value(pageOption));
        if (ok)
            qInfo() << "galleond: wrote" << parser.value(renderKeysOption);
        return ok ? 0 : 1;
    }

    if (parser.isSet(renderNowPlayingOption)) {
        // A sample track, for looking at the layout: the cover is a wallpaper.
        const galleond::WallpaperCatalog catalog(wallpaperRoots);
        const galleond::WallpaperEntry *entry = catalog.find(parser.value(wallpaperOption));
        galleond::ScreenRenderer sample(QFileInfo(widgetFile).absolutePath() + QStringLiteral("/NowPlaying.qml"));
        if (!sample.isValid())
            return 1;
        const QString coverId = entry ? QStringLiteral("sample") : QString();
        if (entry)
            sample.setProvidedImage(coverId, QImage(entry->path).scaled(512, 512, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).copy(0, 0, 512, 512));
        const QImage frame = sample.render({{QStringLiteral("title"), QStringLiteral("Midnight Rain Over the Harbour")},
                                            {QStringLiteral("artist"), QStringLiteral("The Neon Skyline")},
                                            {QStringLiteral("positionSeconds"), 83.0},
                                            {QStringLiteral("durationSeconds"), 215.0},
                                            {QStringLiteral("playing"), true},
                                            {QStringLiteral("coverId"), coverId},
                                            {QStringLiteral("now"), QDateTime::currentDateTime()},
                                            {QStringLiteral("localeName"), QLocale().name()}},
                                           QSize(galleon::protocol::ScreenWidth, galleon::protocol::ScreenHeight));
        if (frame.isNull() || !frame.save(parser.value(renderNowPlayingOption))) {
            qCritical() << "galleond: could not draw or save the screen";
            return 1;
        }
        qInfo() << "galleond: wrote" << parser.value(renderNowPlayingOption);
        return 0;
    }

    if (parser.isSet(renderOption)) {
        // Offline mode: no deck, no D-Bus.
        const galleond::WallpaperCatalog catalog(wallpaperRoots);
        const galleond::WallpaperEntry *entry = catalog.find(parser.value(wallpaperOption));
        if (!entry) {
            qCritical() << "galleond: --render-to needs --wallpaper with a name from the catalog";
            return 1;
        }
        galleond::ScreenRenderer offline(widgetFile);
        const QImage frame = offline.isValid()
            ? offline.render(entry->path, QDateTime::currentDateTime(),
                             QSize(galleon::protocol::ScreenWidth, galleon::protocol::ScreenHeight))
            : QImage();
        if (frame.isNull() || !frame.save(parser.value(renderOption))) {
            qCritical() << "galleond: could not draw or save the screen";
            return 1;
        }
        qInfo() << "galleond: wrote" << parser.value(renderOption);
        return 0;
    }

    // The keyboard-only mode never touches the module, so it cannot be mixed with what exists to draw on it. Said before the instance lock and
    // the name on the bus are taken, so a refused start changes nothing.
    const bool keyboardOnly = parser.isSet(keyboardOnlyOption);
    if (keyboardOnly && (parser.isSet(testKeysOption) || parser.isSet(calibrationOption) || parser.isSet(displayLagOption)
                         || parser.isSet(ringWalkOption) || parser.isSet(measureOption))) {
        qCritical() << "galleond: --keyboard-only never opens the module: it cannot be used with --test-keys, --show-calibration, --measure-display-lag, --ring-walk or --measure-throughput";
        return 1;
    }

    // One galleond at a time: two would both write the module. The name is
    // claimed before the module is touched, so a second start leaves it alone.
#ifdef Q_OS_WIN
    const QString instanceFolder = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/galleoncore");
    if (!QDir().mkpath(instanceFolder)) {
        qCritical() << "galleond: cannot create the instance lock directory";
        return 1;
    }
    QLockFile instanceLock(instanceFolder + QStringLiteral("/galleond.lock"));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(0)) {
        qCritical() << "galleond: another instance owns the user lock";
        return 1;
    }
    galleond::LocalControl localControl;
    if (!localControl.listen(galleond::localControlName())) {
        qCritical() << "galleond: cannot listen for Bosun:" << localControl.errorString();
        return 1;
    }
#else
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && !bus.registerService(QStringLiteral("org.galleoncore.Deck"))) {
        qCritical() << "galleond: another galleond is already running (org.galleoncore.Deck is taken), exiting";
        return 1;
    }

#endif

    // Discover first-run launchers before opening HID: menu/Steam I/O must not delay keep-alives.
    // (Not in the keyboard-only mode: there are no pages.)
    if (!keyboardOnly)
        (void)galleond::initialPagesJson();
    galleon::StreamDeck deck;
    deck.setTraceInput(parser.isSet(traceOption));
#ifdef Q_OS_WIN
    // A low-volume, per-process record survives a tray/session startup with no console.
    // It only records counters and HID collection metadata, never report contents.
    const QString diagnosticFolder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/GalleonCore/logs");
    QDir().mkpath(diagnosticFolder);
    QFile hidDiagnosticLog(diagnosticFolder + QStringLiteral("/hid-%1-%2.log")
        .arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddTHHmmsszzz")))
        .arg(QCoreApplication::applicationPid()));
    (void)hidDiagnosticLog.open(QIODevice::WriteOnly | QIODevice::Text);
    QElapsedTimer diagnosticClock;
    diagnosticClock.start();
    const auto recordHid = [&hidDiagnosticLog, &diagnosticClock](const QString &message) {
        if (!hidDiagnosticLog.isOpen() || hidDiagnosticLog.size() >= 256 * 1024)
            return;
        const QByteArray line = QStringLiteral("t_ms=%1 %2\n").arg(diagnosticClock.elapsed()).arg(message).toUtf8();
        hidDiagnosticLog.write(line);
        hidDiagnosticLog.flush();
    };
    recordHid(QStringLiteral("start pid=%1 trace=%2")
        .arg(QCoreApplication::applicationPid()).arg(parser.isSet(traceOption) ? 1 : 0));
    QObject::connect(&deck, &galleon::StreamDeck::disconnected, &app, [&recordHid] {
        recordHid(QStringLiteral("disconnected"));
    });
#endif
    // Normal Windows startup opens HID on the controller's timer after exec():
    // QML, Core Audio and SMTC setup must finish before host-mode timers start.
#ifdef Q_OS_WIN
    const bool openImmediately = !keyboardOnly && (parser.isSet(calibrationOption) || parser.isSet(displayLagOption) || parser.isSet(ringWalkOption)
        || parser.isSet(measureOption) || parser.isSet(testKeysOption));
#else
    const bool openImmediately = !keyboardOnly;
#endif
    // In the keyboard-only mode `deck` stays as it is, never opened: nothing below gets a pointer to it (the controllers of the module are given none).
    if (openImmediately && !deck.open())
        qWarning() << "galleond: no Galleon 100 SD found, waiting";
    else if (deck.isOpen())
        qInfo() << "galleond: Stream Deck module opened, serial" << deck.serialNumber();

    if (parser.isSet(calibrationOption)) {
        if (!deck.isOpen()) {
            qCritical() << "galleond: no Galleon 100 SD found";
            return 1;
        }
        return showCalibration(deck);
    }

    if (parser.isSet(displayLagOption)) {
        if (!deck.isOpen()) {
            qCritical() << "galleond: no Galleon 100 SD found";
            return 1;
        }
        return measureDisplayLag(deck);
    }

    if (parser.isSet(ringWalkOption)) {
        if (!deck.isOpen()) {
            qCritical() << "galleond: no Galleon 100 SD found";
            return 1;
        }
        return walkRingSegments(deck);
    }

    if (parser.isSet(measureOption)) {
        if (!deck.isOpen()) {
            qCritical() << "galleond: no Galleon 100 SD found";
            return 1;
        }
        const int result = measureThroughput(deck);
        if (result != 0)
            qCritical() << "galleond: a picture could not be sent";
        return result;
    }

    // Until keys and dials do something, say what they send: this is also how
    // the key numbering and the dial numbering are checked on the hardware.
    QObject::connect(&deck, &galleon::StreamDeck::keyPressed, [](int key) { qInfo() << "key pressed" << key; });
    QObject::connect(&deck, &galleon::StreamDeck::keyReleased, [](int key) { qInfo() << "key released" << key; });
    QObject::connect(&deck, &galleon::StreamDeck::dialRotated, [](int dial, int steps) {
        qInfo() << "dial" << dial << "rotated" << steps;
    });
    QObject::connect(&deck, &galleon::StreamDeck::dialPressed, [](int dial) { qInfo() << "dial" << dial << "pressed"; });
    QObject::connect(&deck, &galleon::StreamDeck::dialReleased, [](int dial) { qInfo() << "dial" << dial << "released"; });

    if (parser.isSet(testKeysOption) && deck.isOpen()) {
        drawKeyTest(deck);
        QObject::connect(&deck, &galleon::StreamDeck::keyPressed, &deck, [&deck](int key) {
            deck.setKeyImage(key, keyTestImage(key, true));
        });
        QObject::connect(&deck, &galleon::StreamDeck::keyReleased, &deck, [&deck](int key) {
            deck.setKeyImage(key, keyTestImage(key, false));
        });
    }

    galleond::ScreenRenderer renderer(widgetFile);
    if (!renderer.isValid())
        return 1;
    // The track screen sits next to the wallpaper widget (same folder).
    galleond::ScreenRenderer nowPlayingRenderer(QFileInfo(widgetFile).absolutePath() + QStringLiteral("/NowPlaying.qml"));
    std::unique_ptr<galleond::MediaController> media;
    const bool usePages = !parser.isSet(noPagesOption) && !parser.isSet(testKeysOption) && !keyboardOnly;
    if (usePages)
        media = galleond::createMediaController();
    // Pictures of local videos (FFmpeg), kept in the user's cache folder.
    std::unique_ptr<galleond::VideoThumbnails> thumbnails;
    if (usePages)
        thumbnails = std::make_unique<galleond::VideoThumbnails>(
            QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/galleoncore/thumbnails"));
    // A null deck means no module: the controller never looks for it, never draws, and refuses the wallpaper requests (keyboard-only mode).
    galleon::StreamDeck *const moduleDeck = keyboardOnly ? nullptr : &deck;
    galleond::ScreenController controller(moduleDeck, &renderer, galleond::WallpaperCatalog(wallpaperRoots), widgetFile,
                                          media.get(), nowPlayingRenderer.isValid() ? &nowPlayingRenderer : nullptr,
                                          thumbnails.get());
    // "Lights off until morning" for the module and the dial rings (NightController.h): built here, wired below, on every platform.
    galleond::NightController nightMode(moduleDeck, galleond::nightModePath());
#ifdef Q_OS_WIN
    QObject::connect(&controller, &galleond::ScreenController::deckAvailableChanged, &app, [&recordHid, &deck] {
        recordHid(deck.isOpen() ? QStringLiteral("connected %1").arg(deck.hidCollection())
                                : QStringLiteral("unavailable"));
    });
#endif

    if (keyboardOnly)
        qInfo() << "galleond: keyboard only: the Stream Deck module is never opened, no pages, no screen, no screensaver";
    else if (!usePages)
        qInfo() << "galleond: no music player control (--no-pages or --test-keys): the screen keeps the wallpaper";
    else if (!nowPlayingRenderer.isValid())
        qWarning() << "galleond: NowPlaying.qml could not be loaded: the screen keeps the wallpaper";

    // The button pages: keys and dials drive the platform media controller.
    // The virtual keypad for `key` actions: created only when a pages file uses one.
    auto keypad = galleond::createKeyInjector();
    galleond::RecordingController recording;
    std::unique_ptr<galleond::PagesController> pages;
    std::unique_ptr<galleond::RingSettingsApplier> ringSettings; // the rings of the dials, as the settings window left them (dial-rings.json)
    if (usePages) {
        const QString pagesFile = defaultPagesFile(parser.value(pagesOption));
        pages = std::make_unique<galleond::PagesController>(&deck, media.get(),
                                                            galleond::TileRenderer(QFileInfo(pagesFile).absolutePath()));
        pages->setRecordingController(&recording);
        pages->setKeyInjector(keypad.get());
        // The use of applications, for the pages that put the most used first.
        pages->setUsageFile(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                            + QStringLiteral("/galleoncore/usage.json"));
        galleond::connectPagesToScreen(*pages, controller);
        ringSettings = std::make_unique<galleond::RingSettingsApplier>(*pages, galleond::ringSettingsPath());
        // Without --pages, the profiles are the files of the configuration folder (pages.json is "default"); with it, the one file that was asked for.
        if (parser.value(pagesOption).isEmpty())
            pages->useProfiles(QFileInfo(pagesFile).absolutePath());
        else
            pages->loadFile(pagesFile);
        // A module plugged in again shows its old icons: send everything.
        QObject::connect(&controller, &galleond::ScreenController::deckAvailableChanged, pages.get(),
                         [&pages] {
                             pages->redraw(true);
                             pages->applyRings();
                         });
    }

    // The animated screensaver: after a time without use, a video over the screen and the keys.
    std::unique_ptr<galleond::ScreensaverController> screensaver;
    if (pages) {
        screensaver = std::make_unique<galleond::ScreensaverController>(&deck, media.get());
        const QString pagesFolder = QFileInfo(defaultPagesFile(parser.value(pagesOption))).absolutePath();
        QObject::connect(screensaver.get(), &galleond::ScreensaverController::activeChanged, pages.get(),
                         [&pages, &controller, &nightMode](bool active) {
                             pages->setSuspended(active || nightMode.isActive()); // the night keeps them asleep whatever ends
                             controller.setSuspended(active || nightMode.isActive());
                         });
        // A wallpaper chosen in Bosun is user activity even while the video
        // covers the screen. Stop the video so the selected picture can appear.
        QObject::connect(&controller, &galleond::ScreenController::wallpaperChanged,
                         screensaver.get(), &galleond::ScreensaverController::notifyActivity);
        const auto applySaver = [&screensaver, &pages, pagesFolder] {
            screensaver->setConfig(pages->screensaverConfig(), pagesFolder);
        };
        QObject::connect(pages.get(), &galleond::PagesController::screensaverConfigChanged, screensaver.get(), applySaver);
        applySaver();
        galleond::connectGameToScreensaver(controller, *screensaver);
    }

    // Easter egg: both dial buttons held for 5 seconds make green letters fall over the screen
    // and the keys until anything is pressed or turned (widgets/MatrixRain.qml).
    galleond::ScreenRenderer matrixRenderer(QFileInfo(widgetFile).absolutePath() + QStringLiteral("/MatrixRain.qml"));
    std::unique_ptr<galleond::MatrixRainController> matrixRain;
    if (pages && matrixRenderer.isValid()) {
        matrixRain = std::make_unique<galleond::MatrixRainController>(&deck, &matrixRenderer);
        // The rain on the rings is set like the other colours of the rings (level, put out): the settings of the pages are asked at each picture.
        matrixRain->setRingSettingsSource([page = pages.get()] { return page->ringSettings(); });
        QObject::connect(matrixRain.get(), &galleond::MatrixRainController::activeChanged, pages.get(),
                         [&pages, &controller, &screensaver, &nightMode](bool active) {
                             pages->setSuspended(active || nightMode.isActive()); // the night keeps them asleep whatever ends
                             controller.setSuspended(active || nightMode.isActive());
                             // The screensaver must not start over the letters.
                             if (screensaver) screensaver->setInhibited(active || controller.gameActive() || nightMode.isActive());
                         });
        matrixRain->setInhibited(controller.gameActive() || nightMode.isActive());
        QObject::connect(&controller, &galleond::ScreenController::gameActiveChanged, matrixRain.get(),
                         [&matrixRain, &nightMode](bool active) { matrixRain->setInhibited(active || nightMode.isActive()); });
    } else if (pages) {
        qWarning() << "galleond: MatrixRain.qml could not be loaded: no easter egg";
    }

    // The night: nothing else draws on the module while it lasts, so the others are put to sleep the way the screensaver does it (pages and screen suspended, which also
    // puts the rings out) and the screensaver and the green rain are kept from starting. The sleepers are put to sleep AFTER the inhibits, because
    // inhibiting a running screensaver or rain wakes it, and waking un-suspends; at the end it is the other way round. A key or a dial used during the night does
    // nothing (the pages are suspended). The module coming back (replugged) gets the dark again.
    QObject::connect(&nightMode, &galleond::NightController::activeChanged, &nightMode,
                     [&pages, &controller, &screensaver, &matrixRain](bool active) {
                         const bool keepQuiet = active || controller.gameActive();
                         if (screensaver) screensaver->setInhibited(keepQuiet);
                         if (matrixRain) matrixRain->setInhibited(keepQuiet);
                         if (active) {
                             if (pages) pages->setSuspended(true);
                             controller.setSuspended(true);
                         } else {
                             if (pages) pages->setSuspended(false);
                             controller.setSuspended(false);
                         }
                     });
    QObject::connect(&controller, &galleond::ScreenController::deckAvailableChanged, &nightMode, &galleond::NightController::reapply);

    const auto updateGamingPad = [&pages, &screensaver](bool active) {
        if (active && screensaver) screensaver->notifyActivity();
        if (pages) pages->setGameActive(active);
    };
    QObject::connect(&controller, &galleond::ScreenController::gameActiveChanged, &controller, updateGamingPad);
    updateGamingPad(controller.gameActive());
    controller.setGamingHandler([&pages, &screensaver] {
        if (screensaver) screensaver->notifyActivity();
        return pages && pages->showGaming();
    });

    controller.setThemeHandler([&pages, &screensaver](const QString &page) {
        if (screensaver) screensaver->notifyActivity();
        return pages && pages->showThemePage(page);
    });

    // The profile is the person's choice (D-Bus, the local endpoint of Windows, a key of the pages file, Bosun): nothing reads the active window.
    controller.setProfileHandlers({
        [&pages, &screensaver](const QString &name) {
            if (screensaver) screensaver->notifyActivity();
            return pages && pages->setProfile(name);
        },
        [&pages, &screensaver](int steps) {
            if (screensaver) screensaver->notifyActivity();
            return pages && pages->stepProfile(steps);
        },
        [&pages] { return pages ? pages->profiles() : QStringList{galleond::defaultProfileName()}; },
        [&pages] { return pages ? pages->activeProfile() : galleond::defaultProfileName(); }});

    controller.setNightHandlers([&nightMode](int hour, int minute) { return nightMode.start(hour, minute); }, [&nightMode] { nightMode.end(); });
    controller.setScreensaverTestHandler([&screensaver](const QString &video) { return screensaver && screensaver->test(video); });
    controller.setThemePreviewHandler([&pages, &screensaver](const QString &page) {
        if (screensaver) screensaver->notifyActivity();
        return pages && pages->previewThemePage(page);
    });

    // The keyboard half of the daemon: brightness only, on request, nothing opened until then. It shares nothing with
    // `controller` and the pages: it is reached on its own D-Bus object (Linux) or local control action (Windows).
    galleond::KeyboardController keyboard(galleond::KeyboardController::hidOpener());
    // What the keyboard held when last read or written, published for Bosun (the way back on Windows). It only
    // listens to `keyboard`; a failed read or write publishes nothing.
    // The brightness curve of the day, when the user chose it in Bosun (slider mode: it does nothing). It reads the
    // keyboard before writing and writes at most once an hour; it only talks to `keyboard`.
    const galleond::BrightnessScheduler brightnessCurve(keyboard, galleond::brightnessCurvePath(), [] { return QTime::currentTime(); });
    const galleond::KeyboardStatePublisher keyboardState(keyboard, galleond::keyboardStatePath(), [] { return QDateTime::currentSecsSinceEpoch(); });

    // The live per-key lighting: EXPERIMENTAL and OFF until someone asks (org.galleoncore.Lighting.Enable). It is refused
    // unless the watchdog process is running and the system tells us about sleep; it gives the keys back at exit. While it
    // is on, the brightness requests of `keyboard` are paused: both would read the same answers.
    galleond::ProcessWatchdog lightingWatchdog;
#ifdef Q_OS_WIN
    galleond::WindowsPowerEvents lightingPower; // sleep, wake and the end of the session, through a window that is never shown
#else
    galleond::LogindPowerEvents lightingPower;
    // SIGTERM (systemctl stop), SIGINT, SIGHUP: leave through the event loop so that the lighting is switched off properly.
    const galleond::QuitOnSignals quitOnSignals({SIGTERM, SIGINT, SIGHUP});
#endif
    // The diagnostic of the lighting (see TransportTrace.h): a file with what goes to the keyboard and what comes back, only when
    // GALLEON_LIGHTING_LOG=1 is in the environment. Nothing is sent that would not be sent without it.
    galleond::KeyboardController::Opener lightingOpener = galleond::KeyboardController::hidOpener();
    std::shared_ptr<galleond::TraceSink> lightingTrace;
    if (qEnvironmentVariableIntValue("GALLEON_LIGHTING_LOG") == 1) {
        lightingTrace = galleond::openLightingTrace();
        if (lightingTrace) {
            const auto traceClock = std::make_shared<QElapsedTimer>();
            traceClock->start();
            lightingTrace->line(QStringLiteral("galleond %1, live lighting trace (pid %2)").arg(QStringLiteral(PROJECT_VERSION_STRING)).arg(QCoreApplication::applicationPid()));
            lightingOpener = [inner = std::move(lightingOpener), lightingTrace, traceClock]() -> std::unique_ptr<galleon::Transport> {
                auto transport = inner();
                if (!transport) {
                    lightingTrace->line(QStringLiteral("the keyboard could not be opened"));
                    return nullptr;
                }
                return std::make_unique<galleond::TracedTransport>(std::move(transport), lightingTrace, [traceClock] { return traceClock->elapsed(); });
            };
        } else {
            qWarning() << "galleond: the lighting trace was asked for and its file could not be made";
        }
    }
    galleond::LightingController lighting(lightingOpener, lightingWatchdog, lightingPower);
    // On Windows the end of the session stops the watchdog before galleond: that is a normal shutdown, not a failure (the lighting is put back at the next start).
    lighting.setSessionEndingCheck([] { return galleond::sessionIsEnding(); });
    if (lightingTrace) {
        QObject::connect(&lighting, &galleond::LightingController::stateChanged, &lighting, [lightingTrace](const QString &state, const QString &detail) {
            lightingTrace->line(QStringLiteral("state: %1%2").arg(state, detail.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(detail)));
        });
    }
    // The keys glow under the fingers (docs/KEY_GLOW.md): the one place of galleond that reads the key presses of the keyboard. OFF unless the person chose it in Bosun
    // (key-glow.json, read again every second); it only watches while the live lighting is on; what it reads goes to the lighting as a LED at once and is kept nowhere;
    // nothing of it is on the bus or the local endpoint; and the diagnostic trace of the lighting is paused while it runs (a frame that lights a key would reveal the press).
    // Only the source of key presses depends on the system: the hidraw node of the keyboard on Linux, Raw Input on Windows.
#ifdef Q_OS_WIN
    galleond::WindowsRawKeyPressSource keyGlowSource;
#else
    galleond::HidrawKeyPressSource keyGlowSource;
#endif
    galleond::LightingGlowTarget keyGlowTarget(lighting);
    galleond::KeyGlowDriver keyGlow(keyGlowSource, keyGlowTarget, [] { return galleond::keyGlowChoice(galleond::keyGlowAccessPath()); });
    QObject::connect(&lighting, &galleond::LightingController::activeChanged, &keyGlow, [&keyGlow](bool) { keyGlow.refresh(); });
    if (lightingTrace)
        keyGlow.setWatchingHook([lightingTrace](bool watching) { lightingTrace->setPaused(watching); });
    QObject::connect(&lighting, &galleond::LightingController::activeChanged, &keyboard, [&keyboard](bool active) {
        keyboard.setPaused(active, QCoreApplication::translate("main", "The lighting holds the keyboard: switch it off to change the brightness."));
    });

    // On Linux and on Windows. The appearance of the lighting (written by the settings window): read when the lighting is switched on, and again when the file changes while it is on.
    const galleond::LightingAppearanceApplier lightingAppearance(lighting, galleond::appearancePath());
    // The effect that is played as the base of the lighting (keys-fx/active.keys-fx), read the same way, after the appearance: it moves the base over it.
    galleond::KeysFxApplier keysFxApplier(lighting, galleond::activeKeysFxPath());
    // When the sky changes: the real sunrise and sunset if the sky follows the sun (off by default), else the fixed schedule of the mockup.
    const galleond::LightingSkyDay lightingSkyDay(lighting, galleond::widgetsPath());
    // The hidden green rain also falls on the keys of the keyboard, if the lighting is already on (the person switched it on): it takes the picture of the keys
    // while it runs and the appearance comes back when it ends. It ends at the first action at the computer (mouse or keyboard), seen only as "the session was
    // idle, then used again" (the compositor of a Wayland session, or the idle time that the system gives), only while the rain runs; the keys and the dials
    // of the module end it as before.
    const std::unique_ptr<galleond::InputActivitySource> matrixActivity = galleond::makeInputActivitySource();
    if (matrixRain) {
        // The computer is watched only once the fingers have left the dials that started the rain: the dials of the module are input devices of the
        // system too, and their release would be taken for an action at the computer (the rain ended as soon as the dials were let go).
        QObject::connect(matrixRain.get(), &galleond::MatrixRainController::activeChanged, &lighting, [&lighting, &matrixActivity](bool active) {
            static_cast<void>(lighting.setMatrixRain(active));
            matrixActivity->stop();
        });
        QObject::connect(matrixRain.get(), &galleond::MatrixRainController::handsFree, &lighting, [&lighting, &matrixActivity] {
            if (lighting.matrixRain())
                matrixActivity->start();
        });
        QObject::connect(matrixActivity.get(), &galleond::InputActivitySource::activity, matrixRain.get(), [&matrixRain] { matrixRain->endNow(); });
        QObject::connect(matrixActivity.get(), &galleond::InputActivitySource::unavailable, &lighting,
                         [] { qWarning() << "galleond: the system says nothing of the activity of the person: the green rain on the keys does not end at the first action, only on its own limit"; });
        QObject::connect(&lighting, &galleond::LightingController::activeChanged, matrixActivity.get(), [&matrixActivity](bool active) {
            if (!active)
                matrixActivity->stop();
        });
    }
    // The curve of the level of the colours through the day (a software factor, not the keyboard's brightness).
    const galleond::LightingLevelScheduler lightingLevel(lighting, galleond::lightingLevelCurvePath(), [] { return QTime::currentTime(); });

    // The keys that other programs may light, on every platform: off unless the person allowed it in Bosun (key-signals.json). Linux reaches it by D-Bus
    // (KeySignalsBus below), Windows by the local endpoint (connectKeySignals).
    galleond::KeySignalsService keySignals(lighting, [] { return galleond::keySignalsAllowed(galleond::keySignalsAccessPath()); });
    // Game mode: the keys chosen for the running game, lit under the reserved client name (the service above refuses that name to every program).
    galleond::GameKeysLighting gameKeys(
        [&lighting](const QString &key, int red, int green, int blue) {
            return lighting.setSignal(QString::fromLatin1(galleon::keyboard::GameSignalClient), key, red, green, blue, galleon::keyboard::SignalEffect::Steady,
                                      galleon::keyboard::MaxSignalSeconds);
        },
        [&lighting] { lighting.clearSignals(QString::fromLatin1(galleon::keyboard::GameSignalClient)); });
    galleond::connectGameToKeyboard(controller, lighting, gameKeys);
    galleond::connectGameToEffect(controller, keysFxApplier);
    // The keyboard follows the screensaver's video, only if the person chose it in Bosun (screensaver-follow.json: off until then, read again at each start). The module side
    // (the screensaver) and the keyboard side (this follower, then the lighting) meet only in the wiring.
    std::unique_ptr<galleond::ScreensaverFollower> screensaverFollower;
    if (screensaver) {
        screensaverFollower = std::make_unique<galleond::ScreensaverFollower>(
            lighting, galleond::builtInLedPositions(), [] { return galleond::screensaverFollowChoice(galleond::screensaverFollowPath()); }, QRandomGenerator::global()->generate());
        galleond::connectScreensaverToKeyboard(*screensaver, *screensaverFollower);
    }
    // org.galleoncore.Deck on the session bus (the name was claimed at the start):
    // SetWallpaper, ClearWallpaper, Wallpapers.
#ifdef Q_OS_WIN
    galleond::connectKeySignals(localControl, keySignals);
    QObject::connect(&localControl, &galleond::LocalControl::keyboardBrightnessRequested, &keyboard, [&keyboard](int value) { keyboard.SetBrightness(value); });
    QObject::connect(&localControl, &galleond::LocalControl::keyboardBrightnessReadRequested, &keyboard, [&keyboard] { keyboard.ReadBrightness(); });
    // The way back to Bosun on Windows: the state of the lighting, in lighting-state.json at every change.
    const galleond::LightingStatePublisher lightingState(lighting, galleond::lightingStatePath(), [] { return QDateTime::currentSecsSinceEpoch(); });
    // The live lighting, asked for by Bosun (there is no reply on this endpoint: the answer, or the reason for a refusal, is in
    // lighting-state.json, which the settings window watches).
    QObject::connect(&localControl, &galleond::LocalControl::lightingEnableRequested, &lighting, [&lighting](bool on) { static_cast<void>(lighting.Enable(on)); });
    QObject::connect(&localControl, &galleond::LocalControl::lightingColorRequested, &lighting, [&lighting](int red, int green, int blue) { static_cast<void>(lighting.SetColor(red, green, blue)); });
    QObject::connect(&localControl, &galleond::LocalControl::lightingLedRequested, &lighting, [&lighting](int led, int red, int green, int blue) { static_cast<void>(lighting.SetLed(led, red, green, blue)); });
    QObject::connect(&localControl, &galleond::LocalControl::lightingLedsRequested, &lighting, [&lighting](const QList<int> &values) { static_cast<void>(lighting.SetLeds(values)); });
    // The veille tab of Bosun: lights off until morning, and the "Test" button of a screensaver video (no reply on this endpoint; the night shows in night-mode.json).
    QObject::connect(&localControl, &galleond::LocalControl::nightStartRequested, &controller, [&controller](int hour, int minute) { static_cast<void>(controller.StartNight(hour, minute)); });
    QObject::connect(&localControl, &galleond::LocalControl::nightEndRequested, &controller, [&controller] { controller.EndNight(); });
    QObject::connect(&localControl, &galleond::LocalControl::screensaverTestRequested, &controller, [&controller](const QString &video) { static_cast<void>(controller.TestScreensaver(video)); });
    QObject::connect(&localControl, &galleond::LocalControl::gamingRequested, &controller, [&controller] { controller.ShowGaming(); });
    QObject::connect(&localControl, &galleond::LocalControl::themeRequested, &controller, [&controller](const QString &page) { controller.ShowTheme(page); });
    QObject::connect(&localControl, &galleond::LocalControl::themePreviewRequested, &controller, [&controller](const QString &page) { static_cast<void>(controller.PreviewTheme(page)); });
    QObject::connect(&localControl, &galleond::LocalControl::profileRequested, &controller, [&controller](const QString &name) { static_cast<void>(controller.SetProfile(name)); });
    QObject::connect(&localControl, &galleond::LocalControl::profileStepRequested, &controller, [&controller](int steps) { static_cast<void>(controller.StepProfile(steps)); });
    QObject::connect(&localControl, &galleond::LocalControl::wallpaperRequested,
                     &controller, &galleond::ScreenController::SetWallpaper);
    QObject::connect(&localControl, &galleond::LocalControl::stopRequested,
                     &app, [] { QCoreApplication::quit(); });
#else
    if (!bus.registerObject(QStringLiteral("/org/galleoncore/Deck"), &controller, QDBusConnection::ExportAllSlots))
        qWarning() << "galleond: cannot export the D-Bus object";
    if (!bus.registerObject(QStringLiteral("/org/galleoncore/Keyboard"), &keyboard, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        qWarning() << "galleond: cannot export the keyboard D-Bus object";
    if (!bus.registerObject(QStringLiteral("/org/galleoncore/Lighting"), &lighting, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        qWarning() << "galleond: cannot export the lighting D-Bus object";
    galleond::KeySignalsBus keySignalsBus(keySignals);
    // The keys that other programs may light (off unless the person allowed it in Bosun: key-signals.json). Only these three methods, nothing is read back.
    if (!bus.registerObject(QStringLiteral("/org/galleoncore/KeySignals"), &keySignalsBus, QDBusConnection::ExportAllSlots))
        qWarning() << "galleond: cannot export the key signals D-Bus object";
#endif

    // Putting the lighting back after a restart, if the person asked for it (a checkbox in Bosun, off by default) AND galleond last ended properly with the
    // lighting on: after a crash, a freeze or a failure it stays off. The controller says how it stands (the memory, written by galleond only); the memory is read
    // and put back to "off" right now, so that a start that goes wrong is not repeated. Then the same Enable(true) as by hand, with all its refusals (the sleep
    // events, the watchdog): a refusal is only logged, and shown by Bosun in the state of the lighting. Nothing is written to the keyboard's memory.
    galleond::setUpLightingRestore(lighting, galleond::lightingRestorePath(), galleond::lightingMemoryPath()); // on every platform: not under a platform #if
    // The night for the keyboard: while it lasts the live lighting (if it is on, or when it is switched on) shows black and keeps the keys held. Connected before resume(),
    // which takes up a night that was going on, so that a lighting put back at the start is dark from its first picture.
    QObject::connect(&nightMode, &galleond::NightController::activeChanged, &lighting, [&lighting](bool active) { lighting.setNight(active); });
    lighting.setNight(nightMode.isActive());
    nightMode.resume(); // on every platform: a night that was going on when galleond stopped goes on (the end time is in its file)

    if (keyboardOnly) {
        if (parser.isSet(wallpaperOption))
            qWarning() << "galleond: --wallpaper is ignored in the keyboard-only mode";
    } else if (parser.isSet(wallpaperOption)) {
        if (!controller.SetWallpaper(parser.value(wallpaperOption)))
            qWarning() << "galleond: could not show" << parser.value(wallpaperOption);
    } else {
        controller.restore();
    }

    // Says when the daemon's thread was busy for a long time (it reads the dials too):
    // a timer that should fire every 50 ms and does not tells how long it was held up.
    QTimer stallWatch;
    QElapsedTimer sinceTick;
    sinceTick.start();
    stallWatch.setInterval(50);
    QObject::connect(&stallWatch, &QTimer::timeout, [&sinceTick] {
        if (sinceTick.elapsed() > 250)
            qInfo() << "galleond: the main thread was busy for" << sinceTick.elapsed() << "ms";
        sinceTick.restart();
    });
    stallWatch.start();
#ifdef Q_OS_WIN
    QTimer hidDiagnosticTimer;
    hidDiagnosticTimer.setInterval(5000);
    QObject::connect(&hidDiagnosticTimer, &QTimer::timeout, &app, [&recordHid, &deck] {
        const auto d = deck.diagnostics();
        QString summary;
        QTextStream out(&summary);
        out << "snapshot open=" << deck.isOpen() << " opens=" << d.opens << " closes=" << d.closes
            << " polls=" << d.polls << " empty=" << d.emptyReads << " readErrors=" << d.readErrors
            << " valid=" << d.validReports << " ignored=" << d.ignoredReports
            << " invalid=" << d.invalidReports << " events=" << d.events
            << " keepAlive=" << d.keepAlives << " keepAliveFailures=" << d.keepAliveFailures
            << " imageReports=" << d.imageReports << " imageFailures=" << d.imageFailures
            << " maxKeepAliveMs=" << d.longestKeepAliveMs
            << " maxImageReportMs=" << d.longestImageReportMs;
        recordHid(summary);
    });
    hidDiagnosticTimer.start();
#endif

    QQmlApplicationEngine engine;
    if (parser.isSet(previewOption)) {
        engine.setInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(&controller)}});
        engine.load(QUrl(QStringLiteral("qrc:/galleond/qml/Preview.qml")));
        if (engine.rootObjects().isEmpty())
            return 1;
    }

    return QGuiApplication::exec();
}
