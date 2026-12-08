// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// galleond's live lighting component with a fake keyboard (FakeLiveKeyboard.h), a fake watchdog and a fake sleep. The
// clock is the test's: moving it forward is how the 3 s of listening pass without waiting. Never opens real hardware,
// never starts a process, and proves nothing about a real keyboard.

#include "FakeLiveKeyboard.h"
#include "AppearanceFile.h"
#include "BrightnessCurve.h"
#include "LightingAppearanceApplier.h"
#include "KeysFxApplier.h"
#include "ScreensaverFollower.h"
#include "LedPositions.h"
#include "SvgSamples.h"
#include "KeysFxFile.h"
#include "KeySignalsAccess.h"
#include "KeyGlowDriver.h"
#include "LightingGlowTarget.h"
#ifndef Q_OS_WIN
#include "HidrawKeyPressSource.h"
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <galleon/keyboard/ReactiveGlow.h>
#include "KeySignalsLocal.h"
#include "GameKeysLighting.h"
#include "KeySignalsService.h"
#include "LocalControl.h"
#include <QUuid>
#include "LightingController.h"
#include "FakeTransport.h"
#include "NightController.h"
#include "SessionEnding.h"
#include "LightingLevelScheduler.h"
#include "LightingRestore.h"
#include "LightingSkyDay.h"
#include "SkySun.h"

#include <galleon/StreamDeck.h>

#include <QMetaMethod>
#include <QSignalSpy>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QDateTime>
#include <QTimeZone>
#ifndef Q_OS_WIN
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingReply>
#include "KeySignalsBus.h"
#endif
#include <QTest>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using namespace galleond;
using fakelive::FakeDevice;
using galleon::keyboard::LiveClock;

namespace {

// What happened, in order, from several threads.
class Journal
{
public:
    void add(const std::string &entry)
    {
        const std::scoped_lock lock(m_mutex);
        m_entries.push_back(entry);
    }
    [[nodiscard]] std::vector<std::string> entries() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_entries;
    }
    [[nodiscard]] int count(const std::string &entry) const
    {
        const auto all = entries();
        return static_cast<int>(std::count(all.begin(), all.end(), entry));
    }
    // The position of the first such entry, or -1.
    [[nodiscard]] int first(const std::string &entry) const
    {
        const auto all = entries();
        const auto found = std::find(all.begin(), all.end(), entry);
        return found == all.end() ? -1 : static_cast<int>(found - all.begin());
    }

private:
    mutable std::mutex m_mutex;
    std::vector<std::string> m_entries;
};

class FakeWatchdog final : public WatchdogGuard
{
    Q_OBJECT

public:
    explicit FakeWatchdog(Journal &journal) : m_journal(journal) {}
    bool start(qint64 pid, QString *why) override
    {
        m_journal.add("watchdog.start");
        startedFor = pid;
        if (!works)
            *why = QStringLiteral("no watchdog here");
        return works;
    }
    void stop() override { m_journal.add("watchdog.stop"); }
    void die() { Q_EMIT died(); }

    bool works = true;
    qint64 startedFor = 0;

private:
    Journal &m_journal;
};

class FakePower final : public PowerEvents
{
    Q_OBJECT

public:
    explicit FakePower(Journal &journal) : m_journal(journal) {}
    bool available(QString *why) const override
    {
        if (!isAvailable)
            *why = QStringLiteral("no sleep events here");
        return isAvailable;
    }
    void holdSleep() override { m_journal.add("power.hold"); }
    void allowSleep() override { m_journal.add("power.allow"); }
    void sleep() { Q_EMIT aboutToSleep(); }
    void wake() { Q_EMIT resumed(); }

    bool isAvailable = true;

private:
    Journal &m_journal;
};

// Forwards to a device the test keeps, so the test sees what the worker thread did to it.
class SharedTransport final : public galleon::Transport
{
public:
    explicit SharedTransport(FakeDevice &device) : m_device(device) {}
    bool open() override { return m_device.open(); }
    void close() override { m_device.close(); }
    [[nodiscard]] bool isOpen() const override { return m_device.isOpen(); }
    [[nodiscard]] QString serialNumber() const override { return m_device.serialNumber(); }
    bool sendFeatureReport(std::span<const std::uint8_t> report) override { return m_device.sendFeatureReport(report); }
    bool write(std::span<const std::uint8_t> report) override { return m_device.write(report); }
    int read(std::span<std::uint8_t> buffer) override { return m_device.read(buffer); }

private:
    FakeDevice &m_device;
};

struct Rig
{
    Journal journal;
    FakeDevice device;
    FakeWatchdog watchdog{journal};
    FakePower power{journal};
    std::atomic<long long> clockMs{0};
    const LiveClock::time_point origin = LiveClock::now();
    bool keyboardPresent = true;
    std::unique_ptr<LightingController> controller;

    Rig()
    {
        controller = std::make_unique<LightingController>(
            [this]() -> std::unique_ptr<galleon::Transport> {
                journal.add("opener");
                if (!keyboardPresent)
                    return nullptr;
                return std::make_unique<SharedTransport>(device);
            },
            watchdog, power, [this] { return origin + std::chrono::milliseconds(clockMs.load()); });
    }
    void advance(long long ms) { clockMs += ms; }
    // What the keyboard holds, read while the worker thread may be using it.
    [[nodiscard]] int mode()
    {
        const std::scoped_lock lock(device.mutex);
        return device.mode;
    }
    [[nodiscard]] int frames()
    {
        const std::scoped_lock lock(device.mutex);
        return device.framesComplete;
    }
    [[nodiscard]] std::vector<std::uint8_t> frame()
    {
        const std::scoped_lock lock(device.mutex);
        return device.lastFrame;
    }
    [[nodiscard]] std::size_t reports()
    {
        const std::scoped_lock lock(device.mutex);
        return device.sent.size();
    }
    // Enable, let the 3 s of listening pass, and wait for the keys to be taken.
    void hold()
    {
        QVERIFY(controller->Enable(true).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(controller->state() == QStringLiteral("listening"), 3000);
        advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(controller->state() == QStringLiteral("holding"), 3000);
    }
};

// The follower: the keyboard side of the screensaver, fed by pictures and the start and end of the screensaver, with a clock and a choice of the test's own.
struct FollowerRig
{
    Rig rig;
    double seconds = 0.0;
    galleond::ScreensaverFollowChoice choice{.allow = true, .variation = 0};
    std::unique_ptr<galleond::ScreensaverFollower> follower;
    FollowerRig()
    {
        follower = std::make_unique<galleond::ScreensaverFollower>(
            *rig.controller, galleond::builtInLedPositions(), [this] { return choice; }, 1U, [this] { return seconds; });
    }
    static QByteArray picture(int width, int height, galleon::keyboard::Rgb colour)
    {
        QByteArray bytes;
        bytes.reserve(static_cast<qsizetype>(width) * height * 3);
        for (int i = 0; i < width * height; ++i)
            bytes.append(static_cast<char>(colour.red)).append(static_cast<char>(colour.green)).append(static_cast<char>(colour.blue));
        return bytes;
    }
};

// What the program says in its log while a test runs (qInfo, qWarning...), taken from any thread.
struct LogCapture
{
    std::mutex mutex;
    QStringList messages;
    static LogCapture &instance()
    {
        static LogCapture capture;
        return capture;
    }
    static void handler(QtMsgType /*type*/, const QMessageLogContext &/*context*/, const QString &message)
    {
        LogCapture &capture = instance();
        const std::scoped_lock lock(capture.mutex);
        capture.messages.append(message);
    }
};

// The colour of one LED in the last frame the keyboard received.
std::vector<std::uint8_t> ledColour(const std::vector<std::uint8_t> &frame, int led)
{
    if (frame.size() < galleon::keyboard::LiveFrameSize)
        return {};
    const std::size_t at = 2 + 3 * static_cast<std::size_t>(led);
    return {frame[at], frame[at + 1], frame[at + 2]};
}

// The clock of the sky for the tests: noon of the summer solstice in Paris (UTC+2).
QDateTime parisSolstice()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const QTimeZone summerTimeInParis = QTimeZone::fromSecondsAheadOfUtc(7200); // the form of Qt 6.5 and later
#else
    const QTimeZone summerTimeInParis(7200); // the form of Qt 6.4, which the CI builds with
#endif
    return {QDate(2026, 6, 21), QTime(12, 0), summerTimeInParis};
}

galleon::keyboard::Appearance skyAppearance(bool followSun, std::optional<galleon::keyboard::GeoPlace> place = std::nullopt)
{
    galleon::keyboard::Appearance appearance;
    appearance.base = galleon::keyboard::BaseType::Sky;
    appearance.skyAnimated = false; // the colours of the hour alone: the shimmer and the stars have their own tests
    appearance.followSun = followSun;
    appearance.skyPlace = place;
    return appearance;
}

void writeWidgetsPlace(const QString &path, double latitude, double longitude)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    out.write(QStringLiteral(R"({"version":1,"location":{"latitude":%1,"longitude":%2}})").arg(latitude, 0, 'f', 6).arg(longitude, 0, 'f', 6).toUtf8());
}

} // namespace

class TestLightingController : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aReleaseThatCannotBeConfirmedLeavesTheWatchdogRunning()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->active());
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.disconnected = true; // the keyboard stops answering: the release cannot be confirmed
        }
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        const auto entries = rig.journal.entries();
        QVERIFY2(std::find(entries.begin(), entries.end(), "watchdog.stop") == entries.end(),
                 "the watchdog must keep watching a keyboard that may still be in host mode");
    }

    void aKeyboardThatStopsAnsweringOnItsOwnLeavesTheWatchdogRunningToo()
    {
        Rig rig;
        rig.hold();
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.disconnected = true;
        }
        rig.advance(2000); // the worker notices by itself, before anyone asks to switch off
        QTRY_VERIFY_WITH_TIMEOUT(!rig.controller->active(), 5000);
        const auto entries = rig.journal.entries();
        QVERIFY2(std::find(entries.begin(), entries.end(), "watchdog.stop") == entries.end(),
                 "a read error is not proof that the keyboard was unplugged: its mode was never seen back at 1");
    }

    // ---- "lights off until morning" for the keyboard: black pictures, the keys still held ----

    static galleon::keyboard::Appearance colourAppearance()
    {
        galleon::keyboard::Appearance appearance;
        appearance.colour = {100, 200, 40};
        return appearance;
    }

    void theNightMakesTheKeysBlackWhileGalleondKeepsHoldingThemAndTheMorningBringsTheColourBack()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        rig.advance(300);
        rig.controller->setNight(true);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{0, 0, 0}), 3000);
        QCOMPARE(ledColour(rig.frame(), 0), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(ledColour(rig.frame(), 145), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(rig.mode(), 2); // still held by galleond: the keyboard does NOT fall back to its own (lit) profile
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        rig.advance(300);
        rig.controller->setNight(false);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

    // galleond --keyboard-only: the night is wired to the lighting as in main.cpp, and has no module. The keys go black and come back, the keyboard stays held,
    // and a fake module that is never given to anything gets no open and no report.
    void theNightOfAKeyboardOnlyDaemonDarkensTheKeysAndGoesToNoModule()
    {
        Rig rig;
        const QTemporaryDir dir;
        auto fakeModule = std::make_unique<FakeTransport>();
        const FakeTransport *moduleTransport = fakeModule.get();
        const galleon::StreamDeck module(std::move(fakeModule));
        NightController night(nullptr, dir.filePath("night-mode.json"), [] { return QDateTime(QDate(2026, 11, 22), QTime(23, 0)); });
        QObject::connect(&night, &NightController::activeChanged, rig.controller.get(), [&rig](bool active) { rig.controller->setNight(active); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        rig.advance(300);
        QVERIFY(night.start(7, 0)); // what the night-start action of the local endpoint does
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{0, 0, 0}), 3000);
        QCOMPARE(rig.mode(), 2); // still held
        rig.advance(300);
        night.end(); // night-end
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        QCOMPARE(moduleTransport->openAttempts, 0);
        QVERIFY(moduleTransport->writes.empty());
        QVERIFY(moduleTransport->featureReports.empty());
    }

    void aLightingSwitchedOnDuringTheNightStartsDarkFromItsFirstPicture()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setNight(true); // the night is on, the lighting is not
        QCOMPARE(rig.journal.count("opener"), 0); // nothing switches it on
        rig.hold();
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() > 0, 3000);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(rig.mode(), 2);
    }

    void aToolSceneIsNotShownDuringTheNightAndOneShownBeforeIsLetGo()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QVERIFY(rig.controller->SetLed(0x3a, 1, 2, 3)); // a tool lights one LED
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        rig.advance(300);
        rig.controller->setNight(true);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{0, 0, 0}), 3000); // the tool's scene is gone
        QVERIFY(!rig.controller->SetColor(255, 255, 255)); // and a new one is refused
        QVERIFY(!rig.controller->SetLed(0x3a, 255, 0, 0));
        rig.advance(300);
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 0x3a), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    // ---- key signals: a program lights one key; nothing comes back ----

    void aSignalLightsItsKeyOverTheAppearanceAndLeavesTheOthersAlone()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 60), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000); // F2 is LED 59
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{100, 200, 40}));                          // F1 is as it was
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{100, 200, 40}));
    }

    void aSignalIsRefusedWhileTheLightingIsOffAndNothingSwitchesItOn()
    {
        Rig rig;
        QVERIFY(!rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 60).isEmpty());
        QCOMPARE(rig.journal.count("opener"), 0);
        QVERIFY(!rig.controller->active());
    }

    void aSignalGoesOutByItselfWhenItsTimeIsOver()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 2), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.advance(2500);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

    void aSignalFollowsTheBrightnessInForce()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QVERIFY(rig.controller->setLevelOverride(500));
        QCOMPARE(rig.controller->setSignal("helper", "F2", 200, 100, 50, galleon::keyboard::SignalEffect::Steady, 600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 50, 25}), 3000);
    }

    void aSignalIsBlackDuringTheNightAndComesBackInTheMorning()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 3600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.advance(300);
        rig.controller->setNight(true);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{0, 0, 0}), 3000);
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F3", 0, 0, 255, galleon::keyboard::SignalEffect::Steady, 3600), QString()); // asked during the night
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{0, 0, 0})); // F3
        QCOMPARE(rig.mode(), 2);
        rig.advance(300);
        rig.controller->setNight(false);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{0, 0, 255}));
    }

    void aSignalIsKeptWhenAToolOrTheAppearanceChangesWhatIsUnderIt()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.advance(300);
        QVERIFY(rig.controller->SetColor(1, 2, 3));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{255, 160, 0}));
    }

    void clearingTakesTheSignalAwayAndTheKeyShowsWhatIsUnderIt()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 600), QString());
        QCOMPARE(rig.controller->setSignal("helper", "F3", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.advance(300);
        QVERIFY(rig.controller->clearSignals("helper", "F2"));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{255, 160, 0}));
        QVERIFY(!rig.controller->clearSignals("helper", "F2")); // nothing left to take away
        rig.advance(300);
        QVERIFY(rig.controller->clearSignals("helper"));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 60) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

    void aSignalStillOnWhenTheComputerWakesIsShownAgain()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 3600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.power.sleep();
        rig.power.wake();
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000);
        rig.advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
    }

    // ---- the reactive glow: a key that goes down glows under the finger, then fades ----

    static std::uint16_t glowLed() { return 59; } // the F2 key
    static std::vector<std::uint8_t> glowCyan() { return {0, 200, 255}; }
    static std::vector<std::uint8_t> pictureColour() { return {100, 200, 40}; }

    void aKeyThatWentDownGlowsAndTheGlowFadesBackToThePicture()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == glowCyan()), 3000);
        QCOMPARE(ledColour(rig.frame(), glowLed() + 1), pictureColour()); // only that key
        rig.advance(3000); // past the fade of 1.5 s
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == pictureColour()), 3000);
    }

    // ---- a `*.keys-fx` effect: the base moves with time; its glow style replaces the person's, and never switches the glow on ----

    static galleon::keyboard::KeysFx twoStepEffect()
    {
        galleon::keyboard::KeysFx effect;
        effect.name = "two steps";
        effect.duration = 10.0;
        effect.keyframes = {{0.0, {0, 0, 100}, galleon::keyboard::KeysFxBlend::Step}, {5.0, {0, 0, 200}, galleon::keyboard::KeysFxBlend::Step}};
        return effect;
    }
    static galleon::keyboard::KeysFx redGlowEffect()
    {
        galleon::keyboard::KeysFx effect = twoStepEffect();
        galleon::keyboard::KeysFxInstruction glow;
        glow.reaction = galleon::keyboard::KeysFxReaction::Glow;
        glow.colour = {255, 0, 0};
        effect.instructions.push_back(glow);
        return effect;
    }

    void anEffectMovesTheBaseWithTimeAndTheAppearanceComesBackWhenItIsTakenAway()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        QVERIFY(rig.controller->setKeysFx(twoStepEffect()));
        rig.hold();
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{0, 0, 100}), 3000);
        rig.advance(5000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{0, 0, 200}), 3000);
        QVERIFY(rig.controller->setKeysFx(std::nullopt));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == pictureColour()), 3000);
    }

    void aTextureGivesEachKeyItsOwnColourAndTheTextureFadesIntoTheNextOne()
    {
        galleon::keyboard::KeysFx effect;
        effect.name = "pictures";
        effect.duration = 10.0;
        effect.textures = {{"halves", svgsamples::LeftRedRightBlue}};
        effect.keyframes.emplace_back(0.0, galleon::keyboard::Rgb{0, 0, 0}, galleon::keyboard::KeysFxBlend::Step, "halves");
        effect.keyframes.emplace_back(5.0, galleon::keyboard::Rgb{0, 200, 0}, galleon::keyboard::KeysFxBlend::Step);
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setPositions({{59, 0, 0}, {60, 400, 0}}); // one at each end of the keyboard: the left key is in the red half, the right key in the blue one
        QVERIFY(rig.controller->setKeysFx(effect));
        rig.hold();
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 0, 0}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{0, 0, 255}));
        rig.advance(5000); // the second keyframe has no texture: every key has its colour
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{0, 200, 0}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{0, 200, 0}));
    }

    void anEffectThatDoesNotPassTheChecksIsRefusedAndNothingChanges()
    {
        Rig rig;
        QVERIFY(rig.controller->setKeysFx(twoStepEffect()));
        galleon::keyboard::KeysFx bad = twoStepEffect();
        bad.keyframes.clear();
        QVERIFY(!rig.controller->setKeysFx(bad));
        const auto &kept = rig.controller->keysFx();
        if (!kept) {
            QFAIL("the effect that was set before was lost");
            return;
        }
        QCOMPARE(kept->name, std::string("two steps"));
    }

    void theGlowOfAnEffectHasItsColourInPlaceOfThePersonsAndTheirColourComesBack()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        QVERIFY(rig.controller->setKeysFx(redGlowEffect()));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 0, 0}), 3000);
        rig.advance(3000);
        QVERIFY(rig.controller->setKeysFx(std::nullopt));
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == glowCyan()), 3000);
    }

    void aGlowAndARippleOfAnEffectPlayTogetherTheKeyGlowsAndTheRingSpreads()
    {
        galleon::keyboard::KeysFx effect = redGlowEffect();
        galleon::keyboard::KeysFxInstruction ripple;
        ripple.reaction = galleon::keyboard::KeysFxReaction::Ripple;
        ripple.colour = {0, 255, 0};
        effect.instructions.insert(effect.instructions.begin(), ripple); // the ring first, the glow drawn over it
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setPositions(rippleLeds());
        QVERIFY(rig.controller->setKeysFx(effect));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 0, 0}), 3000); // the glow, over the ring
        rig.advance(333);
        const std::vector<std::uint8_t> base{0, 0, 100}; // what the effect shows under the reactions
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 60) != base), 3000);                                         // the ring has reached the neighbour
        const auto neighbour = ledColour(rig.frame(), 60);
        QVERIFY(neighbour[1] > neighbour[0]);                                                                         // and it is green, not the red of the glow
    }

    void anEffectWithAReactionNeverSwitchesTheKeyDetectionOn()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        QVERIFY(rig.controller->setKeysFx(redGlowEffect()));
        QVERIFY(!rig.controller->keyGlow()); // the person did not choose it
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        rig.advance(100);
        QVERIFY(!rig.controller->keyGlow());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) != std::vector<std::uint8_t>{255, 0, 0}), 3000);
    }

    // ---- the ripple: the same key presses, but a ring spreads from the key over the keys around it ----

    // F2 at the origin, a key 100 mm away and another 400 mm away (the ring at 300 mm/s is at 100 mm after a third of a second).
    static std::vector<galleon::keyboard::LedPosition> rippleLeds() { return {{59, 0, 0}, {60, 100, 0}, {61, 400, 0}}; }

    void aRippleStartsAtTheKeyThenSpreadsToTheNeighbourAndLeavesTheKeyItself()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setPositions(rippleLeds());
        rig.controller->setKeyGlow(true);
        rig.controller->setKeyGlowRipple(galleon::keyboard::RippleSettings{});
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == glowCyan()), 3000); // at the moment of the press the key is the wave
        QCOMPARE(ledColour(rig.frame(), 60), pictureColour());                              // the ring has not reached it
        rig.advance(333);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 60) != pictureColour()), 3000);    // the ring is on the neighbour...
        QCOMPARE(ledColour(rig.frame(), glowLed()), pictureColour());                       // ...and has left the key, which a glow would still show
        QCOMPARE(ledColour(rig.frame(), 61), pictureColour());                              // and it is not on the far one yet
        rig.advance(3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 60) == pictureColour()), 3000);    // over after its duration
    }

    void aKeyWithoutAMeasuredPositionStartsNoRipple()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setPositions({{60, 100, 0}}); // no position for F2
        rig.controller->setKeyGlow(true);
        rig.controller->setKeyGlowRipple(galleon::keyboard::RippleSettings{});
        rig.hold();
        rig.advance(300);
        const auto before = ledColour(rig.frame(), glowLed());
        const auto neighbour = ledColour(rig.frame(), 60);
        rig.controller->touchKeyGlow(glowLed());
        rig.advance(333);
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), before);
        QCOMPARE(ledColour(rig.frame(), 60), neighbour);
    }

    void rippleSettingsThatAreNotValidAreThePlainGlow()
    {
        Rig rig;
        galleon::keyboard::RippleSettings bad;
        bad.speed = 5000;
        rig.controller->setKeyGlowRipple(bad);
        QVERIFY(!rig.controller->keyGlowRipple().has_value());
        rig.controller->setKeyGlowRipple(galleon::keyboard::RippleSettings{});
        QVERIFY(rig.controller->keyGlowRipple().has_value());
        rig.controller->setKeyGlowRipple(std::nullopt);
        QVERIFY(!rig.controller->keyGlowRipple().has_value());
    }

    void changingTheStyleForgetsTheWavesThatWereRunning()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setPositions(rippleLeds());
        rig.controller->setKeyGlow(true);
        rig.controller->setKeyGlowRipple(galleon::keyboard::RippleSettings{});
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == glowCyan()), 3000);
        rig.controller->setKeyGlowRipple(std::nullopt); // back to the plain glow, the clock did not move
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == pictureColour()), 3000);
        rig.controller->setKeyGlowRipple(galleon::keyboard::RippleSettings{}); // and to the ripple again: the wave of before does not come back
        rig.advance(100); // a wave of before would be on the key still, at a tenth of a second
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), pictureColour());
        rig.controller->touchKeyGlow(glowLed()); // and the lighting does answer a press now
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) != pictureColour()), 3000);
    }

    void theGlowIsOffUntilItIsSwitchedOnAndAKeyThatGoesDownShowsNothingThen()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        QVERIFY(!rig.controller->keyGlow());
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), pictureColour());
    }

    void aKeyThatGoesDownWhileTheLightingIsOffShowsNothingWhenItComesOn()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.controller->touchKeyGlow(glowLed()); // the lighting is off: nothing is kept
        rig.hold();
        rig.advance(300);
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), pictureColour());
    }

    void switchingTheGlowOffForgetsTheTouchesAtOnce()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == glowCyan()), 3000);
        rig.controller->setKeyGlow(false); // the clock did not move: the glow is not over, it was taken away
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == pictureColour()), 3000);
        rig.controller->setKeyGlow(true); // switching it on again does not bring the old touch back
        rig.advance(100);
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), pictureColour());
    }

    void whenTheLightingStopsTheTouchesAreForgottenAndTheChoiceStays()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == glowCyan()), 3000);
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QVERIFY(rig.controller->keyGlow()); // the choice is not the lighting's to change
        rig.hold();
        rig.advance(300);
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), pictureColour()); // a new lighting starts with no glow
    }

    void theGlowShowsTheColourThatWasChosenAndAnotherColourShowsAtTheNextKey()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.controller->setKeyGlowColour({255, 152, 0});
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 152, 0}), 3000);
        rig.advance(3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == pictureColour()), 3000);
        rig.controller->setKeyGlowColour({229, 57, 53}); // while the lighting is on
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{229, 57, 53}), 3000);
    }

    void theColourIsKeptWhileTheLightingIsOffAndGivenToTheNextLighting()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        QCOMPARE(rig.controller->keyGlowColour(), galleon::keyboard::DefaultGlowColour); // cyan until another is chosen
        rig.controller->setKeyGlow(true);
        rig.controller->setKeyGlowColour({255, 152, 0}); // the lighting is off
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 152, 0}), 3000);
        QVERIFY(rig.controller->Enable(false).isEmpty());
        rig.hold(); // a new lighting, a new worker: it is given the colour again
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 152, 0}), 3000);
    }

    void theGlowIsDarkInTheNightAsEverythingElse()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.controller->setNight(true);
        rig.hold();
        rig.advance(300);
        rig.controller->touchKeyGlow(glowLed());
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    void aSignalThatAnotherProgramAskedForStaysVisibleOverTheGlow()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        QCOMPARE(service.set(":1.7", "F2", 255, 160, 0, "steady", 600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.controller->touchKeyGlow(glowLed());
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), glowLed()), (std::vector<std::uint8_t>{255, 160, 0}));
    }

    void noMoreKeysGlowAtOnceThanTheBoardHolds()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.controller->setKeyGlow(true);
        rig.hold();
        rig.advance(300);
        QTest::qWait(200);
        const std::vector<std::uint8_t> before = rig.frame(); // not every LED shows the picture (some light no key): each is compared with itself
        for (std::uint16_t led = 4; led < 140; ++led)
            rig.controller->touchKeyGlow(led);
        QTest::qWait(400);
        int glowing = 0;
        for (int led = 4; led < 140; ++led) {
            if (ledColour(rig.frame(), led) != ledColour(before, led))
                ++glowing;
        }
        QCOMPARE(glowing, static_cast<int>(galleon::keyboard::MaxGlowing));
    }

#ifndef Q_OS_WIN
    // From the key report to the picture: the real source reads a node (a socket pair stands for it), the real driver decides, the real controller draws.
    void aKeyReportOfTheKeyboardMakesTheKeyGlowOnlyWhileThePersonAllowedItAndTheLightingIsOn()
    {
        std::vector<bool> traceSaid; // before the driver, which may call the hook as it is destroyed
        std::array<int, 2> fds{};
        QVERIFY(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, fds.data()) == 0);
        const int keyboardEnd = fds.at(0);
        const int sourceEnd = fds.at(1);
        const auto closeOurEnd = qScopeGuard([keyboardEnd] { close(keyboardEnd); });
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        galleond::HidrawKeyPressSource source([sourceEnd] { return sourceEnd; });
        galleond::LightingGlowTarget target(*rig.controller);
        std::atomic<bool> allowed{false};
        std::atomic<std::uint8_t> chosenRed{255};
        galleond::KeyGlowDriver driver(source, target, [&allowed, &chosenRed] { return galleond::KeyGlowChoice{allowed.load(), galleon::keyboard::Rgb{chosenRed.load(), 152, 0}}; });
        driver.setWatchingHook([&traceSaid](bool watching) { traceSaid.push_back(watching); });
        QObject::connect(rig.controller.get(), &galleond::LightingController::activeChanged, &driver, [&driver](bool) { driver.refresh(); });
        const auto sendF2 = [keyboardEnd] {
            std::array<std::uint8_t, 18> report{};
            report[0] = 1;  // the key report
            report[9] = 0x08; // F2: usage 0x3B = 59, bit 3 of the eighth byte of the bitmap
            return ::send(keyboardEnd, report.data(), report.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(report.size());
        };
        rig.hold();
        rig.advance(300);
        driver.refresh();
        QVERIFY(!source.watching()); // the lighting is on, but the person did not choose it: the node is not even opened
        QVERIFY(traceSaid.empty());
        allowed = true; // the person ticked the box in Bosun
        driver.refresh();
        QVERIFY(source.watching());
        QCOMPARE(traceSaid, (std::vector<bool>{true})); // the lighting trace is paused first
        QVERIFY(rig.controller->keyGlow());
        QVERIFY(sendF2());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{255, 152, 0}), 3000); // the colour the person chose, from the file
        rig.advance(3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == pictureColour()), 3000);
        chosenRed = 10; // another colour in the file shows at the next look, without anything being switched off and on
        driver.refresh();
        rig.advance(300);
        QVERIFY(sendF2());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == std::vector<std::uint8_t>{10, 152, 0}), 3000);
        rig.advance(3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), glowLed()) == pictureColour()), 3000);
        allowed = false; // unticked
        driver.refresh();
        QVERIFY(!source.watching());
        QVERIFY(!rig.controller->keyGlow());
        const std::array<std::uint8_t, 1> byte{0};
        QVERIFY(::send(keyboardEnd, byte.data(), byte.size(), MSG_NOSIGNAL) < 0); // the node was closed: nothing is read any more
        QTRY_COMPARE_WITH_TIMEOUT(traceSaid, (std::vector<bool>{true, false}), 4000);
    }

    void switchingTheLightingOffStopsReadingTheKeysAtOnce()
    {
        std::array<int, 2> fds{};
        QVERIFY(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, fds.data()) == 0);
        const int keyboardEnd = fds.at(0);
        const int sourceEnd = fds.at(1);
        const auto closeOurEnd = qScopeGuard([keyboardEnd] { close(keyboardEnd); });
        Rig rig;
        galleond::HidrawKeyPressSource source([sourceEnd] { return sourceEnd; });
        galleond::LightingGlowTarget target(*rig.controller);
        galleond::KeyGlowDriver driver(source, target, [] { return galleond::KeyGlowChoice{true, galleon::keyboard::DefaultGlowColour}; });
        QObject::connect(rig.controller.get(), &galleond::LightingController::activeChanged, &driver, [&driver](bool) { driver.refresh(); });
        rig.hold();
        driver.refresh();
        QVERIFY(source.watching());
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!source.watching(), 3000); // the lighting went off: the keys are not read
    }
#endif

    void theGlowAndWhatItNeedsAreNotOnTheBus()
    {
        const QMetaObject &meta = LightingController::staticMetaObject;
        for (int i = 0; i < meta.methodCount(); ++i) {
            const QString name = QString::fromLatin1(meta.method(i).name());
            QVERIFY2(!name.contains(QStringLiteral("glow"), Qt::CaseInsensitive), qPrintable(name));
            QVERIFY2(!name.contains(QStringLiteral("usage"), Qt::CaseInsensitive), qPrintable(name));
        }
        const QMetaObject &announcer = AppearanceAnnouncer::staticMetaObject;
        for (int i = 0; i < announcer.methodCount(); ++i)
            QVERIFY(!QString::fromLatin1(announcer.method(i).name()).contains(QStringLiteral("glow"), Qt::CaseInsensitive));
    }

    void whileKeysGlowTheLogDoesNotSayHowManyLedsAreLitBecauseThatWouldFollowTheTyping()
    {
        const auto count = [](bool glow) {
            {
                const std::scoped_lock lock(LogCapture::instance().mutex);
                LogCapture::instance().messages.clear();
            }
            const auto previous = qInstallMessageHandler(&LogCapture::handler);
            {
                Rig rig;
                if (!rig.controller->setAppearance(colourAppearance()))
                    return -1;
                rig.controller->setKeyGlow(glow);
                if (!rig.controller->Enable(true).isEmpty())
                    return -1;
                QTest::qWait(200);
                rig.advance(4000);
                QTest::qWait(400);
                rig.advance(300);
                QTest::qWait(300);
                rig.controller->touchKeyGlow(glowLed());
                QTest::qWait(300);
            }
            qInstallMessageHandler(previous);
            const std::scoped_lock lock(LogCapture::instance().mutex);
            return static_cast<int>(LogCapture::instance().messages.filter(QStringLiteral("lit LEDs")).size());
        };
        QVERIFY(count(false) > 0); // without the glow the picture is still said, as before
        QCOMPARE(count(true), 0);
    }

    // ---- key signals for other programs: the service (the door of the bus) ----

    void aProgramCannotLightKeysUnlessThePersonAllowedItAndNothingIsShown()
    {
        std::atomic<bool> allowed{false};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QVERIFY(!service.set(":1.7", "F2", 255, 160, 0, "steady", 60).isEmpty());
        QVERIFY(!service.clear(":1.7", "F2"));
        QVERIFY(!service.clearAll(":1.7"));
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{100, 200, 40}));
        allowed = true; // the person ticked the box
        QCOMPARE(service.set(":1.7", "F2", 255, 160, 0, "steady", 60), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
    }

    void aProgramsSignalsAreItsOwnAndAnotherProgramCannotTakeThemAway()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(service.set(":1.7", "F2", 255, 160, 0, "steady", 600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        QVERIFY(!service.clear(":1.8", "F2"));
        QVERIFY(!service.clearAll(":1.8"));
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{255, 160, 0}));
        rig.advance(300);
        QVERIFY(service.clear(":1.7", "F2"));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

    void noProgramCanUseTheNameKeptForTheGameModeToLightTakeAwayOrReplaceItsKeys()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        const QString name = QString::fromLatin1(galleon::keyboard::GameSignalClient);
        // the game lights F2 itself, the way galleond does
        QCOMPARE(rig.controller->setSignal(name, "F2", 255, 120, 0, galleon::keyboard::SignalEffect::Steady, 3600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 120, 0}), 3000);
        rig.advance(300);
        QVERIFY(!service.set(name, "F2", 0, 0, 255, "steady", 600).isEmpty()); // cannot replace it
        QVERIFY(!service.set(name, "F3", 0, 0, 255, "steady", 600).isEmpty()); // cannot add to it
        QVERIFY(!service.clear(name, "F2"));                                   // cannot take it away
        QVERIFY(!service.clearAll(name));
        service.senderGone(name);
        QTest::qWait(200);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{255, 120, 0}));
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{100, 200, 40}));
    }

    void theKeysOfTheRunningGameAreLitTheWholeGameAndGoWhenItEnds()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        const QString name = QString::fromLatin1(galleon::keyboard::GameSignalClient);
        galleond::GameKeysLighting game(
            [&rig, &name](const QString &key, int red, int green, int blue) {
                return rig.controller->setSignal(name, key, red, green, blue, galleon::keyboard::SignalEffect::Steady, galleon::keyboard::MaxSignalSeconds);
            },
            [&rig, &name] { rig.controller->clearSignals(name); });
        game.show(galleon::keyboard::GameKeys{{"F2", "F3"}, galleon::keyboard::Rgb{255, 120, 0}});
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 120, 0}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{255, 120, 0}));
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{100, 200, 40})); // F1 is not one of its keys
        rig.advance(300);
        game.show(std::nullopt); // the game ended
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{100, 200, 40}));
    }

    void aProgramThatLeavesTheBusHasItsSignalsTakenAway()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(service.set(":1.7", "F2", 255, 160, 0, "steady", 3600), QString());
        QCOMPARE(service.set(":1.8", "F3", 0, 0, 255, "steady", 3600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 60) == std::vector<std::uint8_t>{0, 0, 255}), 3000);
        rig.advance(300);
        service.senderGone(":1.7");
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        QCOMPARE(ledColour(rig.frame(), 60), (std::vector<std::uint8_t>{0, 0, 255})); // the other program is not touched
    }

    void switchingTheChoiceOffInBosunTakesTheSignalsAwayWithinTheSecond()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(service.set(":1.7", "F2", 255, 160, 0, "steady", 3600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        allowed = false;
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 4000);
        allowed = true; // ticking it again does not bring the old signal back
        QTest::qWait(1300);
        rig.advance(300);
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{100, 200, 40}));
    }

    void aProgramThatAsksTooOftenIsToldToWaitAndMayAskAgainAfterASecond()
    {
        std::atomic<bool> allowed{true};
        std::atomic<long long> ms{0};
        const auto origin = std::chrono::steady_clock::now();
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); },
                                            [&] { return origin + std::chrono::milliseconds(ms.load()); });
        rig.hold();
        for (int i = 0; i < galleond::MaxSignalRequestsPerSecond; ++i)
            QCOMPARE(service.set(":1.7", "F2", 1, 2, 3, "steady", 600), QString());
        QVERIFY(!service.set(":1.7", "F2", 1, 2, 3, "steady", 600).isEmpty());
        QVERIFY(!service.set(":1.8", "F3", 1, 2, 3, "steady", 600).isEmpty()); // the limit is for everyone together
        ms = 1000;
        QCOMPARE(service.set(":1.7", "F2", 1, 2, 3, "steady", 600), QString());
    }

    void anEffectThatIsNotKnownIsRefused()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        rig.hold();
        QVERIFY(!service.set(":1.7", "F2", 1, 2, 3, "rainbow", 60).isEmpty());
        QVERIFY(!service.set(":1.7", "F2", 1, 2, 3, "", 60).isEmpty());
        QVERIFY(!service.set(":1.7", "F2", 1, 2, 3, "Steady", 60).isEmpty()); // exactly the two words
        QCOMPARE(service.set(":1.7", "F2", 1, 2, 3, "pulse", 60), QString());
    }

    void breatheIsTakenAsAnEffectAndTheRefusalNamesAllThreeWords()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        rig.hold();
        QCOMPARE(service.set(":1.7", "F2", 1, 2, 3, "breathe", 60), QString());
        QVERIFY(!service.set(":1.7", "F2", 1, 2, 3, "Breathe", 60).isEmpty()); // exactly the three words
        QVERIFY(!service.set(":1.7", "F2", 1, 2, 3, "breathing", 60).isEmpty());
        const QString refusal = service.set(":1.7", "F2", 1, 2, 3, "rainbow", 60);
        QVERIFY(refusal.contains(QStringLiteral("steady")));
        QVERIFY(refusal.contains(QStringLiteral("pulse")));
        QVERIFY(refusal.contains(QStringLiteral("breathe")));
        QCOMPARE(service.set(":1.7", "F3", 1, 2, 3, "steady", 60), QString());
    }

    void aBreatheAskedOfTheServiceBreathesOnTheKeyboardOverFourSeconds()
    {
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(service.set(":1.7", "F2", 200, 100, 50, "breathe", 600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{200, 100, 50}), 3000); // F2 is LED 59: full when it was asked for
        rig.advance(2000); // half a cycle of 4 s: a fifth of the colour (a pulse would be at 60 % here, a steady signal at full)
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{40, 20, 10}), 3000);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{100, 200, 40})); // F1 is as it was
        rig.advance(2000); // a whole cycle: full again (a pulse would be at its lowest)
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{200, 100, 50}), 3000);
    }

    // ---- the same service reached through the local endpoint of Windows (no reply there) ----

    void aProgramOnTheLocalEndpointLightsAKeyOnlyWhenAllowedAndItsClearTakesItAway()
    {
        std::atomic<bool> allowed{false};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        galleond::LocalControl control;
        const QString endpoint = QStringLiteral("galleon-signals-e2e-") + QUuid::createUuid().toString(QUuid::Id128);
        QVERIFY(control.listen(endpoint));
        galleond::connectKeySignals(control, service);
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        galleond::LocalCommand ask{galleond::LocalAction::KeySignal, {}, {}};
        ask.client = QStringLiteral("assistant");
        ask.key = QStringLiteral("F2");
        ask.red = 255;
        ask.green = 160;
        ask.effect = QStringLiteral("steady");
        ask.seconds = 600;
        galleond::sendLocalCommand(endpoint, ask, &control); // not allowed yet: nothing is lit
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{100, 200, 40}));
        allowed = true;
        galleond::sendLocalCommand(endpoint, ask, &control);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        rig.advance(300);
        galleond::LocalCommand other{galleond::LocalAction::KeySignalClearAll, {}, {}};
        other.client = QStringLiteral("someone else");
        galleond::sendLocalCommand(endpoint, other, &control); // another name: the signal of "assistant" stays
        QTest::qWait(300);
        QCOMPARE(ledColour(rig.frame(), 59), (std::vector<std::uint8_t>{255, 160, 0}));
        galleond::LocalCommand clear{galleond::LocalAction::KeySignalClear, {}, {}};
        clear.client = QStringLiteral("assistant");
        clear.key = QStringLiteral("F2");
        galleond::sendLocalCommand(endpoint, clear, &control);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

#ifndef Q_OS_WIN
    void theBusObjectOffersTheThreeMethodsAndNothingElse()
    {
        const QMetaObject &meta = galleond::KeySignalsBus::staticMetaObject;
        QStringList methods;
        for (int i = meta.methodOffset(); i < meta.methodCount(); ++i)
            methods << QString::fromLatin1(meta.method(i).methodSignature());
        methods.sort();
        QCOMPARE(methods, (QStringList{"Clear(QString)", "ClearAll()", "Set(QString,int,int,int,QString,double)"}));
        QCOMPARE(meta.propertyCount(), meta.propertyOffset()); // no property
        for (int i = meta.methodOffset(); i < meta.methodCount(); ++i)
            QVERIFY2(meta.method(i).methodType() == QMetaMethod::Slot, "no signal on the bus");
    }

    void aProgramOnTheBusLightsAKeyAndLeavesTheBusAndItsKeyGoes()
    {
        QDBusConnection session = QDBusConnection::sessionBus();
        if (!session.isConnected())
            QSKIP("no session bus");
        std::atomic<bool> allowed{true};
        Rig rig;
        galleond::KeySignalsService service(*rig.controller, [&allowed] { return allowed.load(); });
        galleond::KeySignalsBus bus(service);
        QVERIFY(session.registerObject(QStringLiteral("/test/KeySignals"), &bus, QDBusConnection::ExportAllSlots));
        QVERIFY(session.registerService(QStringLiteral("org.galleoncore.KeySignalsTest")));
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        {
            const QDBusConnection other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("a-program"));
            QVERIFY(other.isConnected());
            QDBusInterface iface(QStringLiteral("org.galleoncore.KeySignalsTest"), QStringLiteral("/test/KeySignals"), QStringLiteral("org.galleoncore.KeySignals"), other);
            QVERIFY(iface.isValid());
            const QDBusPendingCall call = iface.asyncCall(QStringLiteral("Set"), QStringLiteral("F2"), 255, 160, 0, QStringLiteral("steady"), 3600.0);
            QTRY_VERIFY_WITH_TIMEOUT(call.isFinished(), 3000);
            const QDBusPendingReply<QString> reply = call;
            QVERIFY(reply.isValid());
            QCOMPARE(reply.value(), QString());
            QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
            rig.advance(300);
        }
        QDBusConnection::disconnectFromBus(QStringLiteral("a-program")); // the program is gone
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 4000);
        session.unregisterObject(QStringLiteral("/test/KeySignals"));
        session.unregisterService(QStringLiteral("org.galleoncore.KeySignalsTest"));
    }
#endif

    void switchingTheLightingOffLetsEverySignalGo()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        QCOMPARE(rig.controller->setSignal("helper", "F2", 255, 160, 0, galleon::keyboard::SignalEffect::Steady, 3600), QString());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{255, 160, 0}), 3000);
        QVERIFY(rig.controller->Enable(false).isEmpty());
        rig.hold(); // on again: the signal of before is not there
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() > 0, 3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

    void aSignalIsRefusedForABadColourAKeyThatIsNotOneAndAKeyWithoutAMeasuredLight()
    {
        Rig rig;
        rig.hold();
        using galleon::keyboard::SignalEffect;
        QVERIFY(!rig.controller->setSignal("helper", "F2", 256, 0, 0, SignalEffect::Steady, 60).isEmpty());
        QVERIFY(!rig.controller->setSignal("helper", "F2", 0, -1, 0, SignalEffect::Steady, 60).isEmpty());
        QVERIFY(!rig.controller->setSignal("helper", "Banana", 1, 1, 1, SignalEffect::Steady, 60).isEmpty());
        QVERIFY(!rig.controller->setSignal("helper", "", 1, 1, 1, SignalEffect::Steady, 60).isEmpty());
        QVERIFY(!rig.controller->setSignal("", "F2", 1, 1, 1, SignalEffect::Steady, 60).isEmpty());
        QVERIFY(!rig.controller->setSignal("helper", "F2", 1, 1, 1, SignalEffect::Steady, 0).isEmpty());
        QVERIFY(!rig.controller->setSignal("helper", "F2", 1, 1, 1, SignalEffect::Steady, 90000).isEmpty());
        rig.controller->setKeyMap({}); // nothing measured: nothing is guessed
        QVERIFY(!rig.controller->setSignal("helper", "F2", 1, 1, 1, SignalEffect::Steady, 60).isEmpty());
    }

    void keySignalsAreNotOnTheBusAndNothingReadsThemBack()
    {
        // The pipe is not opened to other programs before its security review (AGENTS.md rules 6 to 8): nothing of it is a slot or a signal, so nothing is
        // on the bus, and no method of the controller gives a signal or a key back.
        const QMetaObject &meta = LightingController::staticMetaObject;
        for (int i = meta.methodOffset(); i < meta.methodCount(); ++i) {
            const QByteArray name = meta.method(i).name().toLower();
            QVERIFY2(!name.contains("signal") && !name.contains("pressed") && !name.contains("keys"), name.constData());
        }
    }

    void theCurveOfTheDayCannotLiftTheNightAndItsLevelCountsAgainInTheMorning()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.advance(300);
        rig.controller->setNight(true);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{0, 0, 0}), 3000);
        rig.advance(300);
        QVERIFY(rig.controller->setLevelOverride(1000)); // the curve of the day says full: it is kept, not shown
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{0, 0, 0}));
        rig.advance(300);
        QVERIFY(rig.controller->setLevelOverride(500)); // and a later level too
        rig.advance(300);
        rig.controller->setNight(false);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{50, 100, 20}), 3000); // the morning shows the level of the curve
    }

    void aWakeFromSleepDuringTheNightTakesTheKeysAgainInBlack()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        rig.controller->setNight(true);
        rig.power.sleep();
        rig.power.wake();
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000);
        rig.advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        rig.advance(300);
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() > 0, 3000);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(rig.mode(), 2);
    }

    void theGreenRainOnTheKeyboardIsDarkDuringTheNight()
    {
        Rig rig;
        rig.hold();
        rig.controller->setNight(true);
        QVERIFY(rig.controller->setMatrixRain(true));
        rig.advance(300);
        QTest::qWait(200);
        for (const int led : {0, 58, 100, 145})
            QCOMPARE(ledColour(rig.frame(), led), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    void theNightNeverSwitchesTheLightingOnOrWritesTheKeyboardsOwnBrightness()
    {
        Rig rig;
        rig.controller->setNight(true);
        rig.controller->setNight(false);
        rig.controller->setNight(true);
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.journal.count("opener"), 0);
        QCOMPARE(rig.reports(), std::size_t{0}); // nothing was sent to the keyboard at all
    }

    // ---- what the controller says to the memory that decides whether the lighting is put back at the next start ----

    static void hookInto(Rig &rig, std::vector<LightingMemory> &said)
    {
        rig.controller->setRememberHook([&said](LightingMemory memory) { said.push_back(memory); });
    }

    void aLightingThatIsSwitchedOnIsRememberedAsRunningNotAsCleanSoACrashIsNotRestored()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.hold();
        QCOMPARE(said.size(), std::size_t{1});
        QVERIFY(said.front() == LightingMemory::Running);
    }

    void aLightingSwitchedOffByHandIsRememberedAsOff()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.hold();
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QVERIFY(said.back() == LightingMemory::Off);
    }

    void aLightingStillOnWhenGalleondEndsProperlyIsRememberedAsACleanExit()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.hold();
        rig.controller.reset(); // galleond ends: the keys are given back first
        QVERIFY(!said.empty());
        QVERIFY(said.back() == LightingMemory::CleanExit);
        QCOMPARE(rig.mode(), 1); // and they were confirmed back
    }

    void aLightingOffWhenGalleondEndsLeavesTheMemoryOff()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.controller.reset(); // never switched on
        QVERIFY(said.empty()); // nothing is said: the memory stays as the start left it (off)
    }

    void galleondEndingWithAKeyboardThatCannotBeConfirmedBackIsNotACleanExit()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.hold();
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.disconnected = true; // the release cannot be confirmed
        }
        rig.controller.reset();
        QVERIFY(said.back() == LightingMemory::Off);
    }

    void aWatchdogThatEndsLeavesItRememberedAsOff()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.hold();
        rig.watchdog.die();
        QVERIFY(!rig.controller->active());
        QVERIFY(said.back() == LightingMemory::Off);
        rig.controller.reset(); // and ending galleond afterwards does not make it clean: it was off already
        QVERIFY(said.back() == LightingMemory::Off);
    }

    void aWatchdogThatEndsWhileTheSessionIsEndingIsANormalShutdownAndLeavesItRememberedAsClean()
    {
        // Windows stops the watchdog together with everything else, before galleond: seen on a real shutdown (the lighting was not put back at the next start).
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        std::atomic<bool> ending{true};
        rig.controller->setSessionEndingCheck([&ending] { return ending.load(); });
        rig.hold();
        QCOMPARE(rig.mode(), 2);
        rig.watchdog.die();
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.mode(), 1); // the keys were given back all the same
        QVERIFY(said.back() == LightingMemory::CleanExit);
        QVERIFY(rig.journal.count("watchdog.stop") >= 1); // and the watchdog is let go, as for any confirmed release
    }

    void aWatchdogThatEndsWhileTheSessionIsNotEndingStaysAFailureEvenWithTheCheckSetAndAfterTheGrace()
    {
        std::vector<LightingMemory> said;
        Rig rig;
        hookInto(rig, said);
        rig.controller->setSessionEndingCheck([] { return false; });
        rig.controller->setSessionEndGrace(10, 5);
        rig.hold();
        rig.watchdog.die();
        QVERIFY(!rig.controller->active());
        QVERIFY(said.back() == LightingMemory::Off);
        QTest::qWait(250); // well past the grace (5 looks of 10 ms): still a failure
        QVERIFY(said.back() == LightingMemory::Off);
    }

    void aWatchdogThatEndsJustBeforeTheSystemAnnouncesTheEndOfTheSessionIsStillRememberedAsClean()
    {
        // Seen on a real restart: the check was still false at the instant the watchdog died; the session was announced a moment later.
        std::vector<LightingMemory> said;
        Rig rig;
        hookInto(rig, said);
        std::atomic<bool> ending{false};
        rig.controller->setSessionEndingCheck([&ending] { return ending.load(); });
        rig.controller->setSessionEndGrace(20, 100);
        rig.hold();
        rig.watchdog.die();
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.mode(), 1);                         // the keys are given back at once, whatever comes next
        QVERIFY(said.back() == LightingMemory::Off);     // and it is a failure until the session is announced
        QVERIFY(rig.controller->state() == QStringLiteral("off"));
        ending = true;
        QTRY_VERIFY_WITH_TIMEOUT(said.back() == LightingMemory::CleanExit, 3000);
    }

    void theLateEndOfTheSessionIsNotTakenIntoAccountOnceTheLightingIsOnAgain()
    {
        std::vector<LightingMemory> said;
        Rig rig;
        hookInto(rig, said);
        std::atomic<bool> ending{false};
        rig.controller->setSessionEndingCheck([&ending] { return ending.load(); });
        rig.controller->setSessionEndGrace(20, 100);
        rig.hold();
        rig.watchdog.die();
        QVERIFY(rig.controller->Enable(true).isEmpty()); // someone switches it on again
        ending = true;
        QTest::qWait(200);
        QVERIFY(said.back() == LightingMemory::Running); // not turned into a clean exit of the previous end
    }

    void theEndOfTheSessionIsNeverReportedOnALinuxMachine()
    {
        QVERIFY(!galleond::sessionIsEnding());
    }

    void aKeyboardThatStopsAnsweringLeavesItRememberedAsOff()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.hold();
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.disconnected = true;
        }
        rig.advance(2000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.controller->active(), 5000);
        QVERIFY(said.back() == LightingMemory::Off);
    }

    void aSwitchingOnThatIsRefusedSaysNothingToTheMemory()
    {
        std::vector<LightingMemory> said; // before the rig: the controller says its last word when the rig ends
        Rig rig;
        hookInto(rig, said);
        rig.power.isAvailable = false;
        QVERIFY(!rig.controller->Enable(true).isEmpty());
        rig.watchdog.works = false;
        rig.power.isAvailable = true;
        QVERIFY(!rig.controller->Enable(true).isEmpty());
        QVERIFY(said.empty()); // nothing started: nothing to remember
    }

    void aConfirmedReleaseStopsTheWatchdog()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->Enable(false).isEmpty());
        const auto entries = rig.journal.entries();
        QVERIFY(std::find(entries.begin(), entries.end(), "watchdog.stop") != entries.end());
        QCOMPARE(rig.mode(), 1);
    }

    void nothingHappensUntilItIsAskedFor()
    {
        Rig rig;
        QTest::qWait(150);
        QVERIFY(rig.journal.entries().empty());
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.reports(), std::size_t{0});
    }

    void withoutSleepEventsItIsRefusedAndNothingIsStartedOrOpened()
    {
        Rig rig;
        rig.power.isAvailable = false;
        const QSignalSpy active(rig.controller.get(), &LightingController::activeChanged);
        const QString answer = rig.controller->Enable(true);
        QVERIFY(!answer.isEmpty());
        QCOMPARE(rig.journal.count("watchdog.start"), 0);
        QCOMPARE(rig.journal.count("opener"), 0);
        QCOMPARE(rig.journal.count("power.hold"), 0);
        QCOMPARE(active.size(), 0);
        QVERIFY(!rig.controller->active());
    }

    void withoutAWorkingWatchdogItIsRefusedAndTheKeyboardIsNeverOpened()
    {
        Rig rig;
        rig.watchdog.works = false;
        const QString answer = rig.controller->Enable(true);
        QCOMPARE(answer, QStringLiteral("no watchdog here"));
        QCOMPARE(rig.journal.count("watchdog.start"), 1);
        QCOMPARE(rig.journal.count("opener"), 0); // the keyboard was not touched
        QCOMPARE(rig.journal.count("power.hold"), 0);
        QCOMPARE(rig.reports(), std::size_t{0});
        QVERIFY(!rig.controller->active());
    }

    void theWatchdogIsStartedForThisProcessBeforeTheKeyboardIsOpened()
    {
        Rig rig;
        QVERIFY(rig.controller->Enable(true).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(rig.journal.count("opener") == 1, 3000);
        QCOMPARE(rig.watchdog.startedFor, QCoreApplication::applicationPid());
        QVERIFY(rig.journal.first("watchdog.start") >= 0);
        QVERIFY(rig.journal.first("watchdog.start") < rig.journal.first("opener"));
        QVERIFY(rig.journal.first("power.hold") < rig.journal.first("opener")); // the system waits for us before we start
    }

    void nothingIsSentWhileItListensAndTheKeysAreTakenAfterThreeSeconds()
    {
        Rig rig;
        QVERIFY(rig.controller->Enable(true).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000);
        QTest::qWait(200);
        QCOMPARE(rig.reports(), std::size_t{0});
        rig.advance(2900);
        QTest::qWait(200);
        QCOMPARE(rig.reports(), std::size_t{0}); // 2.9 s: still listening
        rig.advance(200);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        QCOMPARE(rig.mode(), 2);
    }

    void everyKeyIsDarkUntilAColourIsAskedFor()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() >= 1, 3000);
        for (const int led : {0, 0x3a, 100, 145})
            QCOMPARE(ledColour(rig.frame(), led), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    void aColourIsShownOnEveryKey()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QVERIFY(rig.controller->SetColor(10, 20, 30));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{10, 20, 30}), 3000);
        QCOMPARE(ledColour(rig.frame(), 0), (std::vector<std::uint8_t>{10, 20, 30}));
        QCOMPARE(ledColour(rig.frame(), 145), (std::vector<std::uint8_t>{10, 20, 30}));
    }

    void aColourOutOfRangeIsRefusedAndTheLastOneStays()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QVERIFY(!rig.controller->SetColor(256, 0, 0));
        QVERIFY(!rig.controller->SetColor(0, -1, 0));
        QVERIFY(rig.controller->SetColor(1, 2, 3));
    }

    void oneLedCanBeLitAloneForTheCalibrationOfTheKeyMap()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QVERIFY(rig.controller->SetLed(0x3a, 1, 2, 3));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        QCOMPARE(ledColour(rig.frame(), 0), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(ledColour(rig.frame(), 0x3b), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(ledColour(rig.frame(), 145), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    void aColourAfterOneLedGoesBackToEveryKey()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->SetLed(5, 9, 9, 9));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 5) == std::vector<std::uint8_t>{9, 9, 9}), 3000);
        rig.advance(200); // the frames are paced on the test's clock: a second one needs time to have passed
        QVERIFY(rig.controller->SetColor(7, 8, 9));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{7, 8, 9}), 3000);
    }

    void aLedOrAColourOutOfRangeIsRefusedForOneLed()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QVERIFY(!rig.controller->SetLed(146, 1, 1, 1));
        QVERIFY(!rig.controller->SetLed(-1, 1, 1, 1));
        QVERIFY(!rig.controller->SetLed(5, 256, 0, 0));
        QVERIFY(rig.controller->SetLed(145, 1, 1, 1));
    }

    void anAppearanceSetBeforeSwitchingOnIsWhatTheKeysShowWhenTheyAreTaken()
    {
        Rig rig;
        galleon::keyboard::Appearance appearance;
        appearance.colour = {10, 20, 30};
        QVERIFY(rig.controller->setAppearance(appearance)); // asked for while the lighting is off: kept for the start
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{10, 20, 30}), 3000); // F1 lights something
        QCOMPARE(ledColour(rig.frame(), 0), (std::vector<std::uint8_t>{0, 0, 0}));                             // LED 0 lights nothing: no place, dark
    }

    void changingTheAppearanceWhileTheLightingIsOnChangesTheKeys()
    {
        Rig rig;
        rig.hold();
        galleon::keyboard::Appearance first;
        first.colour = {1, 2, 3};
        QVERIFY(rig.controller->setAppearance(first));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        rig.advance(200); // the frames are paced on the test's clock
        galleon::keyboard::Appearance second;
        second.colour = {7, 8, 9};
        second.retouches = {{4, {255, 255, 255}}};
        QVERIFY(rig.controller->setAppearance(second));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{7, 8, 9}), 3000);
        QCOMPARE(ledColour(rig.frame(), 4), (std::vector<std::uint8_t>{255, 255, 255})); // the retouch is over the base
    }

    void aRainbowThatMovesChangesTheFramesWithTheClockAndAFixedOneDoesNot()
    {
        Rig rig;
        rig.hold();
        galleon::keyboard::Appearance moving;
        moving.base = galleon::keyboard::BaseType::Rainbow;
        moving.rainbowSpeed = 1000; // one turn a second
        QVERIFY(rig.controller->setAppearance(moving));
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() >= 1, 3000);
        const auto before = rig.frame();
        for (int i = 0; i < 6; ++i) { // 6 steps of 60 ms: a third of a turn
            rig.advance(60);
            QTest::qWait(120);
        }
        QVERIFY(rig.frame() != before);
        // A fixed rainbow sends nothing more once it is shown.
        rig.advance(200);
        galleon::keyboard::Appearance fixed;
        fixed.base = galleon::keyboard::BaseType::Rainbow;
        QVERIFY(rig.controller->setAppearance(fixed));
        QTest::qWait(200);
        const int framesNow = rig.frames();
        for (int i = 0; i < 5; ++i) {
            rig.advance(100);
            QTest::qWait(120);
        }
        QCOMPARE(rig.frames(), framesNow);
    }

    void theSceneOfAToolIsOverTheAppearanceUntilTheAppearanceIsSetAgain()
    {
        Rig rig;
        rig.hold();
        galleon::keyboard::Appearance appearance;
        appearance.colour = {40, 50, 60};
        QVERIFY(rig.controller->setAppearance(appearance));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{40, 50, 60}), 3000);
        rig.advance(200);
        QVERIFY(rig.controller->SetLed(0x3a, 1, 2, 3)); // a tool lights one LED alone
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        QCOMPARE(ledColour(rig.frame(), 4), (std::vector<std::uint8_t>{0, 0, 0})); // and the rest is dark, not the appearance
        rig.advance(200);
        QVERIFY(rig.controller->setAppearance(appearance)); // asked for again: the tool is let go
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 4) == std::vector<std::uint8_t>{40, 50, 60}), 3000);
    }

    void anAppearanceThatIsNotValidIsRefusedAndTheOneBeforeStays()
    {
        Rig rig;
        rig.hold();
        galleon::keyboard::Appearance good;
        good.colour = {9, 9, 9};
        QVERIFY(rig.controller->setAppearance(good));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{9, 9, 9}), 3000);
        galleon::keyboard::Appearance wild;
        wild.level = 5000;
        QVERIFY(!rig.controller->setAppearance(wild));
        rig.advance(200);
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{9, 9, 9}));
        QCOMPARE(rig.controller->appearance().colour.red, std::uint8_t{9});
    }

    void theAppearanceIsShownAgainWhenTheKeysAreTakenBackAfterASleep()
    {
        Rig rig;
        galleon::keyboard::Appearance appearance;
        appearance.colour = {11, 22, 33};
        QVERIFY(rig.controller->setAppearance(appearance));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{11, 22, 33}), 3000);
        rig.power.sleep();
        QCOMPARE(rig.mode(), 1);
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.lastFrame.clear(); // what the keyboard showed is gone with the keys
        }
        rig.power.wake();
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000);
        rig.advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{11, 22, 33}), 3000);
    }

    void theAppearanceIsShownAgainWhenTheWebHubLeavesAndTheKeysAreTakenBack()
    {
        Rig rig;
        galleon::keyboard::Appearance appearance;
        appearance.colour = {70, 80, 90};
        QVERIFY(rig.controller->setAppearance(appearance));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{70, 80, 90}), 3000);
        rig.device.webHubTakes(); // the Web Hub takes the keyboard to its own mode: it shows its own colours now
        rig.device.otherHostSpeaks();
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("yielded"), 3000);
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.lastFrame.clear(); // what the keyboard shows is the Web Hub's now
        }
        // A minute of quiet: the keys are taken back, and the appearance is shown again (the player does not think it has already been shown).
        for (int i = 0; i < 50 && rig.controller->state() != QStringLiteral("holding"); ++i) {
            rig.advance(2000);
            QTest::qWait(120);
        }
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{70, 80, 90}), 3000);
    }

    // ---- the file of the appearance (lighting-appearance.json), applied by LightingAppearanceApplier

    void aGoodFileIsWhatTheKeysShowWhenTheLightingIsSwitchedOn()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        galleon::keyboard::Appearance appearance;
        appearance.colour = {10, 20, 30};
        appearance.retouches = {{4, {255, 255, 255}}};
        QVERIFY(writeAppearance(path, appearance));
        Rig rig;
        const LightingAppearanceApplier applier(*rig.controller, path);
        QVERIFY(!rig.controller->active()); // a file never switches the lighting on
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{10, 20, 30}), 3000);
        QCOMPARE(ledColour(rig.frame(), 4), (std::vector<std::uint8_t>{255, 255, 255}));
    }

    // ---- the file of the effect (keys-fx/active.keys-fx), applied by KeysFxApplier

    static void writeEffectFile(const QString &path, const galleon::keyboard::KeysFx &effect)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(encodeKeysFx(effect));
    }

    void aGoodEffectFileIsPlayedWhenTheLightingIsSwitchedOnAndNeverSwitchesItOn()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("active.keys-fx");
        writeEffectFile(path, twoStepEffect());
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        const KeysFxApplier applier(*rig.controller, path);
        QVERIFY(!rig.controller->active());
        QVERIFY(!rig.controller->keysFx().has_value()); // not read while off
        rig.hold();
        QVERIFY(rig.controller->keysFx().has_value());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 59) == std::vector<std::uint8_t>{0, 0, 100}), 3000);
        QVERIFY(!rig.controller->keyGlow()); // the effect does not choose to watch the keys
    }

    void noEffectFileOrARefusedOneIsNoEffectWhenSwitchedOnAndTheOldEffectIsNotKept()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("active.keys-fx");
        Rig rig;
        QVERIFY(rig.controller->setKeysFx(twoStepEffect())); // the one of an earlier time
        const KeysFxApplier applier(*rig.controller, path);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the keys effect file is not used:")));
        QFile bad(path);
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{ not an effect");
        bad.close();
        rig.hold();
        QVERIFY(!rig.controller->keysFx().has_value());
    }

    void anEffectFileThatBecomesRefusedKeepsTheEffectAndADeletedOneTakesItAway()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("active.keys-fx");
        writeEffectFile(path, twoStepEffect());
        Rig rig;
        KeysFxApplier applier(*rig.controller, path);
        rig.hold();
        QVERIFY(rig.controller->keysFx().has_value());
        QFile bad(path);
        QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
        bad.write("{ half written");
        bad.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the keys effect file is not used:")));
        applier.onFileMaybeChanged();
        QVERIFY(rig.controller->keysFx().has_value()); // a damaged file does not change what the keys show
        QVERIFY(QFile::remove(path));
        applier.onFileMaybeChanged();
        QVERIFY(!rig.controller->keysFx().has_value());
    }

    // ---- the keyboard that follows a picture (docs/KEYS_FX.md, "The keyboard that follows the screensaver")

    static galleon::keyboard::KeysFxLedColours colourEverywhere(galleon::keyboard::Rgb colour)
    {
        galleon::keyboard::KeysFxLedColours colours;
        colours.fill(colour);
        return colours;
    }
    static bool ledShows(Rig &rig, int led, const std::vector<std::uint8_t> &colour)
    {
        return ledColour(rig.frame(), led) == colour;
    }

    void theKeyboardShowsThePictureItFollowsAndTheAppearanceComesBackWhenItStops()
    {
        Rig rig;
        QVERIFY(rig.controller->setAppearance(colourAppearance()));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(rig, 58, {100, 200, 40}), 3000);
        rig.advance(300);
        QVERIFY(rig.controller->followColours(colourEverywhere({10, 20, 30})));
        QVERIFY(rig.controller->following());
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(rig, 58, {10, 20, 30}), 3000);
        rig.advance(300);
        rig.controller->stopFollowing();
        QVERIFY(!rig.controller->following());
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(rig, 58, {100, 200, 40}), 3000);
    }

    void followingNeverSwitchesTheLightingOnAndShowsNothingAtNight()
    {
        Rig rig;
        QVERIFY(!rig.controller->followColours(colourEverywhere({10, 20, 30}))); // off: nothing is switched on for it
        QCOMPARE(rig.journal.count("opener"), 0);
        QVERIFY(!rig.controller->following());
        rig.hold();
        rig.controller->setNight(true);
        QVERIFY(!rig.controller->followColours(colourEverywhere({10, 20, 30}))); // the night is black whatever a picture says
        QVERIFY(!rig.controller->following());
    }

    void stoppingTheFollowingLeavesAToolsSceneAlone()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->SetLed(58, 1, 2, 3)); // a tool asked for the keys
        rig.controller->stopFollowing();              // nothing was following: the tool's scene stays
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(rig, 58, {1, 2, 3}), 3000);
        rig.advance(300);
        QVERIFY(rig.controller->followColours(colourEverywhere({10, 20, 30})));
        QVERIFY(rig.controller->SetLed(58, 4, 5, 6)); // a tool takes the keys from the following
        QVERIFY(!rig.controller->following());
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(rig, 58, {4, 5, 6}), 3000);
    }

    void theEffectThatWasPlayingKeepsPlayingAfterTheFollowing()
    {
        const QTemporaryDir dir;
        writeEffectFile(dir.filePath("active.keys-fx"), namedEffect("active"));
        Rig rig;
        const KeysFxApplier applier(*rig.controller, dir.filePath("active.keys-fx"));
        rig.hold();
        QCOMPARE(effectNamed(rig), QStringLiteral("active"));
        QVERIFY(rig.controller->followColours(colourEverywhere({10, 20, 30})));
        rig.controller->stopFollowing();
        QCOMPARE(effectNamed(rig), QStringLiteral("active")); // following does not touch which effect is chosen
    }

    void theKeyboardFollowsTheScreensaverOnlyWhenThePersonChoseIt()
    {
        FollowerRig f;
        f.choice.allow = false; // the default: off
        f.rig.hold();
        f.follower->setScreensaverActive(true);
        f.follower->onFrame(FollowerRig::picture(72, 38, {10, 20, 30}), 72, 38);
        QVERIFY(!f.rig.controller->following());
        QVERIFY(!f.follower->following());
        QTest::qWait(100);
        QVERIFY(!ledShows(f.rig, 58, {10, 20, 30}));
    }

    void thePicturesOfTheVideoReachTheKeysWhileItPlaysAndTheKeysAreGivenBackWhenItEnds()
    {
        FollowerRig f;
        QVERIFY(f.rig.controller->setAppearance(colourAppearance()));
        f.rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(f.rig, 58, {100, 200, 40}), 3000);
        QVERIFY(std::ranges::any_of(galleond::builtInLedPositions(), [](const auto &p) { return p.led == 58; }));
        f.rig.advance(300);
        f.follower->setScreensaverActive(true);
        QVERIFY(f.follower->following());
        f.follower->onFrame(FollowerRig::picture(72, 38, {10, 20, 30}), 72, 38);
        QVERIFY(f.rig.controller->following());
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(f.rig, 58, {10, 20, 30}), 3000);
        f.rig.advance(300);
        f.follower->setScreensaverActive(false);
        QVERIFY(!f.rig.controller->following());
        QVERIFY(!f.follower->following());
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(f.rig, 58, {100, 200, 40}), 3000);
    }

    void aPictureThatComesTooSoonIsDroppedAndAPictureThatDoesNotFitIsNeverShown()
    {
        FollowerRig f;
        f.rig.hold();
        f.follower->setScreensaverActive(true);
        f.follower->onFrame(FollowerRig::picture(72, 38, {10, 20, 30}), 72, 38);
        QTRY_VERIFY_WITH_TIMEOUT(ledShows(f.rig, 58, {10, 20, 30}), 3000);
        f.rig.advance(300);
        f.seconds = 0.01; // 10 ms later: more than 8 a second
        f.follower->onFrame(FollowerRig::picture(72, 38, {200, 0, 0}), 72, 38);
        QTest::qWait(100);
        QVERIFY(ledShows(f.rig, 58, {10, 20, 30})); // dropped
        f.seconds = 0.5;
        f.follower->onFrame(FollowerRig::picture(72, 38, {200, 0, 0}).left(100), 72, 38); // the bytes do not fit the size
        f.follower->onFrame(FollowerRig::picture(72, 38, {200, 0, 0}), 0, 38);
        QTest::qWait(100);
        QVERIFY(ledShows(f.rig, 58, {10, 20, 30})); // refused: nothing changed
    }

    void theFollowerDoesNothingWhileTheLightingIsOffAndNeverSwitchesItOn()
    {
        FollowerRig f;
        f.follower->setScreensaverActive(true);
        f.follower->onFrame(FollowerRig::picture(72, 38, {10, 20, 30}), 72, 38);
        QCOMPARE(f.rig.journal.count("opener"), 0);
        QVERIFY(!f.rig.controller->following());
    }

    // ---- the effect of a game (docs/KEYS_FX.md, "An effect per game"), played by the same applier

    static galleon::keyboard::KeysFx namedEffect(const char *name)
    {
        galleon::keyboard::KeysFx effect = twoStepEffect();
        effect.name = name;
        return effect;
    }
    static QString effectNamed(const Rig &rig)
    {
        const auto &effect = rig.controller->keysFx();
        return effect.has_value() ? QString::fromStdString(effect.value().name) : QString();
    }

    void theEffectOfAGamePlaysInsteadOfTheActiveOneAndTheActiveOneComesBackWhenTheGameEnds()
    {
        const QTemporaryDir dir;
        writeEffectFile(dir.filePath("active.keys-fx"), namedEffect("active"));
        writeEffectFile(dir.filePath("doom.keys-fx"), namedEffect("for the game"));
        Rig rig;
        KeysFxApplier applier(*rig.controller, dir.filePath("active.keys-fx"));
        rig.hold();
        QCOMPARE(effectNamed(rig), QStringLiteral("active"));
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the effect of the game: \"for the game\" \\(applied\\)$")));
        applier.setGameEffect(QStringLiteral("doom.keys-fx"));
        QCOMPARE(effectNamed(rig), QStringLiteral("for the game"));
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the keys effect file was read: \"active\"")));
        applier.setGameEffect(std::nullopt);
        QCOMPARE(effectNamed(rig), QStringLiteral("active"));
    }

    void aGameEffectThatIsGoneOrRefusedLeavesTheActiveEffectPlaying()
    {
        const QTemporaryDir dir;
        writeEffectFile(dir.filePath("active.keys-fx"), namedEffect("active"));
        QFile bad(dir.filePath("broken.keys-fx"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{ not an effect");
        bad.close();
        Rig rig;
        KeysFxApplier applier(*rig.controller, dir.filePath("active.keys-fx"));
        rig.hold();
        for (const char *file : {"missing.keys-fx", "broken.keys-fx", "../active.keys-fx", "active.keys-fx"}) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the effect of the game is not used:")));
            QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the keys effect file was read")));
            applier.setGameEffect(QString::fromLatin1(file));
            QCOMPARE(effectNamed(rig), QStringLiteral("active")); // QCOMPARE per file: the message says which one failed
        }
    }

    void whileAGameEffectPlaysTheActiveFileWaitsForTheEndOfTheGame()
    {
        const QTemporaryDir dir;
        const QString active = dir.filePath("active.keys-fx");
        writeEffectFile(active, namedEffect("active"));
        writeEffectFile(dir.filePath("doom.keys-fx"), namedEffect("for the game"));
        Rig rig;
        KeysFxApplier applier(*rig.controller, active);
        rig.hold();
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the effect of the game")));
        applier.setGameEffect(QStringLiteral("doom.keys-fx"));
        writeEffectFile(active, namedEffect("new active")); // the person picks another effect in Bosun during the game
        applier.onFileMaybeChanged();
        QCOMPARE(effectNamed(rig), QStringLiteral("for the game"));
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the keys effect file was read: \"new active\"")));
        applier.setGameEffect(std::nullopt);
        QCOMPARE(effectNamed(rig), QStringLiteral("new active")); // read at the end of the game
    }

    void aGameEffectChosenWhileTheLightingIsOffPlaysWhenItIsSwitchedOnAndNeverSwitchesItOn()
    {
        const QTemporaryDir dir;
        writeEffectFile(dir.filePath("active.keys-fx"), namedEffect("active"));
        writeEffectFile(dir.filePath("doom.keys-fx"), namedEffect("for the game"));
        Rig rig;
        KeysFxApplier applier(*rig.controller, dir.filePath("active.keys-fx"));
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the effect of the game")));
        applier.setGameEffect(QStringLiteral("doom.keys-fx"));
        QVERIFY(!rig.controller->active()); // the game never switches the keyboard on
        rig.hold();
        QCOMPARE(effectNamed(rig), QStringLiteral("for the game")); // the file read at switch-on did not take its place
    }

    void aGameEffectThatReactsToKeyPressesDoesNotSwitchTheDetectionOn()
    {
        const QTemporaryDir dir;
        writeEffectFile(dir.filePath("react.keys-fx"), redGlowEffect());
        Rig rig;
        KeysFxApplier applier(*rig.controller, dir.filePath("active.keys-fx"));
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^galleond: lighting: the effect of the game")));
        applier.setGameEffect(QStringLiteral("react.keys-fx"));
        rig.hold();
        QVERIFY(rig.controller->keysFx().has_value());
        QVERIFY(!rig.controller->keyGlow()); // only the person's choice in Bosun watches the keys
    }

    void theJournalNamesTheEffectAndNothingAboutKeys()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("active.keys-fx");
        writeEffectFile(path, redGlowEffect());
        Rig rig;
        const KeysFxApplier applier(*rig.controller, path);
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral(
            "^galleond: lighting: the keys effect file was read: \"two steps\", 2 keyframes, 1 instructions \\((applied|refused)\\)$")));
        rig.controller->Enable(true);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->active(), 3000);
    }

    void theJournalNamesTheSkyAndNeverWritesItsPlace()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        QVERIFY(writeAppearance(path, skyAppearance(true, galleon::keyboard::GeoPlace{47.4147, 0.6828})));
        Rig rig;
        const LightingAppearanceApplier applier(*rig.controller, path);
        // The whole line, anchored: a place (or anything else) added to it would not match and the test would fail.
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral(
            "^galleond: lighting: the appearance file was read: sky, following the sun, 0 retouches, level 1000 \\((applied|refused)\\)$")));
        rig.controller->Enable(true);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->active(), 3000);
    }

    void theAnnouncerSaysEachAppearanceThatIsAcceptedAndNoneThatIsNot()
    {
        Rig rig;
        const QSignalSpy announced(&rig.controller->announcer(), &AppearanceAnnouncer::appearanceSet);
        QVERIFY(rig.controller->setAppearance(skyAppearance(true, galleon::keyboard::GeoPlace{48.8566, 2.3522})));
        QCOMPARE(announced.count(), 1);
        galleon::keyboard::Appearance invalid;
        invalid.level = 5000; // out of range
        QVERIFY(!rig.controller->setAppearance(invalid));
        QCOMPARE(announced.count(), 1);
    }

#ifndef Q_OS_WIN
    void noSignalOfTheControllerCarriesATypeThatTheBusDoesNotKnow()
    {
        // The controller is put on the D-Bus with all its signals: one with another type (an appearance, which may hold a place) would be refused with a
        // warning at each emission, and must never be offered to the bus.
        const QMetaObject &meta = LightingController::staticMetaObject;
        for (int index = meta.methodOffset(); index < meta.methodCount(); ++index) {
            const QMetaMethod method = meta.method(index);
            if (method.methodType() != QMetaMethod::Signal)
                continue;
            for (int parameter = 0; parameter < method.parameterCount(); ++parameter) {
                QVERIFY2(QDBusMetaType::typeToSignature(method.parameterMetaType(parameter)) != nullptr, method.methodSignature().constData());
            }
        }
    }
#endif

    // ---- the level in force (a curve of the day), over the level of the appearance

    void aLevelOverrideDimsWhatTheKeysShowAndGoingBackShowsTheAppearanceAgain()
    {
        Rig rig;
        galleon::keyboard::Appearance appearance;
        appearance.colour = {100, 200, 40};
        QVERIFY(rig.controller->setAppearance(appearance));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
        QVERIFY(rig.controller->setLevelOverride(500));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{50, 100, 20}), 3000);
        rig.advance(500); // the pacing of the frames follows the clock of the rig
        QVERIFY(rig.controller->setLevelOverride(std::nullopt));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 200, 40}), 3000);
    }

    void aLevelOverrideStaysOverALaterAppearanceAndIsKeptWhileOff()
    {
        Rig rig;
        QVERIFY(rig.controller->setLevelOverride(500)); // while the lighting is off
        galleon::keyboard::Appearance appearance;
        appearance.colour = {100, 200, 40};
        QVERIFY(rig.controller->setAppearance(appearance));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{50, 100, 20}), 3000);
        appearance.colour = {200, 100, 20}; // a new appearance from the file: the level in force is still the curve's
        rig.advance(500);
        QVERIFY(rig.controller->setAppearance(appearance));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{100, 50, 10}), 3000);
    }

    void aLevelOverrideOutOfRangeIsRefusedAndNothingChanges()
    {
        Rig rig;
        QVERIFY(!rig.controller->setLevelOverride(1001));
        QVERIFY(!rig.controller->setLevelOverride(-1));
        QCOMPARE(rig.controller->effectiveLevel(), 1000);
    }

    // ---- LightingLevelScheduler: the curve of the level through the day

    void inCurveModeTheLevelFollowsTheHourAndOtherwiseTheAppearanceKeepsItsOwn()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-level-curve.json");
        galleond::BrightnessCurve curve;
        curve.mode = galleond::BrightnessCurve::Mode::Curve;
        curve.hours.fill(1000);
        curve.hours[10] = 300;
        curve.hours[11] = 600;
        QVERIFY(galleond::writeBrightnessCurve(path, curve));
        Rig rig;
        QTime now(10, 0);
        galleond::LightingLevelScheduler scheduler(*rig.controller, path, [&now] { return now; }, 3600000);
        QCOMPARE(rig.controller->effectiveLevel(), 300);
        now = QTime(11, 0);
        scheduler.evaluate();
        QCOMPARE(rig.controller->effectiveLevel(), 600);
        curve.mode = galleond::BrightnessCurve::Mode::Slider;
        QVERIFY(galleond::writeBrightnessCurve(path, curve));
        scheduler.reload();
        QCOMPARE(rig.controller->effectiveLevel(), 1000); // the slider: the level of the appearance file
    }

    void aMissingOrDamagedCurveFileChangesNothing()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-level-curve.json");
        Rig rig;
        galleond::LightingLevelScheduler missing(*rig.controller, path, [] { return QTime(10, 0); }, 3600000);
        QCOMPARE(rig.controller->effectiveLevel(), 1000);
        galleond::BrightnessCurve curve;
        curve.mode = galleond::BrightnessCurve::Mode::Curve;
        curve.hours.fill(400);
        QVERIFY(galleond::writeBrightnessCurve(path, curve));
        missing.reload();
        QCOMPARE(rig.controller->effectiveLevel(), 400);
        QFile damaged(path);
        QVERIFY(damaged.open(QIODevice::WriteOnly | QIODevice::Truncate));
        damaged.write(R"({"version":1,"mode":)");
        damaged.close();
        missing.reload();
        QCOMPARE(rig.controller->effectiveLevel(), 400); // a half-written file changes nothing: the curve in force stays
    }

    // ---- the hidden green rain on the keys (the easter egg)

    void theGreenRainTakesTheKeysWhileItRunsAndTheAppearanceComesBackAfterwards()
    {
        Rig rig;
        galleon::keyboard::Appearance appearance;
        appearance.colour = {10, 20, 30};
        QVERIFY(rig.controller->setAppearance(appearance));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{10, 20, 30}), 3000);
        QVERIFY(rig.controller->setMatrixRain(true));
        QVERIFY(rig.controller->matrixRain());
        // Some key has the almost white head of the rain and some others the greens of its trail (the picture moves, so look for a few moments).
        const auto hasHeadAndTrail = [&rig] {
            rig.advance(120);
            const auto frame = rig.frame();
            bool head = false;
            bool trail = false;
            for (int led = 0; led < 146; ++led) {
                const auto c = ledColour(frame, led);
                if (c.size() == 3 && c[0] == 216 && c[1] == 255 && c[2] == 224)
                    head = true;
                if (c.size() == 3 && c[0] == 0 && c[1] > 0 && c[1] < 213 && c[2] <= c[1])
                    trail = true;
            }
            return head && trail;
        };
        QTRY_VERIFY_WITH_TIMEOUT(hasHeadAndTrail(), 5000);
        // It stops: the keys show the appearance again.
        rig.advance(500);
        QVERIFY(rig.controller->setMatrixRain(false));
        QVERIFY(!rig.controller->matrixRain());
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{10, 20, 30}), 3000);
    }

    void theGreenRainDoesNothingWhileTheLightingIsOffAndIsLetGoWhenItIsSwitchedOff()
    {
        Rig rig;
        QVERIFY(!rig.controller->setMatrixRain(true)); // the person did not switch the lighting on: nothing is lit for the easter egg
        QVERIFY(!rig.controller->matrixRain());
        rig.hold();
        QVERIFY(rig.controller->setMatrixRain(true));
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QVERIFY(!rig.controller->matrixRain()); // let go with the lighting
        rig.hold();                             // switched on again: the appearance, not the rain
        QVERIFY(!rig.controller->matrixRain());
    }

    void anAppearanceSetWhileTheRainRunsIsKeptForWhenItStops()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->setMatrixRain(true));
        galleon::keyboard::Appearance appearance;
        appearance.colour = {70, 80, 90};
        QVERIFY(rig.controller->setAppearance(appearance));
        QVERIFY(rig.controller->matrixRain()); // still raining
        rig.advance(500);
        QVERIFY(rig.controller->setMatrixRain(false));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{70, 80, 90}), 3000);
    }

    // ---- the sky of the hour

    void theSkyShowsTheColoursOfTheHourOnTheRealKeysAndFollowsTheHour()
    {
        // Declared before the rig: the worker thread reads it until the rig is gone.
        std::atomic<double> hour{12.0};
        Rig rig;
        rig.controller->setDayHours([&hour] { return hour.load(); });
        galleon::keyboard::Appearance appearance;
        appearance.base = galleon::keyboard::BaseType::Sky;
        appearance.skyAnimated = false; // the colours of the hour alone
        QVERIFY(rig.controller->setAppearance(appearance));
        rig.hold();
        // F1 (LED 58) is on the top row, the A key of a QWERTY (LED 4) on the fourth: at noon the colours of the day.
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{26, 70, 170}), 3000);
        QCOMPARE(ledColour(rig.frame(), 4), (std::vector<std::uint8_t>{44, 110, 215}));
        QCOMPARE(ledColour(rig.frame(), 141), (std::vector<std::uint8_t>{16, 42, 102})); // a section of the strip: the top row dimmed
        // The dusk comes: the next frame is the colours of 18 h, the keys follow the clock of the computer.
        rig.advance(500);
        hour = 18.0;
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{30, 22, 90}), 3000);
        QCOMPARE(ledColour(rig.frame(), 4), (std::vector<std::uint8_t>{210, 60, 90}));
    }

    // ---- the sky that follows the sun: the place of the weather widget first, then the one of the sky, the fixed hours when there is none

    void theSkyFollowsTheRealSunriseAndSunsetWhenAskedAndAPlaceIsKnown()
    {
        const QTemporaryDir dir;
        writeWidgetsPlace(dir.filePath("widgets.json"), 48.8566, 2.3522); // Paris
        Rig rig;
        const LightingSkyDay skyDay(*rig.controller, dir.filePath("widgets.json"), parisSolstice);
        const double sunset = galleon::keyboard::sunDay(48.8566, 2.3522, 2026, 6, 21, 2.0).sunsetHours;
        rig.controller->setDayHours([sunset] { return sunset; }); // a copy: the worker thread outlives this function's locals
        QVERIFY(rig.controller->setAppearance(skyAppearance(true)));
        rig.hold();
        // At the real sunset of Paris, the top row (F1, LED 58) has the colours of the dusk, not those of the night that the fixed hours would give.
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{30, 22, 90}), 3000);
    }

    void theSkyOfTheWorkerThreadStaysValidWhenTheObjectThatMadeItIsDestroyedFirst()
    {
        // At the end of main() the object is destroyed before the controller, whose worker thread still calls the function it was given each step:
        // that function must not depend on the object. (Under the sanitizers the old version failed here with a call on a destroyed object.)
        const QTemporaryDir dir;
        writeWidgetsPlace(dir.filePath("widgets.json"), 48.8566, 2.3522); // Paris
        const double sunset = galleon::keyboard::sunDay(48.8566, 2.3522, 2026, 6, 21, 2.0).sunsetHours;
        const std::atomic<double> hour{sunset}; // declared before the rig: the worker reads it until the rig is gone
        Rig rig;
        rig.controller->setDayHours([&hour] { return hour.load(); });
        {
            const LightingSkyDay skyDay(*rig.controller, dir.filePath("widgets.json"), parisSolstice);
            QVERIFY(rig.controller->setAppearance(skyAppearance(true)));
            rig.hold();
            QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{30, 22, 90}), 3000); // the real dusk of Paris
        } // destroyed: the worker is still running
        rig.advance(500);
        QTest::qWait(300); // a few steps of the worker with the object gone
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{30, 22, 90}), 3000); // still the dusk
    }

    void theSkyDoesNotFollowTheSunUnlessAskedAndThenKeepsTheFixedHours()
    {
        const QTemporaryDir dir;
        writeWidgetsPlace(dir.filePath("widgets.json"), 48.8566, 2.3522);
        Rig rig;
        const LightingSkyDay skyDay(*rig.controller, dir.filePath("widgets.json"), parisSolstice);
        const double sunset = galleon::keyboard::sunDay(48.8566, 2.3522, 2026, 6, 21, 2.0).sunsetHours;
        rig.controller->setDayHours([sunset] { return sunset; });
        QVERIFY(rig.controller->setAppearance(skyAppearance(false)));
        rig.hold();
        // The fixed hours: 21 h 58 is well into the night of the mockup.
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{10, 14, 38}), 3000);
        QCOMPARE(skyDay.weatherReads(), 0); // privacy: the file of the weather widget was not even read
    }

    void theWeatherPlaceComesBeforeThePlaceOfTheSkySettingsAndTheSkyPlaceIsUsedWhenThereIsNone()
    {
        const QTemporaryDir dir;
        const double sunsetParis = galleon::keyboard::sunDay(48.8566, 2.3522, 2026, 6, 21, 2.0).sunsetHours;
        // The place of the sky settings alone (the weather was never used: no widgets.json): Paris.
        {
            Rig rig;
            const LightingSkyDay skyDay(*rig.controller, dir.filePath("none.json"), parisSolstice);
            rig.controller->setDayHours([sunsetParis] { return sunsetParis; });
            QVERIFY(rig.controller->setAppearance(skyAppearance(true, galleon::keyboard::GeoPlace{48.8566, 2.3522})));
            QCOMPARE(skyDay.day(), galleond::skyDayFor(true, galleon::keyboard::GeoPlace{48.8566, 2.3522}, QDate(2026, 6, 21), 2.0));
            QVERIFY(skyDay.day() != galleon::keyboard::SkyDay{}); // the real sun, not the fixed schedule
        }
        // Both: the weather widget wins (Sydney in the file, Paris in the settings of the sky).
        {
            writeWidgetsPlace(dir.filePath("widgets.json"), -33.8688, 151.2093);
            Rig rig;
            const LightingSkyDay skyDay(*rig.controller, dir.filePath("widgets.json"), parisSolstice);
            QVERIFY(rig.controller->setAppearance(skyAppearance(true, galleon::keyboard::GeoPlace{48.8566, 2.3522})));
            QCOMPARE(skyDay.day(), galleond::skyDayFor(true, galleon::keyboard::GeoPlace{-33.8688, 151.2093}, QDate(2026, 6, 21), 2.0));
        }
        // A weather place that is not a place (damaged file) is as good as none: the one of the sky settings.
        {
            QFile out(dir.filePath("widgets.json"));
            QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
            out.write(R"({"location":{"latitude":999,"longitude":2.3}})");
            out.close();
            Rig rig;
            const LightingSkyDay skyDay(*rig.controller, dir.filePath("widgets.json"), parisSolstice);
            QVERIFY(rig.controller->setAppearance(skyAppearance(true, galleon::keyboard::GeoPlace{48.8566, 2.3522})));
            QCOMPARE(skyDay.day(), galleond::skyDayFor(true, galleon::keyboard::GeoPlace{48.8566, 2.3522}, QDate(2026, 6, 21), 2.0));
        }
        // No place at all: the fixed schedule, even though the sky asks to follow the sun.
        {
            Rig rig;
            const LightingSkyDay skyDay(*rig.controller, dir.filePath("absent.json"), parisSolstice);
            QVERIFY(rig.controller->setAppearance(skyAppearance(true)));
            QCOMPARE(skyDay.day(), galleon::keyboard::SkyDay{});
        }
    }

    void theWeatherFileIsReadAgainWhenItChangesButOnlyWhileTheSkyFollowsTheSun()
    {
        const QTemporaryDir dir;
        const QString widgets = dir.filePath("widgets.json");
        writeWidgetsPlace(widgets, 48.8566, 2.3522);
        Rig rig;
        const LightingSkyDay skyDay(*rig.controller, widgets, parisSolstice);
        QCOMPARE(skyDay.weatherReads(), 0);
        QVERIFY(rig.controller->setAppearance(skyAppearance(true)));
        QCOMPARE(skyDay.weatherReads(), 1); // read when the sky starts to follow the sun
        writeWidgetsPlace(widgets, -33.8688, 151.2093);
        QTRY_VERIFY_WITH_TIMEOUT(skyDay.weatherReads() >= 2, 5000); // the file was replaced: the new place is read
        QCOMPARE(skyDay.day(), galleond::skyDayFor(true, galleon::keyboard::GeoPlace{-33.8688, 151.2093}, QDate(2026, 6, 21), 2.0));
        // The sky stops following the sun: the place is forgotten and the file is not read any more.
        QVERIFY(rig.controller->setAppearance(skyAppearance(false)));
        const int reads = skyDay.weatherReads();
        writeWidgetsPlace(widgets, 35.6762, 139.6503);
        QTest::qWait(600);
        QCOMPARE(skyDay.weatherReads(), reads);
        QCOMPARE(skyDay.day(), galleon::keyboard::SkyDay{});
    }

    void theFixedRainbowOfTheFileIsWhatTheKeysShowWithTheRealPositions()
    {
        // The file as the owner wrote it by hand, read from the disk, and the positions built into galleond.
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(R"({"version":1,"base":{"type":"rainbow","speed":0},"overrides":[],"level":1000})");
        out.close();
        Rig rig;
        const LightingAppearanceApplier applier(*rig.controller, path);
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() >= 1, 3000);
        // F1 (LED 58) is lit with a colour of the rainbow, not dark; the left end is red-ish, the right end magenta-ish.
        const auto f1 = ledColour(rig.frame(), 58);
        QVERIFY(!f1.empty());
        QVERIFY2(f1 != (std::vector<std::uint8_t>{0, 0, 0}), "F1 has to be lit by the rainbow");
        int lit = 0;
        for (int led = 0; led < 146; ++led)
            lit += ledColour(rig.frame(), led) != std::vector<std::uint8_t>{0, 0, 0} ? 1 : 0;
        QCOMPARE(lit, 95); // the 88 keys and the 7 sections of the strip
    }

    void withoutAFileTheKeysAreDarkWhenTheLightingIsSwitchedOn()
    {
        const QTemporaryDir dir;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("the appearance file is not used"));
        Rig rig;
        const LightingAppearanceApplier applier(*rig.controller, dir.filePath("lighting-appearance.json"));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT(rig.frames() >= 1, 3000);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    void aFileThatChangesWhileTheLightingIsOnIsAppliedAtOnce()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        galleon::keyboard::Appearance first;
        first.colour = {1, 2, 3};
        QVERIFY(writeAppearance(path, first));
        Rig rig;
        const LightingAppearanceApplier applier(*rig.controller, path);
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        galleon::keyboard::Appearance second;
        second.colour = {7, 8, 9};
        QVERIFY(writeAppearance(path, second));
        rig.advance(200);
        // The watcher of the folder says so by itself; the clock moves on so that the frame is not held back for pacing.
        for (int i = 0; i < 60 && ledColour(rig.frame(), 58) != std::vector<std::uint8_t>{7, 8, 9}; ++i) {
            rig.advance(60);
            QTest::qWait(100);
        }
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{7, 8, 9}));
    }

    void aFileThatBecomesInvalidWhileTheLightingIsOnIsIgnoredAndWhatIsShownStays()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        galleon::keyboard::Appearance good;
        good.colour = {40, 50, 60};
        QVERIFY(writeAppearance(path, good));
        Rig rig;
        LightingAppearanceApplier applier(*rig.controller, path);
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{40, 50, 60}), 3000);
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        broken.write("{ half a file");
        broken.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("the appearance file is not used"));
        applier.onFileMaybeChanged();
        rig.advance(300);
        QTest::qWait(200);
        QCOMPARE(ledColour(rig.frame(), 58), (std::vector<std::uint8_t>{40, 50, 60})); // not dark: a damaged file does not make the keys flash
        QCOMPARE(rig.controller->appearance().colour.red, std::uint8_t{40});
    }

    void aChangeOfTheFileWhileTheLightingIsOffIsReadWhenItIsSwitchedOn()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        Rig rig;
        LightingAppearanceApplier applier(*rig.controller, path);
        galleon::keyboard::Appearance appearance;
        appearance.colour = {12, 13, 14};
        QVERIFY(writeAppearance(path, appearance));
        applier.onFileMaybeChanged();
        QCOMPARE(rig.controller->appearance().colour.red, std::uint8_t{0}); // off: nothing was read
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{12, 13, 14}), 3000);
    }

    void anInvalidFileAtSwitchOnGivesDarkKeysAndNotWhatWasShownBefore()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("lighting-appearance.json");
        galleon::keyboard::Appearance appearance;
        appearance.colour = {90, 91, 92};
        QVERIFY(writeAppearance(path, appearance));
        Rig rig;
        const LightingAppearanceApplier applier(*rig.controller, path);
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{90, 91, 92}), 3000);
        QCOMPARE(rig.controller->Enable(false), QString());
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        broken.write("not json");
        broken.close();
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.lastFrame.clear();
        }
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("the appearance file is not used"));
        rig.hold();
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 58) == std::vector<std::uint8_t>{0, 0, 0}), 3000);
    }

    void aToolSceneIsNotCarriedOverASwitchingOff()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->SetLed(0x3a, 1, 2, 3));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{1, 2, 3}), 3000);
        QCOMPARE(rig.controller->Enable(false), QString());
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.lastFrame.clear(); // only what is sent from now on counts
        }
        rig.hold(); // switched on again, nothing asked for since: what the tool showed is not there, the keys are dark
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{0, 0, 0}), 3000);
    }

    void oneColourPerLedShowsEachLedItsOwnColourAndTheOthersBlack()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QVERIFY(rig.controller->SetLeds({0x3a, 255, 0, 0, 4, 0, 255, 0, 145, 1, 2, 3}));
        QTRY_VERIFY_WITH_TIMEOUT((ledColour(rig.frame(), 0x3a) == std::vector<std::uint8_t>{255, 0, 0}), 3000);
        QCOMPARE(ledColour(rig.frame(), 4), (std::vector<std::uint8_t>{0, 255, 0}));
        QCOMPARE(ledColour(rig.frame(), 145), (std::vector<std::uint8_t>{1, 2, 3}));
        QCOMPARE(ledColour(rig.frame(), 0), (std::vector<std::uint8_t>{0, 0, 0}));
        QCOMPARE(ledColour(rig.frame(), 0x3b), (std::vector<std::uint8_t>{0, 0, 0}));
    }

    void aListOfLedsThatIsNotWellFormedIsRefusedAndTheLastSceneStays()
    {
        Rig rig;
        rig.hold();
        QVERIFY(rig.controller->SetColor(7, 8, 9));
        QVERIFY(!rig.controller->SetLeds({}));                       // nothing to show
        QVERIFY(!rig.controller->SetLeds({1, 2, 3}));                // not groups of four
        QVERIFY(!rig.controller->SetLeds({146, 1, 1, 1}));           // a LED beyond the frame
        QVERIFY(!rig.controller->SetLeds({-1, 1, 1, 1}));
        QVERIFY(!rig.controller->SetLeds({5, 256, 0, 0}));           // a colour out of range
        QVERIFY(!rig.controller->SetLeds({5, 0, -1, 0}));
        QList<int> tooMany;
        for (int i = 0; i < 147; ++i)
            tooMany << 3 << 1 << 1 << 1;
        QVERIFY(!rig.controller->SetLeds(tooMany));                  // more groups than LEDs
        rig.advance(200);
        QTest::qWait(150);
        QCOMPARE(ledColour(rig.frame(), 0x3a), (std::vector<std::uint8_t>{7, 8, 9})); // none of them changed what is shown
    }

    void oneColourPerLedIsRefusedWhileTheLightingIsOff()
    {
        Rig rig;
        QVERIFY(!rig.controller->SetLeds({5, 1, 1, 1}));
    }

    void oneLedIsRefusedWhileTheLightingIsOff()
    {
        Rig rig;
        QVERIFY(!rig.controller->SetLed(5, 1, 1, 1)); // not enabled: nothing is sent and nobody is told it worked
    }

    void switchingItOffGivesTheKeysBackAndStopsTheWatchdog()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        const QSignalSpy active(rig.controller.get(), &LightingController::activeChanged);
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QCOMPARE(rig.mode(), 1); // back to its own mode before Enable returned
        QCOMPARE(rig.journal.count("watchdog.stop"), 1);
        QVERIFY(rig.journal.count("power.allow") >= 1);
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QVERIFY(!rig.controller->active());
        QCOMPARE(active.size(), 1);
        QVERIFY(!active.constFirst().constFirst().toBool());
    }

    void switchingItOnTwiceIsRefused()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QVERIFY(!rig.controller->Enable(true).isEmpty());
        QCOMPARE(rig.journal.count("watchdog.start"), 1);
    }

    void switchingOffWhenItIsOffIsAnAnswerNotAnError()
    {
        Rig rig;
        QVERIFY(rig.controller->Enable(false).isEmpty());
        QVERIFY(rig.journal.entries().empty());
    }

    void destroyingItGivesTheKeysBack()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QCOMPARE(rig.mode(), 2);
        rig.controller.reset(); // galleond leaves
        QCOMPARE(rig.mode(), 1);
        QCOMPARE(rig.journal.count("watchdog.stop"), 1);
    }

    void aWatchdogThatDiesWhileItIsOnStopsItAndGivesTheKeysBack()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        const QSignalSpy states(rig.controller.get(), &LightingController::stateChanged);
        rig.watchdog.die();
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.mode(), 1);
        QVERIFY(states.constLast().at(1).toString().contains(QStringLiteral("watchdog")));
    }

    void beforeTheMachineSleepsTheKeysAreGivenBackAndAfterWakingTheyAreTakenAgain()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        const int allowsBefore = rig.journal.count("power.allow");
        rig.power.sleep();
        QCOMPARE(rig.mode(), 1); // given back before the system was let go to sleep
        QCOMPARE(rig.controller->state(), QStringLiteral("sleeping"));
        QCOMPARE(rig.journal.count("power.allow"), allowsBefore + 1);
        QVERIFY(rig.controller->active()); // still wanted: it will come back
        QCOMPARE(rig.journal.count("watchdog.stop"), 0); // the watchdog stays: a crash while asleep is covered too

        rig.power.wake();
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000); // 3 s of listening again
        rig.advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        QCOMPARE(rig.mode(), 2);
        QCOMPARE(rig.journal.count("watchdog.start"), 1);
    }

    void aKeyboardNotBackYetWhenTheMachineWakesIsWaitedForAndTheLightingComesBack()
    {
        Rig rig;
        rig.controller->setResumeRetry(30, 200);
        rig.hold();
        rig.power.sleep();
        rig.keyboardPresent = false; // still re-enumerating after the resume
        rig.power.wake();
        QTest::qWait(300); // several tries, all failed
        QVERIFY(rig.controller->active()); // one failed opening did not switch the lighting off for good
        QCOMPARE(rig.controller->state(), QStringLiteral("starting"));
        rig.keyboardPresent = true;
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000);
        rig.advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        QCOMPARE(rig.mode(), 2);
        QCOMPARE(rig.journal.count("watchdog.start"), 1);
    }

    void aKeyboardThatNeverComesBackAfterWakingEndsInOffAfterTheTries()
    {
        Rig rig;
        rig.controller->setResumeRetry(20, 3);
        rig.hold();
        rig.power.sleep();
        rig.keyboardPresent = false;
        rig.power.wake();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.controller->active(), 3000);
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QCOMPARE(rig.journal.count("opener"), 1 + 1 + 3); // the first start, the wake, then the three tries
    }

    // ---- put back at the start of galleond: a keyboard that is not on the bus yet is waited for ----

    void aLightingPutBackAtStartWaitsForAKeyboardThatIsNotOnTheBusYetAndThenHoldsIt()
    {
        Rig rig;
        rig.controller->setResumeRetry(30, 200);
        rig.keyboardPresent = false; // the session started before the keyboard was enumerated
        QVERIFY(rig.controller->restoreAtStart().isEmpty());
        QTest::qWait(300); // several tries, all failed
        QVERIFY(rig.controller->active()); // one failed opening did not switch it off
        QCOMPARE(rig.controller->state(), QStringLiteral("starting"));
        rig.keyboardPresent = true;
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("listening"), 3000); // then the usual 3 s of listening: another host is given way to
        rig.advance(4000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("holding"), 3000);
        QCOMPARE(rig.mode(), 2);
        QCOMPARE(rig.journal.count("watchdog.start"), 1);
    }

    void aLightingPutBackAtStartGivesUpAfterTheTriesAndStaysOff()
    {
        Rig rig;
        rig.controller->setResumeRetry(20, 3);
        rig.keyboardPresent = false;
        QVERIFY(rig.controller->restoreAtStart().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!rig.controller->active(), 3000);
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QCOMPARE(rig.journal.count("opener"), 1 + 3); // the first opening, then the three tries
        QCOMPARE(rig.reports(), std::size_t{0}); // nothing was ever sent
    }

    void aRefusalOfTheLightingPutBackAtStartIsReturnedAtOnceAndNotWaitedFor()
    {
        Rig rig;
        rig.controller->setResumeRetry(20, 3);
        rig.watchdog.works = false;
        QVERIFY(!rig.controller->restoreAtStart().isEmpty());
        QTest::qWait(200);
        QCOMPARE(rig.journal.count("opener"), 0); // never tried: waiting would not change a refusal
        QVERIFY(!rig.controller->active());
    }

    void aLightingSwitchedOnByHandDoesNotWaitForAKeyboardThatIsNotThere()
    {
        Rig rig;
        rig.controller->setResumeRetry(20, 3);
        rig.keyboardPresent = false;
        QVERIFY(rig.controller->Enable(true).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!rig.controller->active(), 3000);
        QCOMPARE(rig.journal.count("opener"), 1); // by hand: one try, and the reason is said at once
    }

    // ---- the start-up wiring of the restore (setUpLightingRestore): what main() does, with fakes ----

    static QString memoryOn(const QString &path)
    {
        const auto memory = readLightingMemory(path);
        if (!memory)
            return QStringLiteral("none");
        if (*memory == LightingMemory::CleanExit)
            return QStringLiteral("clean");
        if (*memory == LightingMemory::Running)
            return QStringLiteral("running");
        return QStringLiteral("off");
    }

    void aStartWithTheChoiceAndACleanMemoryPutsTheLightingBackAndRemembersItAsRunning()
    {
        const QTemporaryDir dir;
        const QString restore = dir.filePath("lighting-restore.json");
        const QString memory = dir.filePath("lighting-memory.json");
        QVERIFY(writeLightingRestore(restore, true));
        QVERIFY(writeLightingMemory(memory, LightingMemory::CleanExit));
        Rig rig;
        setUpLightingRestore(*rig.controller, restore, memory, 80);
        QCOMPARE(memoryOn(memory), QStringLiteral("off")); // read, and put back to off at once: a start that goes wrong is not repeated
        QVERIFY(!rig.controller->active()); // nothing before the delay
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->active(), 3000);
        QCOMPARE(memoryOn(memory), QStringLiteral("running")); // on again, and only a clean exit will say clean
    }

    void aStartAfterACrashOrWithoutTheChoiceLeavesTheLightingOffAndConsumesTheMemory()
    {
        for (const bool asked : {true, false}) {
            const QTemporaryDir dir;
            const QString restore = dir.filePath("lighting-restore.json");
            const QString memory = dir.filePath("lighting-memory.json");
            QVERIFY(writeLightingRestore(restore, asked));
            // after a crash the memory says running; without the choice a clean memory is not enough
            QVERIFY(writeLightingMemory(memory, asked ? LightingMemory::Running : LightingMemory::CleanExit));
            Rig rig;
            setUpLightingRestore(*rig.controller, restore, memory, 40);
            QTest::qWait(300);
            QVERIFY(!rig.controller->active());
            QCOMPARE(rig.journal.count("opener"), 0); // the keyboard was never opened
            QCOMPARE(memoryOn(memory), QStringLiteral("off"));
        }
    }

    void theMemoryFileIsWrittenAtEveryStartEvenWithNothingAskedFor()
    {
        const QTemporaryDir dir;
        const QString memory = dir.filePath("lighting-memory.json");
        QVERIFY(!QFile::exists(memory));
        Rig rig;
        setUpLightingRestore(*rig.controller, dir.filePath("lighting-restore.json"), memory, 40);
        QCOMPARE(memoryOn(memory), QStringLiteral("off")); // the file that a real start leaves, as it must on every platform
    }

    void aKeyboardThatCannotBeOpenedStopsEverythingAndSaysWhy()
    {
        Rig rig;
        rig.keyboardPresent = false;
        const QSignalSpy states(rig.controller.get(), &LightingController::stateChanged);
        QVERIFY(rig.controller->Enable(true).isEmpty()); // the keyboard is only opened on the worker thread
        QTRY_VERIFY_WITH_TIMEOUT(!rig.controller->active(), 3000);
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QVERIFY(!states.constLast().at(1).toString().isEmpty());
        QCOMPARE(rig.journal.count("watchdog.stop"), 1);
        QCOMPARE(rig.reports(), std::size_t{0});
    }

    void anotherHostMakesItYieldAndNothingMoreIsSent()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        rig.device.otherHostSpeaks();
        QTRY_VERIFY_WITH_TIMEOUT(rig.controller->state() == QStringLiteral("yielded"), 3000);
        const std::size_t sent = rig.reports();
        QVERIFY(rig.controller->SetColor(200, 0, 0));
        QTest::qWait(300);
        QCOMPARE(rig.reports(), sent);
        QVERIFY(rig.controller->active()); // still on: it resumes after a minute of quiet
    }

    void twoFailedFramesInARowStopItAndLeaveItOffUntilAskedAgain()
    {
        Rig rig;
        rig.hold();
        QCOMPARE(rig.controller->state(), QStringLiteral("holding"));
        QTest::qWait(100);
        {
            const std::scoped_lock lock(rig.device.mutex);
            rig.device.silentFrames = true;
        }
        QVERIFY(rig.controller->SetColor(5, 5, 5));
        // The clock moves on between the attempts, in small steps: the frames are paced (a frozen clock would never allow a
        // second one), and the poll of the mode, a success that resets the count, is due only a second after the keys
        // were taken, which the two attempts do not reach.
        for (int i = 0; i < 100 && rig.controller->active(); ++i) {
            rig.advance(60);
            QTest::qWait(100);
        }
        QVERIFY(!rig.controller->active());
        QCOMPARE(rig.controller->state(), QStringLiteral("off"));
        QCOMPARE(rig.mode(), 1); // the keys were given back as it stopped
        QCOMPARE(rig.journal.count("watchdog.stop"), 1);
    }
};

QTEST_GUILESS_MAIN(TestLightingController)
#include "test_lightingcontroller.moc"
