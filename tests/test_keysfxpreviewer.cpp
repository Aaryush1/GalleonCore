// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KeysFxPreviewer.h>

#include <KeysFxLibrary.h>

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

galleon::keyboard::KeysFx blueEffect(const char *name)
{
    galleon::keyboard::KeysFx effect;
    effect.name = name;
    effect.duration = 10.0;
    effect.keyframes = {{0.0, {0, 0, 100}, galleon::keyboard::KeysFxBlend::Step}};
    return effect;
}

QStringList filesOf(const QString &folder)
{
    return QDir(folder).entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
}

} // namespace

class TestKeysFxPreviewer : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void nothingIsPreviewedUntilAnEffectIsShown()
    {
        const QTemporaryDir dir;
        bosun::KeysFxPreviewer previewer(dir.path()); // NOLINT(misc-const-correctness): the tests call its non-const methods
        QVERIFY(!previewer.loaded());
        QCOMPARE(previewer.file(), QString());
        QCOMPARE(previewer.colourAt(1.0), QStringLiteral("#000000")); // dark, like a key that is out
        QVERIFY(previewer.ledColoursAt(1.0).isEmpty());
    }

    void aLibraryEffectIsShownAtTheColourItHasAtThatMoment()
    {
        const QTemporaryDir dir;
        QString file;
        QVERIFY(galleond::saveKeysFx(dir.path(), blueEffect("Blue"), &file).isEmpty());
        bosun::KeysFxPreviewer previewer(dir.path()); // NOLINT(misc-const-correctness): the tests call its non-const methods
        const QSignalSpy changed(&previewer, &bosun::KeysFxPreviewer::changed);
        QCOMPARE(previewer.show(file), QString());
        QVERIFY(previewer.loaded());
        QCOMPARE(previewer.file(), file);
        QCOMPARE(previewer.colourAt(3.0), QStringLiteral("#000064"));
        QCOMPARE(changed.count(), 1);
    }

    void lookingAtAnEffectWritesNothingAndNeverPlaysIt()
    {
        const QTemporaryDir dir;
        QString file;
        QVERIFY(galleond::saveKeysFx(dir.path(), blueEffect("Blue"), &file).isEmpty());
        const QStringList before = filesOf(dir.path());
        QByteArray bytesBefore;
        {
            QFile f(QDir(dir.path()).filePath(file));
            QVERIFY(f.open(QIODevice::ReadOnly));
            bytesBefore = f.readAll();
        }
        bosun::KeysFxPreviewer previewer(dir.path()); // NOLINT(misc-const-correctness): the tests call its non-const methods
        QCOMPARE(previewer.show(file), QString());
        static_cast<void>(previewer.colourAt(1.0));
        static_cast<void>(previewer.ledColoursAt(1.0));
        previewer.clear();
        QCOMPARE(filesOf(dir.path()), before); // no new file, in particular no active.keys-fx: that is what galleond plays
        QVERIFY(!QFile::exists(QDir(dir.path()).filePath(QStringLiteral("active.keys-fx"))));
        QFile f(QDir(dir.path()).filePath(file));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), bytesBefore); // and the file is untouched
    }

    void aFileThatIsRefusedShowsNothingNotTheEffectBeforeIt()
    {
        const QTemporaryDir dir;
        QString good;
        QVERIFY(galleond::saveKeysFx(dir.path(), blueEffect("Blue"), &good).isEmpty());
        QFile bad(QDir(dir.path()).filePath(QStringLiteral("broken.keys-fx")));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("this is not an effect");
        bad.close();
        bosun::KeysFxPreviewer previewer(dir.path()); // NOLINT(misc-const-correctness): the tests call its non-const methods
        QCOMPARE(previewer.show(good), QString());
        QVERIFY(!previewer.show(QStringLiteral("broken.keys-fx")).isEmpty());
        QVERIFY(!previewer.loaded());
        QCOMPARE(previewer.colourAt(1.0), QStringLiteral("#000000"));
    }

    void aNameThatIsNotAFileOfTheLibraryIsRefused()
    {
        const QTemporaryDir dir;
        bosun::KeysFxPreviewer previewer(dir.path()); // NOLINT(misc-const-correctness): the tests call its non-const methods
        for (const char *name : {"../outside.keys-fx", "/tmp/outside.keys-fx", "active.keys-fx", "x.txt", "A.keys-fx"}) {
            QVERIFY2(!previewer.show(QString::fromLatin1(name)).isEmpty(), name);
            QVERIFY2(!previewer.loaded(), name);
        }
    }

    void showingNothingClearsThePreview()
    {
        const QTemporaryDir dir;
        QString file;
        QVERIFY(galleond::saveKeysFx(dir.path(), blueEffect("Blue"), &file).isEmpty());
        bosun::KeysFxPreviewer previewer(dir.path()); // NOLINT(misc-const-correctness): the tests call its non-const methods
        QCOMPARE(previewer.show(file), QString());
        QCOMPARE(previewer.show(QString()), QString());
        QVERIFY(!previewer.loaded());
    }

    void aPreviewRunWithoutAFolderShowsNothing()
    {
        bosun::KeysFxPreviewer previewer{QString()};
        QVERIFY(!previewer.show(QStringLiteral("blue.keys-fx")).isEmpty());
        QVERIFY(!previewer.loaded());
    }
};

QTEST_APPLESS_MAIN(TestKeysFxPreviewer)
#include "test_keysfxpreviewer.moc"
