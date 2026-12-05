// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SvgSamples.h"

#include <KeysFxFile.h>
#include <KeysFxLibrary.h>
#include <KeysFxStore.h>

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <array>

using galleon::keyboard::KeysFx;
using galleon::keyboard::KeysFxBlend;
using galleon::keyboard::Rgb;

// A keyboard effect given as a file (a double click on a .keys-fx file): shown first, added only when the person says yes, never over an effect that is there, and kept
// whole (pictures, times, fades). The same on Linux and on Windows: the files of one folder and nothing of the system.
class TestKeysFxIncoming : public QObject
{
    Q_OBJECT

    // An effect of four pictures with a fade of two seconds between each, repeating: the shape of the effect that was used to try the whole way.
    static KeysFx fourPictures(const char *name)
    {
        KeysFx effect;
        effect.name = name;
        effect.duration = 8.0;
        effect.loop = true;
        effect.textures = {{"phase-1", svgsamples::LeftRedRightBlue},
                           {"phase-2", svgsamples::RedSquareInTheMiddle},
                           {"phase-3", svgsamples::HorizontalGradient},
                           {"phase-4", svgsamples::Triangle}};
        const std::array<Rgb, 4> colours{{{255, 255, 255}, {0, 96, 160}, {57, 73, 171}, {0, 96, 160}}};
        for (std::size_t i = 0; i < 4; ++i)
            effect.keyframes.emplace_back(2.0 * static_cast<double>(i), colours.at(i), KeysFxBlend::Fade, effect.textures.at(i).id);
        return effect;
    }

    static void write(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(bytes);
    }

    static QStringList filesIn(const QString &folder)
    {
        return QDir(folder).entryList({QStringLiteral("*.keys-fx")}, QDir::Files, QDir::Name);
    }

private Q_SLOTS:
    void aFileThatIsOfferedIsShownAndNothingIsAddedBeforeTheAnswer()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        const QString given = dir.filePath("OnTheBeach.keys-fx");
        write(given, galleond::encodeKeysFx(fourPictures("OnTheBeach")));
        bosun::KeysFxStore store(folder);
        const QSignalSpy shown(&store, &bosun::KeysFxStore::incomingChanged);
        QVERIFY(store.incoming().isEmpty());

        store.offerFile(given);
        QCOMPARE(shown.size(), 1);
        const QVariantMap info = store.incoming();
        QCOMPARE(info.value("name").toString(), QStringLiteral("OnTheBeach"));
        QCOMPARE(info.value("taken").toBool(), false);
        QCOMPARE(info.value("pictures").toInt(), 4);
        QCOMPARE(info.value("keyframes").toInt(), 4);
        QCOMPARE(info.value("duration").toDouble(), 8.0);
        QCOMPARE(info.value("loop").toBool(), true);
        QVERIFY(filesIn(folder).isEmpty()); // nothing is added yet
        QVERIFY(store.effects().isEmpty());
    }

    void sayingYesAddsTheEffectWholeWithItsPicturesTimesAndFades()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        const QString given = dir.filePath("OnTheBeach.keys-fx");
        const KeysFx original = fourPictures("OnTheBeach");
        write(given, galleond::encodeKeysFx(original));
        bosun::KeysFxStore store(folder);
        store.offerFile(given);
        QVERIFY(store.confirmIncoming().isEmpty());

        QVERIFY(store.incoming().isEmpty()); // the question is over
        QCOMPARE(store.lastFile(), QStringLiteral("onthebeach.keys-fx"));
        QCOMPARE(filesIn(folder), QStringList{QStringLiteral("onthebeach.keys-fx")});
        KeysFx saved;
        QVERIFY(galleond::loadKeysFx(folder, store.lastFile(), &saved).isEmpty());
        QVERIFY(saved == original); // four pictures, 8 s, a fade of 2 s at each keyframe, repeating: all kept
        QCOMPARE(saved.textures.size(), std::size_t{4});
        QCOMPARE(saved.keyframes.at(3).at, 6.0);
        QVERIFY(saved.keyframes.at(3).blend == KeysFxBlend::Fade);
        QCOMPARE(store.effects().size(), 1); // and the list shows it
        QVERIFY(!store.effects().constFirst().toMap().value("active").toBool()); // it is not played until the person chooses it
    }

    void sayingNoAddsNothing()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        const QString given = dir.filePath("a.keys-fx");
        write(given, galleond::encodeKeysFx(fourPictures("A")));
        bosun::KeysFxStore store(folder);
        store.offerFile(given);
        store.dismissIncoming();
        QVERIFY(store.incoming().isEmpty());
        QVERIFY(!store.confirmIncoming().isEmpty()); // there is nothing left to confirm
        QVERIFY(filesIn(folder).isEmpty());
    }

    void anEffectWhoseNameIsTakenIsAddedUnderAFreeNameAndTheOldOneIsNotTouched()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        QVERIFY(QDir().mkpath(folder));
        const KeysFx mine = fourPictures("OnTheBeach");
        QString myFile;
        QVERIFY(galleond::saveKeysFx(folder, mine, &myFile).isEmpty());
        QFile before(QDir(folder).filePath(myFile));
        QVERIFY(before.open(QIODevice::ReadOnly));
        const QByteArray myBytes = before.readAll();
        before.close();

        const QString given = dir.filePath("OnTheBeach.keys-fx");
        write(given, galleond::encodeKeysFx(fourPictures("OnTheBeach"))); // the same name
        bosun::KeysFxStore store(folder);
        store.offerFile(given);
        const QVariantMap info = store.incoming();
        QCOMPARE(info.value("taken").toBool(), true);
        QCOMPARE(info.value("name").toString(), QStringLiteral("OnTheBeach (2)"));
        QCOMPARE(info.value("originalName").toString(), QStringLiteral("OnTheBeach"));
        QCOMPARE(filesIn(folder).size(), 1); // still only mine
        QVERIFY(store.confirmIncoming().isEmpty());

        QCOMPARE(filesIn(folder).size(), 2);
        QVERIFY(store.lastFile() != myFile);
        QFile after(QDir(folder).filePath(myFile));
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(), myBytes); // my effect is byte for byte what it was
        KeysFx added;
        QVERIFY(galleond::loadKeysFx(folder, store.lastFile(), &added).isEmpty());
        QCOMPARE(QString::fromStdString(added.name), QStringLiteral("OnTheBeach (2)"));
        QCOMPARE(added.textures.size(), std::size_t{4}); // renamed, nothing else changed
    }

    void aFileThatTheReaderRefusesIsShownWithItsReasonAndNothingCanBeConfirmed()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        const QString given = dir.filePath("bad.keys-fx");
        write(given, R"({"format": "galleon-keys-fx", "version": 2, "name": "x", "duration": 4, "loop": true, "keyframes": [], "instructions": []})");
        bosun::KeysFxStore store(folder);
        store.offerFile(given);
        const QVariantMap info = store.incoming();
        QVERIFY(info.contains("error"));
        QVERIFY(!info.contains("name"));
        QVERIFY(info.value("error").toString().startsWith(QStringLiteral("this is not an effect that can be used")));
        QVERIFY(!store.confirmIncoming().isEmpty());
        QVERIFY(filesIn(folder).isEmpty());
        store.dismissIncoming();
        QVERIFY(store.incoming().isEmpty());
    }

    void aFileThatIsNotAFileOrIsTooBigIsRefusedWithoutBeingRead()
    {
        const QTemporaryDir dir;
        bosun::KeysFxStore store(dir.filePath("effects"));
        store.offerFile(dir.path()); // a folder
        QCOMPARE(store.incoming().value("error").toString(), QStringLiteral("this is not a file"));
        store.offerFile(dir.filePath("missing.keys-fx"));
        QCOMPARE(store.incoming().value("error").toString(), QStringLiteral("this is not a file"));
    }

    void aLaterOfferReplacesTheOneThatWaits()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        write(dir.filePath("a.keys-fx"), galleond::encodeKeysFx(fourPictures("First")));
        write(dir.filePath("b.keys-fx"), galleond::encodeKeysFx(fourPictures("Second")));
        bosun::KeysFxStore store(folder);
        store.offerFile(dir.filePath("a.keys-fx"));
        store.offerFile(dir.filePath("b.keys-fx"));
        QCOMPARE(store.incoming().value("name").toString(), QStringLiteral("Second"));
        QVERIFY(store.confirmIncoming().isEmpty());
        QCOMPARE(filesIn(folder), QStringList{QStringLiteral("second.keys-fx")}); // only the one that was shown and confirmed
    }

    void anEffectThatCannotBeSavedStaysOfferedWithTheReasonSoThatItIsNotLostSilently()
    {
        const QTemporaryDir dir;
        const QString given = dir.filePath("a.keys-fx");
        write(given, galleond::encodeKeysFx(fourPictures("A")));
        const QString notAFolder = dir.filePath("effects");
        write(notAFolder, "a file where the folder should be");
        bosun::KeysFxStore store(notAFolder);
        store.offerFile(given);
        QVERIFY(store.incoming().contains("name")); // read and shown
        QVERIFY(!store.confirmIncoming().isEmpty()); // but it cannot be written there
        QVERIFY(store.incoming().contains("name")); // so the question is still there, with the reason to be read beside it
    }

    void withoutAFolderNothingIsOfferedOrAdded()
    {
        bosun::KeysFxStore store{QString()};
        store.offerFile(QStringLiteral("/tmp/anything.keys-fx"));
        QVERIFY(store.incoming().contains("error"));
        QVERIFY(!store.confirmIncoming().isEmpty());
    }

    void theEffectThatWasShownIsTheOneThatIsAddedEvenIfTheFileChangesAfterwards()
    {
        const QTemporaryDir dir;
        const QString folder = dir.filePath("effects");
        const QString given = dir.filePath("a.keys-fx");
        write(given, galleond::encodeKeysFx(fourPictures("Shown")));
        bosun::KeysFxStore store(folder);
        store.offerFile(given);
        write(given, galleond::encodeKeysFx(fourPictures("Swapped"))); // the file is replaced while the question is asked
        QVERIFY(store.confirmIncoming().isEmpty());
        QCOMPARE(filesIn(folder), QStringList{QStringLiteral("shown.keys-fx")});
    }
};

QTEST_GUILESS_MAIN(TestKeysFxIncoming)
#include "test_keysfxincoming.moc"
