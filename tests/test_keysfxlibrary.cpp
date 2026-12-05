// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The effects the person has, as files of one folder (keys-fx/): the list, the choice of the one that is played, the files that come from somebody else, and the
// names that a window may hand over.
#include "KeysFxFile.h"
#include "KeysFxLibrary.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "SvgSamples.h"

#include <galleon/keyboard/SvgTexture.h>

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

    void aFileGivenByAnotherPersonIsReadByTheStrictReaderAndSavedAgainUnderANameOfOurOwn()
    {
        const QTemporaryDir library;
        const QTemporaryDir elsewhere;
        // an effect written by hand, with its own spacing, in a file whose name is not one this code would make
        const QString source = elsewhere.filePath("../Ocean (from a friend) .keys-fx");
        QByteArray given = encodeKeysFx(named("Friend ocean"));
        given.replace("{", "{ \n\n ");
        write(source, given);
        QString file;
        QVERIFY2(importKeysFx(library.path(), source, &file).isEmpty(), "a valid effect is imported");
        QVERIFY(isSafeKeysFxFileName(file));
        QCOMPARE(file, QStringLiteral("friend-ocean.keys-fx")); // the name comes from the effect, never from the file name
        QCOMPARE(read(library.filePath(file)), encodeKeysFx(named("Friend ocean"))); // what the reader understood, written again: not the bytes as they came
        QVERIFY(!QFile::exists(library.filePath("active.keys-fx"))); // importing never plays it
        QFile::remove(source);
    }

    void aPictureFileIsReadOnlyIfItIsASmallRegularFile()
    {
        const QTemporaryDir dir;
        std::string svg;
        QVERIFY(!readSvgTextureFile(dir.path(), &svg).isEmpty());               // a folder
        QVERIFY(!readSvgTextureFile(dir.filePath("absent.svg"), &svg).isEmpty()); // nothing there
        write(dir.filePath("empty.svg"), "");
        QVERIFY(readSvgTextureFile(dir.filePath("empty.svg"), &svg).contains("empty"));
        write(dir.filePath("big.svg"), QByteArray(static_cast<qsizetype>(galleon::keyboard::MaxSvgTextureBytes) + 1, ' '));
        QVERIFY(readSvgTextureFile(dir.filePath("big.svg"), &svg).contains("too big"));
        write(dir.filePath("ok.svg"), svgsamples::Simple);
        QCOMPARE(readSvgTextureFile(dir.filePath("ok.svg"), &svg), QString());
        QCOMPARE(svg, std::string(svgsamples::Simple)); // the bytes as they are: whether they are acceptable is the business of the check
        write(dir.filePath("junk.svg"), "<script>alert(1)</script>");
        QCOMPARE(readSvgTextureFile(dir.filePath("junk.svg"), &svg), QString());
    }

    void aFileWithTexturesIsImportedAsTheReaderUnderstoodItAndAnActiveOneIsNot()
    {
        const QTemporaryDir library;
        const QTemporaryDir elsewhere;
        galleon::keyboard::KeysFx effect = named("Pictured");
        effect.textures = {{"sky", svgsamples::Simple}};
        effect.keyframes[0].texture = "sky";
        const QByteArray given = encodeKeysFx(effect);
        QVERIFY(given.contains("\"version\": 2"));
        write(elsewhere.filePath("pictured.keys-fx"), given);
        QString file;
        QVERIFY2(importKeysFx(library.path(), elsewhere.filePath("pictured.keys-fx"), &file).isEmpty(), "a texture on the list is imported");
        QCOMPARE(read(library.filePath(file)), given);

        // the same file with an active texture: refused whole, nothing is written
        QByteArray active = given;
        active.replace("<rect", "<script/><rect");
        write(elsewhere.filePath("active.keys-fx"), active);
        const QStringList before = QDir(library.path()).entryList(QDir::Files);
        QVERIFY(!importKeysFx(library.path(), elsewhere.filePath("active.keys-fx")).isEmpty());
        QCOMPARE(QDir(library.path()).entryList(QDir::Files), before);
    }

    void aFileThatIsNotAnEffectOrIsTooBigOrIsNotAFileIsRefusedAndNothingIsWritten()
    {
        const QTemporaryDir library;
        const QTemporaryDir elsewhere;
        write(elsewhere.filePath("junk.keys-fx"), "{ nope");
        write(elsewhere.filePath("empty.keys-fx"), "");
        write(elsewhere.filePath("big.keys-fx"), QByteArray(static_cast<qsizetype>(galleon::keyboard::MaxKeysFxFileBytes) + 1, ' '));
        QByteArray textured = encodeKeysFx(named("Pictures"));
        textured.replace("\"instructions\"", R"("textures": [{"svg": "<svg onload='x()'/>"}], "instructions")");
        write(elsewhere.filePath("textured.keys-fx"), textured);
        for (const char *name : {"junk.keys-fx", "empty.keys-fx", "big.keys-fx", "textured.keys-fx", "missing.keys-fx"})
            QVERIFY2(!importKeysFx(library.path(), elsewhere.filePath(name)).isEmpty(), name);
        QVERIFY(!importKeysFx(library.path(), elsewhere.path()).isEmpty()); // a folder
        QVERIFY(listKeysFxLibrary(library.path()).isEmpty());
    }

    void anEffectFileIsReadInFullWithoutSavingAnything()
    {
        const QTemporaryDir dir;
        const QString source = dir.filePath("given.keys-fx");
        write(source, encodeKeysFx(named("Given")));
        KeysFx effect;
        QVERIFY(readKeysFxFile(source, &effect).isEmpty());
        QCOMPARE(QString::fromStdString(effect.name), QStringLiteral("Given"));
        QVERIFY(QDir(dir.path()).entryList({"*.keys-fx"}, QDir::Files).size() == 1); // nothing was written

        write(dir.filePath("bad.keys-fx"), R"({"format": "galleon-keys-fx", "version": 99})");
        QVERIFY(readKeysFxFile(dir.filePath("bad.keys-fx"), &effect).startsWith("this is not an effect that can be used"));
        QCOMPARE(readKeysFxFile(dir.path(), &effect), QStringLiteral("this is not a file")); // a folder
        QCOMPARE(readKeysFxFile(dir.filePath("missing.keys-fx"), &effect), QStringLiteral("this is not a file"));
        write(dir.filePath("big.keys-fx"), QByteArray(static_cast<qsizetype>(galleon::keyboard::MaxKeysFxFileBytes) + 1, ' '));
        QCOMPARE(readKeysFxFile(dir.filePath("big.keys-fx"), &effect), QStringLiteral("this file is too big for an effect"));
    }

    void aNameIsTakenWhenTheFileOrAnEffectOfThatNameIsThereWithoutRegardToCase()
    {
        const QTemporaryDir dir;
        QVERIFY(!keysFxNameIsTaken(dir.path(), "Ocean"));
        QVERIFY(saveKeysFx(dir.path(), named("Ocean")).isEmpty());
        QVERIFY(keysFxNameIsTaken(dir.path(), "Ocean"));
        QVERIFY(keysFxNameIsTaken(dir.path(), "OCEAN"));
        QVERIFY(keysFxNameIsTaken(dir.path(), "ocean"));
        QVERIFY(!keysFxNameIsTaken(dir.path(), "Ocean 2"));
    }

    void aFreeNameIsTheNameItselfOrTheFirstFreeNumber()
    {
        const QTemporaryDir dir;
        QCOMPARE(keysFxFreeName(dir.path(), "Beach"), std::string("Beach"));
        QVERIFY(saveKeysFx(dir.path(), named("Beach")).isEmpty());
        QCOMPARE(keysFxFreeName(dir.path(), "Beach"), std::string("Beach (2)"));
        const KeysFx second = named("Beach (2)");
        QVERIFY(saveKeysFx(dir.path(), second).isEmpty());
        QCOMPARE(keysFxFreeName(dir.path(), "Beach"), std::string("Beach (3)"));
        const std::string longest(galleon::keyboard::MaxKeysFxNameBytes, 'a');
        QVERIFY(saveKeysFx(dir.path(), named(longest.c_str())).isEmpty());
        const std::string cut = keysFxFreeName(dir.path(), longest);
        QVERIFY(cut != longest);
        QVERIFY(cut.size() <= galleon::keyboard::MaxKeysFxNameBytes);
        QVERIFY(cut.ends_with(" (2)"));
    }

    void anImportedEffectWithTheNameOfAnotherOneDoesNotReplaceIt()
    {
        const QTemporaryDir library;
        const QTemporaryDir elsewhere;
        QVERIFY(saveKeysFx(library.path(), named("Ocean")).isEmpty());
        const QByteArray mine = read(library.filePath("ocean.keys-fx"));
        write(elsewhere.filePath("o.keys-fx"), encodeKeysFx(named("Ocean")));
        QString file;
        QVERIFY(importKeysFx(library.path(), elsewhere.filePath("o.keys-fx"), &file).isEmpty());
        QCOMPARE(file, QStringLiteral("ocean-2.keys-fx"));
        QCOMPARE(read(library.filePath("ocean.keys-fx")), mine);
    }

    void anEffectIsExportedAsAFileThatTheReaderAcceptsAndIsNeverWrittenOverThePlayedCopy()
    {
        const QTemporaryDir library;
        const QTemporaryDir elsewhere;
        QVERIFY(saveKeysFx(library.path(), named("Ocean")).isEmpty());
        QVERIFY(useKeysFx(library.path(), "ocean.keys-fx").isEmpty());
        const QString target = elsewhere.filePath("my-ocean.keys-fx");
        QVERIFY(exportKeysFx(library.path(), "ocean.keys-fx", target).isEmpty());
        QCOMPARE(read(target), encodeKeysFx(named("Ocean")));
        QVERIFY(!exportKeysFx(library.path(), "ocean.keys-fx", elsewhere.filePath("no-extension")).isEmpty());
        QVERIFY(!exportKeysFx(library.path(), "ocean.keys-fx", elsewhere.filePath(".keys-fx")).isEmpty());
        QVERIFY(!exportKeysFx(library.path(), "ocean.keys-fx", elsewhere.path()).isEmpty());
        const QByteArray played = read(library.filePath("active.keys-fx"));
        QVERIFY(!exportKeysFx(library.path(), "ocean.keys-fx", library.filePath("active.keys-fx")).isEmpty());
        QCOMPARE(read(library.filePath("active.keys-fx")), played);
        QVERIFY(!exportKeysFx(library.path(), "../x.keys-fx", target).isEmpty()); // a name that is not a safe one
        QVERIFY(!exportKeysFx(library.path(), "absent.keys-fx", target).isEmpty());
    }

    void aNewEffectIsAValidOneUnderAFreeNameEachTime()
    {
        const QTemporaryDir library;
        QString first;
        QString second;
        QVERIFY(createKeysFx(library.path(), &first).isEmpty());
        QVERIFY(createKeysFx(library.path(), &second).isEmpty());
        QVERIFY(first != second);
        const auto list = listKeysFxLibrary(library.path());
        QCOMPARE(list.size(), 2);
        for (const auto &entry : list)
            QVERIFY(entry.usable);
    }

    void theBreathingAndTheColourCycleComeWithTheProgramAndTheCycleReturnsToItsFirstColour()
    {
        QStringList names;
        for (const KeysFx &preset : keysFxPresets())
            names << QString::fromStdString(preset.name);
        QVERIFY(names.contains("Breathing"));
        QVERIFY(names.contains("RGB cycle"));
        for (const KeysFx &preset : keysFxPresets()) {
            if (preset.name != "RGB cycle")
                continue;
            QVERIFY(preset.loop);
            const auto first = galleon::keyboard::keysFxColourAt(preset, 0.0);
            const auto nearEnd = galleon::keyboard::keysFxColourAt(preset, 11.0); // half way from the last colour (magenta) back to the first (red)
            QVERIFY(nearEnd.red == 255 && nearEnd.green == 0 && nearEnd.blue > 100 && nearEnd.blue < 160);
            QCOMPARE(first.red, uint8_t(255));
        }
    }

    void aFolderThatDoesNotExistIsAnEmptyList()
    {
        QVERIFY(listKeysFxLibrary(QStringLiteral("/nonexistent/keys-fx-folder")).isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestKeysFxLibrary)
#include "test_keysfxlibrary.moc"
