// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The effects the person has, as files of one folder (keys-fx/): the list, the choice of the one that is played, the files that come from somebody else, and the
// names that a window may hand over.
#include "KeysFxFile.h"
#include "KeysFxLibrary.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace galleond;
using galleon::keyboard::KeysFx;

class TestKeysFxLibrary : public QObject
{
    Q_OBJECT

private:
    static void write(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(bytes);
    }
    static QByteArray read(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    static KeysFx named(const char *name)
    {
        KeysFx effect = keysFxPresets().front();
        effect.name = name;
        return effect;
    }

private Q_SLOTS:
    void everyPresetIsAValidEffectThatSurvivesBeingWrittenAndReadBack()
    {
        const auto presets = keysFxPresets();
        QVERIFY(!presets.empty());
        QStringList files;
        for (const KeysFx &preset : presets) {
            QCOMPARE(galleon::keyboard::check(preset).error, galleon::keyboard::KeysFxError::Ok);
            const auto read = readKeysFx(encodeKeysFx(preset));
            QVERIFY2(read.effect.has_value(), qPrintable(read.why));
            QVERIFY(read.effect == preset);
            files << keysFxFileNameFor(preset.name);
        }
        files.removeDuplicates();
        QCOMPARE(files.size(), static_cast<qsizetype>(presets.size())); // each has its own file name
    }

    void aFileNameIsOneThatThisCodeWouldHaveMadeAndNeverAPath()
    {
        QVERIFY(isSafeKeysFxFileName("ocean.keys-fx"));
        QVERIFY(isSafeKeysFxFileName("ocean-2.keys-fx"));
        QVERIFY(!isSafeKeysFxFileName("active.keys-fx")); // the copy that is played is not an effect of the list
        QVERIFY(!isSafeKeysFxFileName("../ocean.keys-fx"));
        QVERIFY(!isSafeKeysFxFileName("a/b.keys-fx"));
        QVERIFY(!isSafeKeysFxFileName("a\\b.keys-fx"));
        QVERIFY(!isSafeKeysFxFileName("Ocean.keys-fx"));
        QVERIFY(!isSafeKeysFxFileName("-ocean.keys-fx"));
        QVERIFY(!isSafeKeysFxFileName(".keys-fx"));
        QVERIFY(!isSafeKeysFxFileName("ocean.keys-fx\n"));
        QVERIFY(!isSafeKeysFxFileName("ocean.json"));
        QVERIFY(!isSafeKeysFxFileName(QString()));
        QVERIFY(!isSafeKeysFxFileName(QString(60, QLatin1Char('a')) + ".keys-fx"));
    }

    void theFileNameMadeFromAnyNameIsAlwaysASafeOne()
    {
        QCOMPARE(keysFxFileNameFor("Ocean 2"), QStringLiteral("ocean-2.keys-fx"));
        QCOMPARE(keysFxFileNameFor("***"), QStringLiteral("effect.keys-fx"));
        QCOMPARE(keysFxFileNameFor("  Aurora!! "), QStringLiteral("aurora.keys-fx"));
        for (const char *name : {"a", "../../etc/passwd", "C:\\x", "\xc3\xa9t\xc3\xa9", "          ", "a b c d e f g h i j k l m n o p q r s t u v w x y z 0 1 2 3 4 5 6"})
            QVERIFY2(isSafeKeysFxFileName(keysFxFileNameFor(name)), name);
    }

    void aSavedEffectIsListedUsableAndASecondOneWithTheSameNameGetsANumber()
    {
        const QTemporaryDir dir;
        QString first;
        QString second;
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &first), QString());
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &second), QString());
        QCOMPARE(first, QStringLiteral("ocean.keys-fx"));
        QCOMPARE(second, QStringLiteral("ocean-2.keys-fx"));
        const auto list = listKeysFxLibrary(dir.path());
        QCOMPARE(list.size(), 2);
        QVERIFY(list[0].usable && list[1].usable);
        QCOMPARE(list[0].name, QStringLiteral("Ocean"));
        QVERIFY(!list[0].active && !list[1].active);
    }

    void anEffectThatDoesNotPassTheChecksIsNotSaved()
    {
        const QTemporaryDir dir;
        KeysFx bad = named("Bad");
        bad.keyframes.clear();
        QVERIFY(!saveKeysFx(dir.path(), bad).isEmpty());
        QVERIFY(listKeysFxLibrary(dir.path()).isEmpty());
    }

    void usingAnEffectCopiesItAsTheActiveOneAndTheListSaysWhichIsActive()
    {
        const QTemporaryDir dir;
        QString ocean;
        QString embers;
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &ocean), QString());
        QCOMPARE(saveKeysFx(dir.path(), named("Embers"), &embers), QString());
        QCOMPARE(useKeysFx(dir.path(), ocean), QString());
        QCOMPARE(read(dir.filePath("active.keys-fx")), read(dir.filePath(ocean)));
        for (const auto &entry : listKeysFxLibrary(dir.path()))
            QCOMPARE(entry.active, entry.file == ocean);
        QCOMPARE(useKeysFx(dir.path(), embers), QString());
        for (const auto &entry : listKeysFxLibrary(dir.path()))
            QCOMPARE(entry.active, entry.file == embers);
    }

    void stoppingRemovesTheActiveCopyAndKeepsTheEffectsOfTheList()
    {
        const QTemporaryDir dir;
        QString file;
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &file), QString());
        QCOMPARE(useKeysFx(dir.path(), file), QString());
        QCOMPARE(stopKeysFx(dir.path()), QString());
        QVERIFY(!QFile::exists(dir.filePath("active.keys-fx")));
        QVERIFY(QFile::exists(dir.filePath(file)));
        QCOMPARE(stopKeysFx(dir.path()), QString()); // nothing to stop is not an error
    }

    void aFileThatIsRefusedIsListedAsUnusableWithItsReasonAndNeverPlayed()
    {
        const QTemporaryDir dir;
        write(dir.filePath("broken.keys-fx"), "{ not an effect");
        QString good;
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &good), QString());
        QCOMPARE(useKeysFx(dir.path(), good), QString());
        const QByteArray before = read(dir.filePath("active.keys-fx"));
        const auto list = listKeysFxLibrary(dir.path());
        QCOMPARE(list.size(), 2);
        int unusable = 0;
        for (const auto &entry : list) {
            if (!entry.usable) {
                ++unusable;
                QCOMPARE(entry.file, QStringLiteral("broken.keys-fx"));
                QVERIFY(!entry.why.isEmpty());
                QVERIFY(!entry.active);
            }
        }
        QCOMPARE(unusable, 1);
        QVERIFY(!useKeysFx(dir.path(), "broken.keys-fx").isEmpty());
        QCOMPARE(read(dir.filePath("active.keys-fx")), before); // the refused file did not replace what plays
    }

    void aFileThatIsTooBigIsRefusedWithoutBeingReadInFull()
    {
        const QTemporaryDir dir;
        write(dir.filePath("huge.keys-fx"), QByteArray(static_cast<qsizetype>(galleon::keyboard::MaxKeysFxFileBytes) + 5000, ' '));
        const auto list = listKeysFxLibrary(dir.path());
        QCOMPARE(list.size(), 1);
        QVERIFY(!list.front().usable);
        QVERIFY(!useKeysFx(dir.path(), "huge.keys-fx").isEmpty());
    }

    void namesThatAreNotOnesThisCodeWouldMakeAreRefusedAndNeverTouchAnyFile()
    {
        const QTemporaryDir outside;
        QString file;
        QCOMPARE(saveKeysFx(outside.path(), named("Ocean"), &file), QString());
        const QTemporaryDir dir;
        const QString escape = QStringLiteral("../") + QDir(dir.path()).relativeFilePath(outside.filePath(file));
        QVERIFY(!useKeysFx(dir.path(), escape).isEmpty());
        QVERIFY(!removeKeysFx(dir.path(), escape).isEmpty());
        QVERIFY(QFile::exists(outside.filePath(file)));
        QVERIFY(!removeKeysFx(dir.path(), "active.keys-fx").isEmpty());
        QVERIFY(!QFile::exists(dir.filePath("active.keys-fx")));
    }

    void removingAnEffectKeepsTheCopyThatPlaysAndRemovingTwiceIsNotAnError()
    {
        const QTemporaryDir dir;
        QString file;
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &file), QString());
        QCOMPARE(useKeysFx(dir.path(), file), QString());
        QCOMPARE(removeKeysFx(dir.path(), file), QString());
        QVERIFY(QFile::exists(dir.filePath("active.keys-fx"))); // what plays is stopped by stopKeysFx, not by removing the file of the list
        QVERIFY(listKeysFxLibrary(dir.path()).isEmpty());
        QCOMPARE(removeKeysFx(dir.path(), file), QString());
    }

    void anEditedEffectReplacesItsOwnFileOnlyAndNeverCreatesOneOrWritesAnInvalidOne()
    {
        const QTemporaryDir dir;
        QString file;
        QCOMPARE(saveKeysFx(dir.path(), named("Ocean"), &file), QString());
        KeysFx loaded;
        QCOMPARE(loadKeysFx(dir.path(), file, &loaded), QString());
        QCOMPARE(loaded.name, std::string("Ocean"));
        loaded.name = "Ocean edited";
        QCOMPARE(replaceKeysFx(dir.path(), file, loaded), QString());
        KeysFx again;
        QCOMPARE(loadKeysFx(dir.path(), file, &again), QString());
        QCOMPARE(again.name, std::string("Ocean edited"));
        const QByteArray before = read(dir.filePath(file));
        KeysFx bad = loaded;
        bad.keyframes.clear();
        QVERIFY(!replaceKeysFx(dir.path(), file, bad).isEmpty());
        QCOMPARE(read(dir.filePath(file)), before); // the file did not change
        QVERIFY(!replaceKeysFx(dir.path(), "other.keys-fx", loaded).isEmpty()); // an effect that is not there is not created
        QVERIFY(!QFile::exists(dir.filePath("other.keys-fx")));
        QVERIFY(!replaceKeysFx(dir.path(), "active.keys-fx", loaded).isEmpty());
        QVERIFY(!loadKeysFx(dir.path(), "../x.keys-fx", &again).isEmpty());
        write(dir.filePath("broken.keys-fx"), "{ nope");
        QVERIFY(!loadKeysFx(dir.path(), "broken.keys-fx", &again).isEmpty());
    }

    void theListAndTheNumberOfEffectsAreBounded()
    {
        const QTemporaryDir dir;
        const QByteArray bytes = encodeKeysFx(named("Ocean"));
        for (int i = 0; i < MaxKeysFxLibraryFiles + 10; ++i)
            write(dir.filePath(QStringLiteral("e%1.keys-fx").arg(i, 3, 10, QLatin1Char('0'))), bytes);
        QCOMPARE(listKeysFxLibrary(dir.path()).size(), MaxKeysFxLibraryFiles);
        QVERIFY(!saveKeysFx(dir.path(), named("One more")).isEmpty()); // the folder is full
    }

    void aFolderThatDoesNotExistIsAnEmptyList()
    {
        QVERIFY(listKeysFxLibrary(QStringLiteral("/nonexistent/keys-fx-folder")).isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestKeysFxLibrary)
#include "test_keysfxlibrary.moc"
