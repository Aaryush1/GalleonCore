// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <BosunBackend.h>
#include <PagesConfig.h>
#include <ThemeOffer.h>

#include "ThemeOfferSamples.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

// A theme given as a file (a double click on a .gctheme file): shown first, installed only when the person says yes, with its dial settings only when they ask, and what was
// shown is what is installed. The same on Linux and on Windows: the files of one folder and nothing of the system.
class TestThemeOffer : public QObject
{
    Q_OBJECT

    static bool write(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
    }

    static QByteArray read(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static bosun::BosunBackend::Tools tools(const QString &root)
    {
        return {.ffprobe = "/nonexistent", .ffmpeg = "/nonexistent", .thumbnailFolder = root + "/thumbs", .wallpaperRoot = root + "/wallpapers"};
    }

    // A real theme file, exported by the same code that makes them: one page called "Mine" with a key and a volume dial.
    static QString aThemeFile(const QString &root, const QString &name = QStringLiteral("Mine"))
    {
        const QString source = root + "/source/pages.json";
        const QByteArray pages = themeoffersamples::mine(name.toUtf8());
        if (!QDir().mkpath(root + "/source") || !write(source, pages))
            return {};
        bosun::BosunBackend from(source, tools(root));
        const QVariantMap exported = from.exportTheme(0, root + "/" + name, {{"author", "A. Person"}, {"license", "CC-BY-SA-4.0"}, {"includeDials", true}, {"description", "My keys"}});
        return exported.value("ok").toBool() ? exported.value("file").toString() : QString();
    }

    static galleond::PagesConfig configOf(const QString &file)
    {
        return galleond::parsePagesConfig(read(file)).config.value_or(galleond::PagesConfig{});
    }

private Q_SLOTS:
    void aThemeThatIsOfferedIsShownAndNothingIsInstalledBeforeTheAnswer()
    {
        const QTemporaryDir dir;
        const QString theme = aThemeFile(dir.path());
        QVERIFY(!theme.isEmpty());
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        const QByteArray before = read(pages);
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        const QSignalSpy installed(&backend, &bosun::BosunBackend::themeInstalled);
        const QSignalSpy shown(&offer, &bosun::ThemeOffer::incomingChanged);
        QVERIFY(offer.incoming().isEmpty());

        offer.offerFile(theme);
        QCOMPARE(shown.size(), 1);
        const QVariantMap info = offer.incoming();
        QCOMPARE(info.value("name").toString(), QStringLiteral("Mine"));
        QCOMPARE(info.value("author").toString(), QStringLiteral("A. Person"));
        QCOMPARE(info.value("license").toString(), QStringLiteral("CC-BY-SA-4.0"));
        QCOMPARE(info.value("description").toString(), QStringLiteral("My keys"));
        QCOMPARE(info.value("keys").toInt(), 1);
        QCOMPARE(info.value("hasDials").toBool(), true);
        QCOMPARE(backend.themes().size(), 2); // nothing is installed yet
        QCOMPARE(installed.size(), 0);
        QCOMPARE(read(pages), before); // and the pages file is byte for byte what it was
    }

    void sayingYesInstallsTheThemeThatWasShownAsANewTabAndLeavesTheDialsAlone()
    {
        const QTemporaryDir dir;
        const QString theme = aThemeFile(dir.path());
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        const QSignalSpy installed(&backend, &bosun::BosunBackend::themeInstalled);
        offer.offerFile(theme);

        const QVariantMap answer = offer.confirm(false);
        QVERIFY2(answer.value("ok").toBool(), qPrintable(answer.value("errors").toStringList().join(';')));
        QVERIFY(offer.incoming().isEmpty()); // the question is over
        QCOMPARE(backend.themes().size(), 3);
        QCOMPARE(installed.size(), 1);
        QCOMPARE(installed.constFirst().at(0).toInt(), 2);
        const galleond::PagesConfig config = configOf(pages);
        QCOMPARE(config.themes.size(), std::size_t{3});
        QCOMPARE(config.themes.back().name, QStringLiteral("Mine"));
        QVERIFY(config.dials.at(0) == galleond::PagesConfig{}.dials.at(0)); // the dials are shared by every tab: not touched unless asked
    }

    void theDialSettingsOfAThemeAreAppliedOnlyWhenAsked()
    {
        const QTemporaryDir dir;
        const QString theme = aThemeFile(dir.path());
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        offer.offerFile(theme);
        QVERIFY(offer.confirm(true).value("ok").toBool());
        QVERIFY(!(configOf(pages).dials.at(0) == galleond::PagesConfig{}.dials.at(0))); // now the volume dial of the theme is in force
    }

    void sayingNoInstallsNothing()
    {
        const QTemporaryDir dir;
        const QString theme = aThemeFile(dir.path());
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        const QByteArray before = read(pages);
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        offer.offerFile(theme);
        offer.dismiss();
        QVERIFY(offer.incoming().isEmpty());
        QVERIFY(!offer.confirm(false).value("ok").toBool()); // nothing is left to confirm
        QCOMPARE(read(pages), before);
        QCOMPARE(backend.themes().size(), 2);
    }

    void aThemeWhoseNameIsTakenIsShownAndInstalledUnderAFreeNameAndTheOldOneIsNotTouched()
    {
        const QTemporaryDir dir;
        const QString theme = aThemeFile(dir.path(), QStringLiteral("Music")); // a tab and a page called like mine
        QVERIFY(!theme.isEmpty());
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        offer.offerFile(theme);
        QVERIFY(offer.incoming().value("name").toString() != QStringLiteral("Music")); // the name it would get here, with a number
        QVERIFY(offer.confirm(false).value("ok").toBool());
        const galleond::PagesConfig config = configOf(pages);
        QCOMPARE(config.themes.size(), std::size_t{3});
        QCOMPARE(config.themes.at(1).name, QStringLiteral("Music")); // the existing tab is as it was
        QCOMPARE(config.pages.value("music").keys.at(0).value_or(galleond::KeyConfig{}).label, QStringLiteral("Next")); // and so is its page
    }

    void aFileThatIsNotAThemeIsShownWithItsReasonAndNothingCanBeInstalled()
    {
        const QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        QVERIFY(write(dir.filePath("bad.gctheme"), "this is not a theme"));
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        offer.offerFile(dir.filePath("bad.gctheme"));
        QVERIFY(offer.incoming().contains("error"));
        QVERIFY(!offer.incoming().contains("name"));
        QVERIFY(!offer.confirm(false).value("ok").toBool());
        QCOMPARE(backend.themes().size(), 2);
        offer.offerFile(dir.path()); // a folder
        QVERIFY(offer.incoming().contains("error"));
        offer.offerFile(dir.filePath("missing.gctheme"));
        QVERIFY(offer.incoming().contains("error"));
    }

    void theThemeThatWasShownIsTheOneThatIsInstalledEvenIfTheFileChangesAfterwards()
    {
        const QTemporaryDir dir;
        const QString shown = aThemeFile(dir.path(), QStringLiteral("Shown"));
        const QString other = aThemeFile(dir.path(), QStringLiteral("Swapped"));
        QVERIFY(!shown.isEmpty() && !other.isEmpty());
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        offer.offerFile(shown);
        QVERIFY(write(shown, read(other))); // the file is replaced while the question is asked
        QVERIFY(offer.confirm(false).value("ok").toBool());
        QCOMPARE(configOf(pages).themes.back().name, QStringLiteral("Shown"));
    }

    void aLaterOfferReplacesTheOneThatWaits()
    {
        const QTemporaryDir dir;
        const QString first = aThemeFile(dir.path(), QStringLiteral("First"));
        const QString second = aThemeFile(dir.path(), QStringLiteral("Second"));
        QVERIFY(QDir().mkpath(dir.filePath("target")));
        const QString pages = dir.filePath("target/pages.json");
        QVERIFY(write(pages, themeoffersamples::controlAndMusic()));
        bosun::BosunBackend backend(pages, tools(dir.path()));
        bosun::ThemeOffer offer(backend);
        offer.offerFile(first);
        offer.offerFile(second);
        QCOMPARE(offer.incoming().value("name").toString(), QStringLiteral("Second"));
        QVERIFY(offer.confirm(false).value("ok").toBool());
        QCOMPARE(backend.themes().size(), 3); // one theme, the one that was shown last
    }
};

QTEST_MAIN(TestThemeOffer)
#include "test_themeoffer.moc"
