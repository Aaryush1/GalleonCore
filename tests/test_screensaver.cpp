// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Bytes.h"
#include "Required.h"
#include "FakeTransport.h"

#include <PagesConfig.h>
#include <ScreenController.h>
#include <ScreenRenderer.h>
#include <ScreensaverController.h>
#include <ScreensaverSplitter.h>
#include <WallpaperCatalog.h>
#include <galleon/StreamDeck.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace galleond;
using galleon::StreamDeck;

namespace {

// Test geometry (millimetres, invented for the test): a 90 x 48 screen, keys of
// 18 x 18 with gaps of 4, 10 between the screen and the keys.
ScreensaverConfig testConfig(const QString &video = QStringLiteral("clip.mp4"))
{
    ScreensaverConfig config;
    config.videos = QStringList{video};
    config.idleMinutes = 1;
    config.fps = 10;
    config.hasGeometry = true;
    config.screenWidthMm = 90;
    config.screenHeightMm = 48;
    config.keyWidthMm = 18;
    config.keyHeightMm = 18;
    config.gapXMm = 4;
    config.gapYMm = 4;
    config.screenToKeysMm = 10;
    return config;
}

// A frame in which the screen is red, key N has its own colour, and the rest is black.
QImage paintedFrame(const ScreensaverSplitter &splitter)
{
    const QSize size = splitter.canvasSize();
    QImage image(size, QImage::Format_RGB888);
    image.fill(Qt::black);
    const double px = size.width() / 90.0;
    QPainter painter(&image);
    painter.fillRect(QRectF(0, 0, 90 * px, 48 * px), QColor(220, 20, 20));
    const double gridLeft = (90 - 62) / 2.0;
    for (int key = 0; key < 12; ++key) {
        const int column = key % 3;
        const int row = key / 3;
        painter.fillRect(QRectF((gridLeft + column * 22) * px, (58 + row * 22) * px, 18 * px, 18 * px),
                         QColor(key * 20, 100, 200));
    }
    return image;
}

bool near(QRgb a, QRgb b, int tolerance = 12)
{
    return qAbs(qRed(a) - qRed(b)) <= tolerance && qAbs(qGreen(a) - qGreen(b)) <= tolerance
           && qAbs(qBlue(a) - qBlue(b)) <= tolerance;
}

class FakeMedia : public MediaController
{
public:
    [[nodiscard]] State state() const override { return m_staleReads-- > 0 ? State::Stopped : m_state; }
    [[nodiscard]] NowPlaying nowPlaying() const override { return {}; }
    void playPause() override {}
    void next() override {}
    void previous() override {}
    void stop() override {}
    void changeVolume(int /*percent*/) override {}
    void seek(int /*seconds*/) override {}
    void setState(State state)
    {
        m_state = state;
        Q_EMIT stateChanged();
    }

    // A track that starts without a stateChanged: the first `reads` readings still say Stopped.
    void startPlayingSilentlyAfter(int reads)
    {
        m_state = State::Playing;
        m_staleReads = reads;
    }

private:
    State m_state = State::Stopped;
    mutable int m_staleReads = 0;
};

struct Fixture
{
    QTemporaryDir dir;
    FakeTransport *transport = nullptr;
    std::unique_ptr<StreamDeck> deck;
    FakeMedia media;
    std::unique_ptr<ScreensaverController> controller;
    ScreensaverConfig config = testConfig();

    Fixture()
    {
        auto fake = std::make_unique<FakeTransport>();
        transport = fake.get();
        deck = std::make_unique<StreamDeck>(std::move(fake));
        QVERIFY(deck->open());
        QFile video(dir.filePath("clip.mp4"));
        QVERIFY(video.open(QIODevice::WriteOnly));
        video.write("not really a video: the fake FFmpeg does not read it");
        video.close();

        // A stand-in for FFmpeg: it writes the same raw frame over and over.
        const ScreensaverSplitter splitter(config);
        const QImage frame = paintedFrame(splitter);
        QFile raw(dir.filePath("frame.raw"));
        QVERIFY(raw.open(QIODevice::WriteOnly));
        for (int y = 0; y < frame.height(); ++y) {
            const std::span<const std::uint8_t> row(frame.constScanLine(y), static_cast<std::size_t>(frame.width()) * 3);
            raw.write(bytesOf(row, 0, row.size()));
        }
        raw.close();
        QFile script(dir.filePath("fake-ffmpeg"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\nfor a in \"$@\"; do echo \"$a\" >> '" + dir.filePath("args.log").toUtf8()
                     + "'; done\nwhile :; do cat '" + dir.filePath("frame.raw").toUtf8() + "'; sleep 0.05; done\n");
        script.setPermissions(script.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
        script.close();

        controller = std::make_unique<ScreensaverController>(deck.get(), &media);
        controller->setFfmpegProgram(dir.filePath("fake-ffmpeg"));
    }

    void configure(const ScreensaverConfig &c) { controller->setConfig(c, dir.path()); }

    [[nodiscard]] int screenReports() const
    {
        int count = 0;
        for (const auto &r : transport->writes)
            count += r.size() > 3 && r[0] == 0x02 && r[1] == 0x0c ? 1 : 0;
        return count;
    }
    [[nodiscard]] QSet<int> keysDrawn() const
    {
        QSet<int> keys;
        for (const auto &r : transport->writes) {
            if (r.size() > 3 && r[0] == 0x02 && r[1] == 0x07)
                keys.insert(r[2]);
        }
        return keys;
    }
};

} // namespace

class TestScreensaver : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theCanvasIsAsWideAsTheScreenAndAsHighAsTheModule()
    {
        const ScreensaverSplitter splitter(testConfig());
        QVERIFY(splitter.isValid());
        QCOMPARE(splitter.canvasSize().width(), 720);
        QCOMPARE(splitter.canvasSize().height(), 1136); // 720 * 142 / 90
    }

    void theRegionsSayWhereTheScreenAndTheKeysFallInThePicture()
    {
        const ScreensaverSplitter splitter(testConfig());
        const auto regions = splitter.regions();
        // 8 pixels per millimetre (720 px for the 90 mm of the screen).
        QCOMPARE(regions.screen, QRectF(0, 0, 720, 384));
        QCOMPARE(regions.keys.at(0), QRectF(112, 464, 144, 144));  // first key: 14 mm in, 58 mm down
        QCOMPARE(regions.keys.at(1), QRectF(288, 464, 144, 144));  // one key and one gap to the right
        QCOMPARE(regions.keys.at(3), QRectF(112, 640, 144, 144));  // next row
        QCOMPARE(regions.keys.at(11), QRectF(464, 992, 144, 144)); // last key, its bottom is the picture's
        QCOMPARE(regions.keys.at(11).bottom(), static_cast<double>(splitter.canvasSize().height()));
    }

    void withoutGeometryThereAreNoRegions()
    {
        ScreensaverConfig config = testConfig();
        config.hasGeometry = false;
        const auto regions = ScreensaverSplitter(config).regions();
        QVERIFY(regions.screen.isEmpty());
        QVERIFY(regions.keys.at(0).isEmpty());
    }

    void withoutGeometryTheSplitterIsNotValid()
    {
        ScreensaverConfig config = testConfig();
        config.hasGeometry = false;
        QVERIFY(!ScreensaverSplitter(config).isValid());
        QVERIFY(!config.enabled());
    }

    void eachPartIsTheRegionBehindIt()
    {
        const ScreensaverSplitter splitter(testConfig());
        const auto parts = splitter.split(paintedFrame(splitter));
        QVERIFY(parts.isValid());
        QCOMPARE(parts.screen.size(), QSize(720, 384));
        QVERIFY(near(parts.screen.pixel(360, 190), qRgb(220, 20, 20)));
        QVERIFY(near(parts.screen.pixel(2, 2), qRgb(220, 20, 20)));
        for (int key = 0; key < 12; ++key) {
            QCOMPARE(parts.keys.at(static_cast<std::size_t>(key)).size(), QSize(160, 160));
            // The whole key is its colour: the gaps between keys are left out.
            const QRgb expected = qRgb(key * 20, 100, 200);
            QVERIFY2(near(parts.keys.at(static_cast<std::size_t>(key)).pixel(3, 3), expected), qPrintable(QString::number(key)));
            QVERIFY2(near(parts.keys.at(static_cast<std::size_t>(key)).pixel(80, 80), expected), qPrintable(QString::number(key)));
            QVERIFY2(near(parts.keys.at(static_cast<std::size_t>(key)).pixel(156, 156), expected), qPrintable(QString::number(key)));
        }
    }

    void aFrameOfAnotherSizeButTheSameProportionsIsCut()
    {
        const ScreensaverSplitter splitter(testConfig());
        const QImage big = paintedFrame(splitter).scaled(1440, 2272);
        QVERIFY(splitter.split(big).isValid());
        QVERIFY(!splitter.split(QImage(720, 700, QImage::Format_RGB888)).isValid()); // wrong proportions
        QVERIFY(!splitter.split(QImage()).isValid());
    }

    void theConfigIsParsedAndChecked()
    {
        const auto parse = [](const QJsonObject &saver) {
            QJsonObject root = QJsonDocument::fromJson(defaultPagesJson()).object();
            root.insert("screensaver", saver);
            return parsePagesConfig(QJsonDocument(root).toJson());
        };
        const QJsonObject geometry{{"screen_mm", QJsonArray{90, 48}}, {"key_mm", QJsonArray{18, 18}},
                                   {"gap_mm", QJsonArray{4, 4}}, {"screen_to_keys_mm", 10}};
        const auto good = parse({{"video", "clip.mp4"}, {"idle_minutes", 3}, {"fps", 12}, {"geometry", geometry}});
        QVERIFY2(good.config.has_value(), qPrintable(good.errors.join('\n')));
        QVERIFY(required(good.config).screensaver.enabled());
        QCOMPARE(required(good.config).screensaver.idleMinutes, 3);
        QCOMPARE(required(good.config).screensaver.fps, 12);

        // A video without geometry parses, but the screensaver is not enabled.
        const auto noGeometry = parse({{"video", "clip.mp4"}});
        QVERIFY(noGeometry.config.has_value());
        QVERIFY(!required(noGeometry.config).screensaver.enabled());

        QVERIFY(!parse({{"video", "clip.mp4"}, {"fps", 60}}).config.has_value());
        QVERIFY(!parse({{"video", "clip.mp4"}, {"idle_minutes", 0}}).config.has_value());
        QVERIFY(!parse({{"video", 3}}).config.has_value());
        QVERIFY(!parse({{"video", QJsonArray{}}}).config.has_value());
        QVERIFY(!parse({{"video", QJsonArray{"a.mp4", 3}}}).config.has_value());
        QVERIFY(!parse({{"video", ""}}).config.has_value());
        QJsonArray many;
        for (int i = 0; i <= MaxScreensaverVideos; ++i)
            many.append("a.mp4");
        QVERIFY(!parse({{"video", many}}).config.has_value());
        const auto list = parse({{"video", QJsonArray{"a.mp4", "b.mp4"}}, {"geometry", geometry}});
        QVERIFY2(list.config.has_value(), qPrintable(list.errors.join('\n')));
        QCOMPARE(required(list.config).screensaver.videos, (QStringList{"a.mp4", "b.mp4"}));
        QCOMPARE(required(list.config).screensaver.titles, (QStringList{"", ""}));

        // A video can have a title (a display name); an object has only these two fields.
        const auto titled = parse({{"video", QJsonArray{QJsonObject{{"file", "a.mp4"}, {"title", "Nuit gaming sous la lune rose"}},
                                                        "b.mp4"}},
                                   {"geometry", geometry}});
        QVERIFY2(titled.config.has_value(), qPrintable(titled.errors.join('\n')));
        QCOMPARE(required(titled.config).screensaver.videos, (QStringList{"a.mp4", "b.mp4"}));
        QCOMPARE(required(titled.config).screensaver.titles, (QStringList{"Nuit gaming sous la lune rose", ""}));
        QVERIFY(!parse({{"video", QJsonArray{QJsonObject{{"file", "a.mp4"}, {"name", "x"}}}}}).config.has_value());
        QVERIFY(!parse({{"video", QJsonArray{QJsonObject{{"title", "x"}}}}}).config.has_value());
        QVERIFY(!parse({{"video", QJsonArray{QJsonObject{{"file", "a.mp4"}, {"title", QString(61, 'x')}}}}}).config.has_value());
        QVERIFY(!parse({{"video", QString(500, 'x')}}).config.has_value());
        QVERIFY(!parse({{"colour", "red"}}).config.has_value());
        QVERIFY(!parse({{"geometry", QJsonObject{{"screen_mm", QJsonArray{90}}}}}).config.has_value());
        QVERIFY(!parse({{"geometry", QJsonObject{{"screen_mm", QJsonArray{0, 48}}, {"key_mm", QJsonArray{18, 18}},
                                                 {"gap_mm", QJsonArray{4, 4}}, {"screen_to_keys_mm", 10}}}}).config.has_value());
    }

    void afterTheIdleTimeTheVideoIsShownOnTheScreenAndTheKeys()
    {
        Fixture f;
        QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QVERIFY(!f.controller->isActive());
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QCOMPARE(active.count(), 1);
        QVERIFY(active.first().first().toBool());
        QTRY_VERIFY_WITH_TIMEOUT(f.screenReports() > 0 && f.keysDrawn().size() == 12, 5000);

        // FFmpeg was asked for the canvas size, at the configured rate, from the file only.
        QFile log(f.dir.filePath("args.log"));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QString args = QString::fromUtf8(log.readAll());
        QVERIFY(args.contains("scale=720:1136"));
        QVERIFY(args.contains("fps=10"));
        QVERIFY(args.contains("-protocol_whitelist\nfile"));
        QVERIFY(args.contains("-stream_loop\n-1"));
        QVERIFY(args.contains(f.dir.filePath("clip.mp4")));
    }

    void gameInhibitionWakesAndRestoresTheIdleDelay()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        f.controller->setInhibited(true);
        QVERIFY(f.controller->isInhibited());
        QVERIFY(!f.controller->isActive());
        f.controller->notifyActivity();
        f.configure(f.config); // configuration reload must not remove inhibition
        QTest::qWait(250);
        QVERIFY(!f.controller->isActive());
        f.controller->setInhibited(false);
        QVERIFY(!f.controller->isActive());
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
    }

    void aKeyPressWakesTheModule()
    {
        Fixture f;
        QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);

        f.transport->pendingReads.push_back([] {
            std::vector<std::uint8_t> report = keyReport(galleon::protocol::KeyCount, 0);
            report[4] = 1;
            return report;
        }());
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
        QCOMPARE(active.count(), 2);
        QVERIFY(!active.last().first().toBool());
    }

    void choosingAWallpaperWakesTheModule()
    {
        Fixture f;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, f.dir.path());
        const QString wallpaperRoot = f.dir.filePath(QStringLiteral("wallpapers"));
        QVERIFY(QDir().mkpath(wallpaperRoot + QStringLiteral("/style")));
        QImage picture(32, 32, QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(wallpaperRoot + QStringLiteral("/style/green.png")));
        const QString widget = QStringLiteral(GALLEON_SOURCE_WIDGETS) + QStringLiteral("/WallpaperClock.qml");
        ScreenRenderer renderer(widget);
        ScreenController screen(f.deck.get(), &renderer, WallpaperCatalog(wallpaperRoot), widget);
        QObject::connect(f.controller.get(), &ScreensaverController::activeChanged,
                         &screen, &ScreenController::setSuspended);
        QObject::connect(&screen, &ScreenController::wallpaperChanged,
                         f.controller.get(), &ScreensaverController::notifyActivity);

        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QVERIFY(!screen.SetWallpaper(QStringLiteral("style/green.png")));
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
        QCOMPARE(screen.wallpaper(), QStringLiteral("style/green.png"));
    }

    void aTrackPlayingKeepsTheScreensaverAway()
    {
        Fixture f;
        f.media.setState(MediaController::State::Playing);
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTest::qWait(600);
        QVERIFY(!f.controller->isActive());

        // ... unless it is allowed over a track.
        ScreensaverConfig allowed = f.config;
        allowed.whilePlaying = true;
        f.configure(allowed);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
    }

    void aTrackStartingWakesIt()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        f.media.setState(MediaController::State::Playing);
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
    }

    void aTrackStartingWhileTheDecoderLaunchesKeepsTheScreensaverOff()
    {
        Fixture f;
        QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        f.configure(f.config);
        f.media.startPlayingSilentlyAfter(1); // the idle check sees Stopped, the check at the start sees Playing
        f.controller->setIdleTimeoutMs(100);
        QTest::qWait(1000);
        QVERIFY(!f.controller->isActive());
        for (const QList<QVariant> &signal : std::as_const(active))
            QVERIFY2(!signal.at(0).toBool(), "the screensaver was lit over a playing track");
    }

    void aSuppliedVideoOfAnotherInstallationIsFoundInTheRunningOne()
    {
        const QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QDir(dir.path()).mkpath(QStringLiteral("now/share/galleoncore/screensavers"));
        const QString bundled = dir.filePath(QStringLiteral("now/share/galleoncore/screensavers"));
        QFile file(bundled + QStringLiteral("/Rain.mp4"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not really a video, but a file of a sane size");
        file.close();
        const QString base = dir.path();
        const QString expected = QFileInfo(file).absoluteFilePath();
        // The Setup's folder and a Windows path with backslashes, both gone: the file of the same name is the running installation's.
        const QString setup = QStringLiteral("C:/Users/p/AppData/Local/Programs/GalleonCore/share/galleoncore/screensavers/Rain.mp4");
        QCOMPARE(ScreensaverController::resolveVideoPath(setup, base, bundled), expected);
        QCOMPARE(ScreensaverController::resolveVideoPath(QString(setup).replace(QLatin1Char('/'), QLatin1Char('\\')), base, bundled), expected);
        // Nothing else is substituted: another folder, a name the running installation does not have, a parent-folder trick.
        QVERIFY(ScreensaverController::resolveVideoPath(QStringLiteral("/home/p/Videos/Rain.mp4"), base, bundled).isEmpty());
        QVERIFY(ScreensaverController::resolveVideoPath(QStringLiteral("/opt/g/share/galleoncore/screensavers/Other.mp4"), base, bundled).isEmpty());
        QVERIFY(ScreensaverController::resolveVideoPath(QStringLiteral("/opt/g/share/galleoncore/screensavers/../Rain.mp4"), base, bundled).isEmpty());
        QVERIFY(ScreensaverController::resolveVideoPath(setup, base, QString()).isEmpty());
        // A file that is there is used as it is, never replaced by the supplied one.
        QDir(dir.path()).mkpath(QStringLiteral("old/share/galleoncore/screensavers"));
        QFile mine(dir.filePath(QStringLiteral("old/share/galleoncore/screensavers/Rain.mp4")));
        QVERIFY(mine.open(QIODevice::WriteOnly));
        mine.write("mine");
        mine.close();
        QCOMPARE(ScreensaverController::resolveVideoPath(mine.fileName(), base, bundled), QFileInfo(mine).absoluteFilePath());
    }
    void aMissingOrWrongVideoLeavesTheScreensaverOff()
    {
        Fixture f;
        QSignalSpy const active(f.controller.get(), &ScreensaverController::activeChanged);
        ScreensaverConfig config = f.config;
        config.videos = QStringList{QStringLiteral("nothing-here.mp4")};
        f.configure(config);
        f.controller->setIdleTimeoutMs(100);
        QTest::qWait(500);
        QVERIFY(!f.controller->isActive());

        QFile text(f.dir.filePath("notes.txt")); // not a video extension
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("x");
        text.close();
        config.videos = QStringList{QStringLiteral("notes.txt")};
        f.configure(config);
        f.controller->setIdleTimeoutMs(100);
        QTest::qWait(500);
        QVERIFY(!f.controller->isActive());
        QCOMPARE(active.count(), 0);
    }

    void withoutGeometryNothingStarts()
    {
        Fixture f;
        ScreensaverConfig config = f.config;
        config.hasGeometry = false;
        f.configure(config);
        f.controller->setIdleTimeoutMs(100);
        QTest::qWait(500);
        QVERIFY(!f.controller->isActive());
    }

    void aRealVideoIsDecodedAndLoopedByFfmpeg()
    {
        if (QStandardPaths::findExecutable("ffmpeg").isEmpty())
            QSKIP("ffmpeg is not installed");
        Fixture f;
        // A 1 second vertical clip made of FFmpeg's own test pattern (no outside material).
        QProcess make;
        make.start("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", "testsrc2=size=270x480:rate=10:duration=1",
                              "-pix_fmt", "yuv420p", "-y", f.dir.filePath("real.mp4")});
        QVERIFY(make.waitForFinished(20000));
        if (make.exitCode() != 0)
            QSKIP("this ffmpeg cannot encode the test clip");
        f.controller->setFfmpegProgram("ffmpeg");
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"real.mp4"};
        f.configure(config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(f.screenReports() > 0 && f.keysDrawn().size() == 12, 10000);
        // The clip lasts one second: frames keep coming after it, so it loops.
        const int before = f.screenReports();
        QTest::qWait(2500);
        QVERIFY(f.screenReports() > before);
        QVERIFY(f.controller->isActive());
    }

    void reconfiguringWhileActiveLetsTheNewScreensaverStartByItself()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        ScreensaverConfig other = f.config;
        other.idleMinutes = f.config.idleMinutes + 1;
        f.configure(other);
        QVERIFY(!f.controller->isActive()); // the decoder is stopped: the state must say so
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
    }

    void aDecoderThatStopsIsRestartedWithoutLeavingTheScreensaver()
    {
        Fixture f;
        // The first run writes one frame and exits (a crash); the next ones loop like the normal stand-in.
        QFile script(f.dir.filePath("dying-ffmpeg"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\necho x >> '" + f.dir.filePath("runs.log").toUtf8() + "'\n"
                     "if [ \"$(wc -l < '" + f.dir.filePath("runs.log").toUtf8() + "')\" -le 1 ]; then cat '"
                     + f.dir.filePath("frame.raw").toUtf8() + "'; sleep 0.3; exit 1; fi\n"
                     "while :; do cat '" + f.dir.filePath("frame.raw").toUtf8() + "'; sleep 0.05; done\n");
        script.setPermissions(script.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
        script.close();
        f.controller->setFfmpegProgram(f.dir.filePath("dying-ffmpeg"));
        QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile(f.dir.filePath("runs.log")).size() >= 4, 5000); // it ran twice: the restart happened
        QTest::qWait(300);
        QVERIFY(f.controller->isActive()); // still on with the new decoder
        for (const QList<QVariant> &signal : std::as_const(active))
            QVERIFY2(signal.at(0).toBool(), "the module was told the screensaver ended during a restart");
    }

    void aFailingFfmpegGivesUpAndLeavesTheNormalScreen()
    {
        Fixture f;
        QFile script(f.dir.filePath("failing-ffmpeg"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\nexit 1\n");
        script.setPermissions(script.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
        script.close();
        f.controller->setFfmpegProgram(f.dir.filePath("failing-ffmpeg"));
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTest::qWait(1500);
        QVERIFY(!f.controller->isActive());
    }

    void aDecoderIgnoringTerminationDoesNotDelayWake()
    {
        Fixture f;
        QFile script(f.dir.filePath("fake-ffmpeg"));
        QVERIFY(script.open(QIODevice::ReadOnly));
        QByteArray contents = script.readAll();
        script.close();
        contents.replace("#!/bin/sh\n", "#!/bin/sh\ntrap '' TERM\n");
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(script.write(contents), contents.size());
        script.close();
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(50);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(f.transport->writes.size() > 10, 3000);
        f.controller->setIdleTimeoutMs(60000);
        QElapsedTimer elapsed;
        elapsed.start();
        f.controller->notifyActivity();
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 1000);
        QVERIFY2(elapsed.elapsed() < 500, "Waking waited for the decoder to stop");
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->findChildren<QProcess *>().isEmpty(), 4000);
    }

    void severalVideosTakeTurnsAtEachStart()
    {
        Fixture f;
        QFile second(f.dir.filePath("second.mp4"));
        QVERIFY(second.open(QIODevice::WriteOnly));
        second.write("x");
        second.close();
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "missing.mp4", "second.mp4"}; // a missing one is skipped
        f.configure(config);
        QSignalSpy const active(f.controller.get(), &ScreensaverController::activeChanged);
        const auto played = [&] {
            QFile log(f.dir.filePath("args.log"));
            return log.open(QIODevice::ReadOnly) ? QString::fromUtf8(log.readAll()) : QString();
        };
        for (int round = 0; round < 3; ++round) {
            f.controller->setIdleTimeoutMs(100);
            QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
            // The decoder is a script that logs what it was given, and waking stops it: wake only once it has written its
            // line, or on a slow machine it is stopped before and a clip is missing from the log.
            QTRY_VERIFY_WITH_TIMEOUT(played().count(QStringLiteral(".mp4")) > round, 3000);
            f.controller->notifyActivity(); // wake
            QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
        }
        const QString args = played();
        const qsizetype firstClip = args.indexOf("clip.mp4");
        const qsizetype secondClip = args.indexOf("second.mp4");
        QVERIFY(firstClip >= 0 && secondClip > firstClip); // clip, then second, then clip again
        QCOMPARE(args.count("clip.mp4"), 2);
        QCOMPARE(args.count("second.mp4"), 1);
    }

    // ---- the Test button of Bosun: a chosen video, now, for a short time ----

    void aTestShowsTheNamedVideoOnTheScreenAndTheKeysWithoutWaitingForTheIdleTime()
    {
        Fixture f;
        f.configure(f.config); // the idle time is minutes: only the test can start it now
        QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        QVERIFY(f.controller->test("clip.mp4"));
        QVERIFY(f.controller->isTesting());
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QVERIFY(active.first().first().toBool());
        QTRY_VERIFY_WITH_TIMEOUT(f.screenReports() > 0 && f.keysDrawn().size() == 12, 5000);
    }

    void aKeyPressEndsATest()
    {
        Fixture f;
        f.configure(f.config);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        f.transport->pendingReads.push_back([] {
            std::vector<std::uint8_t> report = keyReport(galleon::protocol::KeyCount, 0);
            report[4] = 1;
            return report;
        }());
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
        QVERIFY(!f.controller->isTesting());
    }

    void aTestEndsByItselfAfterItsDuration()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setTestDurationMs(300);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
        QVERIFY(!f.controller->isTesting());
    }

    void aTestIsRefusedWhileAGameKeepsTheModuleAwake()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setInhibited(true);
        QVERIFY(!f.controller->test("clip.mp4"));
        QVERIFY(!f.controller->isTesting());
        QTest::qWait(200);
        QVERIFY(!f.controller->isActive());
    }

    void aGameThatStartsDuringATestEndsIt()
    {
        Fixture f;
        f.configure(f.config);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        f.controller->setInhibited(true);
        QVERIFY(!f.controller->isActive());
        QVERIFY(!f.controller->isTesting());
    }

    void aTestIsRefusedWhileTheScreensaverAlreadyRuns()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QVERIFY(!f.controller->test("clip.mp4"));
        QVERIFY(!f.controller->isTesting());
        QVERIFY(f.controller->isActive()); // the running one is left alone
    }

    void onlyAVideoOfTheListCanBeTested()
    {
        Fixture f;
        QFile other(f.dir.filePath("other.mp4"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("x");
        other.close();
        f.configure(f.config); // the list holds clip.mp4 only
        QVERIFY(!f.controller->test("other.mp4"));       // a real video, but not one of the list
        QVERIFY(!f.controller->test(f.dir.filePath("other.mp4")));
        QVERIFY(!f.controller->test("/etc/passwd"));
        QVERIFY(!f.controller->test(QString()));
        QVERIFY(!f.controller->test("missing.mp4"));
        QVERIFY(!f.controller->isTesting());
        QVERIFY(!f.controller->isActive());
    }

    void aTestOfAnUnreadableVideoOfTheListIsRefused()
    {
        Fixture f;
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "missing.mp4"};
        f.configure(config);
        QVERIFY(!f.controller->test("missing.mp4"));
        QVERIFY(!f.controller->isTesting());
    }

    void theVideoOfAListIsFoundByItsNameOrItsFullPath()
    {
        const Fixture f;
        QCOMPARE(ScreensaverController::videoOfList(f.config, f.dir.path(), "clip.mp4"), f.dir.filePath("clip.mp4"));
        QCOMPARE(ScreensaverController::videoOfList(f.config, f.dir.path(), f.dir.filePath("clip.mp4")), f.dir.filePath("clip.mp4"));
        QVERIFY(ScreensaverController::videoOfList(f.config, f.dir.path(), "nothing.mp4").isEmpty());
        QVERIFY(ScreensaverController::videoOfList(f.config, f.dir.path(), QString()).isEmpty());
    }

    void aTestLeavesTheTurnOfTheVideosAndTheIdleScreensaverAlone()
    {
        Fixture f;
        QFile second(f.dir.filePath("second.mp4"));
        QVERIFY(second.open(QIODevice::WriteOnly));
        second.write("x");
        second.close();
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "second.mp4"};
        f.configure(config);
        const auto played = [&] {
            QFile log(f.dir.filePath("args.log"));
            return log.open(QIODevice::ReadOnly) ? QString::fromUtf8(log.readAll()) : QString();
        };
        QVERIFY(f.controller->test("second.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(played().contains("second.mp4"), 3000); // wake only once the decoder has written its line
        f.controller->notifyActivity(); // wake
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000);
        f.controller->setIdleTimeoutMs(100); // the real screensaver starts with the first video, as if no test had been
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(played().contains("clip.mp4"), 3000);
        QVERIFY(!f.controller->isTesting());
    }

    // ---- a test in progress gives way to the next one ----

    void aTestInProgressGivesWayToTheNextOneWithoutTheModuleBeingGivenBackInBetween()
    {
        Fixture f;
        QFile second(f.dir.filePath("second.mp4"));
        QVERIFY(second.open(QIODevice::WriteOnly));
        second.write("x");
        second.close();
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "second.mp4"};
        f.configure(config);
        const auto played = [&] {
            QFile log(f.dir.filePath("args.log"));
            return log.open(QIODevice::ReadOnly) ? QString::fromUtf8(log.readAll()) : QString();
        };
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(played().contains("clip.mp4"), 3000);
        const QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        QVERIFY(f.controller->test("second.mp4")); // the first one is still on the module
        QTRY_VERIFY_WITH_TIMEOUT(played().contains("second.mp4"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QVERIFY(f.controller->isTesting());
        for (const auto &signal : active)
            QVERIFY2(signal.first().toBool(), "the module was announced as free between the two tests");
    }

    void aTestAskedWhileTheFirstOneIsStillStartingTakesItsPlace()
    {
        Fixture f;
        QFile second(f.dir.filePath("second.mp4"));
        QVERIFY(second.open(QIODevice::WriteOnly));
        second.write("x");
        second.close();
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "second.mp4"};
        f.configure(config);
        QVERIFY(f.controller->test("clip.mp4"));
        QVERIFY(f.controller->test("second.mp4")); // right away: the decoder of the first is not up yet
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QVERIFY(f.controller->isTesting());
        const auto played = [&] {
            QFile log(f.dir.filePath("args.log"));
            return log.open(QIODevice::ReadOnly) ? QString::fromUtf8(log.readAll()) : QString();
        };
        QTRY_VERIFY_WITH_TIMEOUT(played().contains("second.mp4"), 3000);
    }

    void aRefusedTestLeavesTheTestThatRunsAlone()
    {
        Fixture f;
        f.configure(f.config);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        const QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        QVERIFY(!f.controller->test("other.mp4"));   // not one of the list
        QVERIFY(!f.controller->test("missing.mp4")); // not readable
        QVERIFY(!f.controller->test(QString()));
        const int before = f.screenReports();
        QTRY_VERIFY_WITH_TIMEOUT(f.screenReports() > before + 2, 5000); // and its decoder still draws: nothing was stopped for a request that was refused
        QVERIFY(f.controller->isActive());
        QVERIFY(f.controller->isTesting());
        QCOMPARE(active.count(), 0);
    }

    void anInputBetweenTwoTestsGivesTheModuleBackAndSaysSo()
    {
        // The first test is stopped and the next decoder is not up yet: an input then must end the whole thing and announce it, or the pages stay asleep.
        Fixture f;
        QFile second(f.dir.filePath("second.mp4"));
        QVERIFY(second.open(QIODevice::WriteOnly));
        second.write("x");
        second.close();
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "second.mp4"};
        f.configure(config);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QSignalSpy active(f.controller.get(), &ScreensaverController::activeChanged);
        QVERIFY(f.controller->test("second.mp4"));
        f.controller->notifyActivity(); // before the new decoder starts: handled on the next turn of the event loop
        QTRY_VERIFY_WITH_TIMEOUT(!active.isEmpty(), 3000);
        QVERIFY(!active.last().first().toBool());
        QVERIFY(!f.controller->isActive());
        QVERIFY(!f.controller->isTesting());
    }

    void theNextTestHasItsWholeTimeAndNotWhatIsLeftOfTheFirst()
    {
        Fixture f;
        QFile second(f.dir.filePath("second.mp4"));
        QVERIFY(second.open(QIODevice::WriteOnly));
        second.write("x");
        second.close();
        ScreensaverConfig config = f.config;
        config.videos = QStringList{"clip.mp4", "second.mp4"};
        f.configure(config);
        f.controller->setTestDurationMs(900);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        QTest::qWait(500);
        QVERIFY(f.controller->test("second.mp4")); // the first would end 400 ms from now
        QTest::qWait(650);                         // past the end of the first, well before the end of the next
        QVERIFY(f.controller->isActive());
        QTRY_VERIFY_WITH_TIMEOUT(!f.controller->isActive(), 3000); // and it does end
    }

    void aTrackPlayingDoesNotStopATestThatWasAskedFor()
    {
        Fixture f;
        f.configure(f.config); // a track keeps the screensaver away while it plays (whilePlaying is off)
        f.media.setState(MediaController::State::Playing);
        QVERIFY(f.controller->test("clip.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000);
        f.media.setState(MediaController::State::Playing); // a track starting while it shows: it is not what ends it either
        QTest::qWait(300);
        QVERIFY(f.controller->isActive());
        QVERIFY(f.controller->isTesting());
    }

    void aTestThatCannotStartDoesNotKeepTheRealScreensaverOff()
    {
        Fixture f;
        f.configure(f.config);
        f.controller->setFfmpegProgram(f.dir.filePath("no-such-ffmpeg"));
        QVERIFY(!f.controller->test("clip.mp4"));
        QVERIFY(!f.controller->isTesting());
        f.controller->setFfmpegProgram(f.dir.filePath("fake-ffmpeg"));
        f.controller->setIdleTimeoutMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(f.controller->isActive(), 3000); // not given up until the next input
    }
};

QTEST_MAIN(TestScreensaver)
#include "test_screensaver.moc"
