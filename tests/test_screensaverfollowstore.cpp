// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The choice "the keyboard follows the screensaver" as Bosun holds it: off unless chosen, written at each change to the file galleond reads.
#include "ScreensaverFollowStore.h"

#include <ScreensaverFollowAccess.h>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace bosun;

class TestScreensaverFollowStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void withoutAFileTheFollowingIsOff()
    {
        const QTemporaryDir dir;
        const ScreensaverFollowStore store(dir.filePath("screensaver-follow.json"));
        QVERIFY(!store.allow());
        QCOMPARE(store.variation(), galleond::DefaultFollowVariationPercent);
    }

    void aDamagedFileMeansOff()
    {
        const QTemporaryDir dir;
        QFile file(dir.filePath("screensaver-follow.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"version":1,"allow":"yes","variation":15})");
        file.close();
        const ScreensaverFollowStore store(dir.filePath("screensaver-follow.json"));
        QVERIFY(!store.allow());
    }

    void aChoiceIsWrittenAtOnceAndReadBackByANewStoreAndByGalleond()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("screensaver-follow.json");
        ScreensaverFollowStore store(path);
        const QSignalSpy spy(&store, &ScreensaverFollowStore::changed);
        QCOMPARE(store.setAllow(true), QString());
        QCOMPARE(store.setVariation(30), QString());
        QCOMPARE(spy.count(), 2);
        QVERIFY(galleond::screensaverFollowChoice(path).allow);
        QCOMPARE(galleond::screensaverFollowChoice(path).variation, 30);
        const ScreensaverFollowStore again(path);
        QVERIFY(again.allow());
        QCOMPARE(again.variation(), 30);
    }

    void choosingTheVariationNeverSwitchesTheFollowingOn()
    {
        const QTemporaryDir dir;
        ScreensaverFollowStore store(dir.filePath("screensaver-follow.json"));
        QCOMPARE(store.setVariation(40), QString());
        QVERIFY(!store.allow());
        QVERIFY(!galleond::screensaverFollowChoice(dir.filePath("screensaver-follow.json")).allow);
    }

    void aVariationBeyondTheBoundsChangesNothing()
    {
        const QTemporaryDir dir;
        ScreensaverFollowStore store(dir.filePath("screensaver-follow.json"));
        const QSignalSpy spy(&store, &ScreensaverFollowStore::changed);
        QVERIFY(!store.setVariation(51).isEmpty());
        QVERIFY(!store.setVariation(-1).isEmpty());
        QCOMPARE(store.variation(), galleond::DefaultFollowVariationPercent);
        QCOMPARE(spy.count(), 0);
    }

    void withoutAPathNothingIsWritten()
    {
        ScreensaverFollowStore store{QString()};
        QCOMPARE(store.setAllow(true), QString());
        QVERIFY(store.allow());
    }

    void aChoiceThatCannotBeWrittenSaysSoAndKeepsTheChoiceInMemory()
    {
        const QTemporaryDir dir;
        QFile blocker(dir.filePath("not-a-folder"));
        QVERIFY(blocker.open(QIODevice::WriteOnly)); // a file where the folder should be: the choice cannot be written under it
        blocker.close();
        ScreensaverFollowStore store(dir.filePath("not-a-folder/screensaver-follow.json"));
        QVERIFY(!store.setAllow(true).isEmpty());
        QVERIFY(store.allow());
    }
};

QTEST_GUILESS_MAIN(TestScreensaverFollowStore)
#include "test_screensaverfollowstore.moc"
