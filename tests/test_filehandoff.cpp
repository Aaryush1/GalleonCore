// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <FileHandoff.h>

#include <QCoreApplication>
#include <QDir>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTest>
#include <QUuid>
#include <QElapsedTimer>

#include <chrono>
#include <future>

using namespace bosun;

// The hand-over of a file to the Bosun that is already open. It runs the same on Linux and on Windows: a local socket (a pipe on Windows) and nothing of the system.
class TestFileHandoff : public QObject
{
    Q_OBJECT

    static QString anAbsolutePath(const QString &name)
    {
        return QDir::cleanPath(QDir::tempPath() + QLatin1Char('/') + name);
    }

    static QString uniqueName()
    {
        return handoffServerName(QUuid::createUuid().toString());
    }

    // The client waits (it blocks) for the answer of the server, which is served by the event loop of the test: the client runs in a thread of its own, as the second
    // Bosun does in a process of its own.
    template<typename Work>
    static auto aside(Work work)
    {
        return std::async(std::launch::async, std::move(work));
    }
    template<typename Result>
    static bool finished(const std::future<Result> &future)
    {
        return future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
    }

    // What a program that is not Bosun says on the socket, and what the server answers.
    static QByteArray say(const QString &name, const QByteArray &message)
    {
        QLocalSocket socket;
        socket.connectToServer(name);
        if (!socket.waitForConnected(2000))
            return "no connection";
        socket.write(message);
        socket.waitForBytesWritten(2000);
        socket.waitForReadyRead(3000);
        return socket.readAll();
    }

private Q_SLOTS:
    void aPathItHandsOverComesBackExactlyAsItWasSent()
    {
        const QString path = anAbsolutePath(QStringLiteral("Beach été.keys-fx"));
        QCOMPARE(pathFromHandoff(handoffMessage(path)).value_or(QString()), path);
    }

    void aPathThatIsNotAbsoluteOrNotAKeysFxFileIsNotHandedOver()
    {
        QVERIFY(!isHandoffPath(QStringLiteral("relative/effect.keys-fx")));
        QVERIFY(!isHandoffPath(anAbsolutePath(QStringLiteral("effect.json"))));
        QVERIFY(!isHandoffPath(anAbsolutePath(QStringLiteral(".keys-fx")))); // nothing before the extension
        QVERIFY(!isHandoffPath(QString()));
        QVERIFY(isHandoffPath(anAbsolutePath(QStringLiteral("EFFECT.KEYS-FX")))); // the case of the extension does not matter
        QVERIFY(isHandoffPath(anAbsolutePath(QStringLiteral("son.gctheme")))); // a theme is handed over like an effect
        QVERIFY(!isHandoffPath(anAbsolutePath(QStringLiteral("archive.zip"))));
        QVERIFY(!isHandoffPath(anAbsolutePath(QStringLiteral(".gctheme"))));
    }

    void aPathWithAControlCharacterIsNotHandedOver()
    {
        QVERIFY(!isHandoffPath(anAbsolutePath(QStringLiteral("a\tb.keys-fx"))));
        QVERIFY(!isHandoffPath(anAbsolutePath(QStringLiteral("a\x7f"
                                                             "b.keys-fx"))));
        QVERIFY(!pathFromHandoff("GALLEON-BOSUN-OPEN 1\n/tmp/a\nb.keys-fx\n")); // a second line
    }

    void aMessageThatIsNotExactlyWhatBosunSendsIsRefused()
    {
        const QByteArray good = handoffMessage(anAbsolutePath(QStringLiteral("a.keys-fx")));
        QVERIFY(pathFromHandoff(good));
        QVERIFY(!pathFromHandoff(good.chopped(1)));                       // no end of line
        QVERIFY(!pathFromHandoff("GALLEON-BOSUN-OPEN 2\n/tmp/a.keys-fx\n")); // another version
        QVERIFY(!pathFromHandoff("/tmp/a.keys-fx\n"));                     // no header
        QVERIFY(!pathFromHandoff("GALLEON-BOSUN-OPEN 1\n\n"));             // no path
        QVERIFY(!pathFromHandoff("GALLEON-BOSUN-OPEN 1\n/tmp/\xff\xfe.keys-fx\n")); // not UTF-8
        QVERIFY(!pathFromHandoff({}));
    }

    void aPathThatIsTooLongIsRefused()
    {
        const QString longPath = QStringLiteral("/") + QString(MaxHandoffPathBytes, QLatin1Char('a')) + QStringLiteral(".keys-fx");
        QVERIFY(!pathFromHandoff(handoffMessage(longPath)));
        const QString fits = QStringLiteral("/") + QString(MaxHandoffPathBytes - 9, QLatin1Char('a')) + QStringLiteral(".keys-fx");
        QCOMPARE(fits.toUtf8().size(), MaxHandoffPathBytes);
        QVERIFY(pathFromHandoff(handoffMessage(fits)));
    }

    void theSocketNameIsTheSameForAUserDifferentForAnotherAndHoldsNoSeparator()
    {
        QCOMPARE(handoffServerName(QStringLiteral("/home/ann")), handoffServerName(QStringLiteral("/home/ann")));
        QVERIFY(handoffServerName(QStringLiteral("/home/ann")) != handoffServerName(QStringLiteral("/home/bob")));
        const QString name = handoffServerName(QStringLiteral("C:\\Users\\ann/..\\x"));
        QVERIFY(!name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\')));
    }

    void aFileHandedToTheServerIsAnnouncedOnceAndAnswered()
    {
        const QString name = uniqueName();
        FileHandoffServer server;
        QVERIFY(server.listen(name));
        const QSignalSpy received(&server, &FileHandoffServer::fileReceived);
        const QString path = anAbsolutePath(QStringLiteral("beach.keys-fx"));
        auto handed = aside([name, path] { return handOffToRunningBosun(name, path, 3000); });
        QTRY_COMPARE_WITH_TIMEOUT(received.size(), 1, 5000);
        QCOMPARE(received.constFirst().constFirst().toString(), path);
        QTRY_VERIFY_WITH_TIMEOUT(finished(handed), 5000);
        QVERIFY(handed.get()); // the sender was told "ok"
        QCOMPARE(received.size(), 1);
    }

    void aMessageThatIsNotAHandOverIsAnsweredNoAndAnnouncesNothing()
    {
        const QString name = uniqueName();
        FileHandoffServer server;
        QVERIFY(server.listen(name));
        const QSignalSpy received(&server, &FileHandoffServer::fileReceived);
        auto answer = aside([name] { return say(name, "GALLEON-BOSUN-OPEN 1\nrelative.keys-fx\n"); });
        QTRY_VERIFY_WITH_TIMEOUT(finished(answer), 6000);
        QCOMPARE(answer.get(), QByteArray("no\n"));
        QCOMPARE(received.size(), 0);
    }

    void aMessageThatIsTooBigIsCutOffAndAnnouncesNothing()
    {
        const QString name = uniqueName();
        FileHandoffServer server;
        QVERIFY(server.listen(name));
        const QSignalSpy received(&server, &FileHandoffServer::fileReceived);
        auto answer = aside([name] { return say(name, QByteArray(100000, 'x')); });
        QTRY_VERIFY_WITH_TIMEOUT(finished(answer), 6000);
        const QByteArray said = answer.get();
        QVERIFY(said == "no\n" || said.isEmpty());
        QCOMPARE(received.size(), 0);
    }

    void aSecondServerCannotTakeTheNameOfOneThatRunsAndTheFirstStillServes()
    {
        const QString name = uniqueName();
        FileHandoffServer first;
        QVERIFY(first.listen(name));
        const QSignalSpy firstReceived(&first, &FileHandoffServer::fileReceived);
        FileHandoffServer second; // its probe is a connection the system makes, so the first server need not run its loop for it
        QVERIFY(!second.listen(name));
        auto handed = aside([name] { return handOffToRunningBosun(name, anAbsolutePath(QStringLiteral("x.keys-fx")), 3000); });
        QTRY_COMPARE_WITH_TIMEOUT(firstReceived.size(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(finished(handed), 5000);
        QVERIFY(handed.get());
    }

    void withNobodyListeningTheHandOverFailsQuicklySoTheCallerRunsByItself()
    {
        QElapsedTimer clock;
        clock.start();
        QVERIFY(!handOffToRunningBosun(uniqueName(), anAbsolutePath(QStringLiteral("x.keys-fx")), 1500));
        QVERIFY(clock.elapsed() < 3000);
    }

    void aFileThatCannotBeHandedOverIsNotSentAtAll()
    {
        const QString name = uniqueName();
        FileHandoffServer server;
        QVERIFY(server.listen(name));
        const QSignalSpy received(&server, &FileHandoffServer::fileReceived);
        QVERIFY(!handOffToRunningBosun(name, QStringLiteral("relative.keys-fx"), 1000));
        QTest::qWait(100);
        QCOMPARE(received.size(), 0);
    }
};

QTEST_GUILESS_MAIN(TestFileHandoff)
#include "test_filehandoff.moc"
