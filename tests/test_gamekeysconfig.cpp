// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The keys of a game as they are stored in the game profile of widgets.json: strictly read (the file can be edited or damaged), written in one form,
// and a profile that is not valid loses its keys but keeps the rest.
#include <GameKeysConfig.h>

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace galleond;
using galleon::keyboard::GameKeys;
using galleon::keyboard::Rgb;

namespace {

// JSON written with single quotes (so that the tests stay readable): they are turned into the double quotes of JSON.
QVariantMap profileOf(QString text)
{
    text.replace(QLatin1Char('\''), QLatin1Char('"'));
    return QJsonDocument::fromJson(text.toUtf8()).object().toVariantMap();
}

} // namespace

class TestGameKeysConfig : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theKeyOfAProfileIsTheLowerCaseFileNameWhateverThePath()
    {
        QCOMPARE(gameProfileKey("Game.EXE"), QStringLiteral("game.exe"));
        QCOMPARE(gameProfileKey("C:\\Program Files\\NeuroHell\\NeuroHell.exe"), QStringLiteral("neurohell.exe"));
        QCOMPARE(gameProfileKey("/home/paul/games/cs2"), QStringLiteral("cs2"));
        QCOMPARE(gameProfileKey("  Spaces.exe "), QStringLiteral("spaces.exe"));
        QVERIFY(gameProfileKey("").isEmpty());
        QVERIFY(gameProfileKey("folder/").isEmpty());
    }

    void aColourIsExactlyAHashAndSixHexadecimalDigits()
    {
        const auto orange = parseGameColour("#FF7800");
        QVERIFY(orange.has_value());
        QVERIFY(orange.value_or(Rgb{}) == (Rgb{255, 120, 0}));
        QVERIFY(parseGameColour("#ff7800").has_value());
        for (const char *bad : {"", "ff7800", "#ff780", "#ff78000", "#ff 780", "#ff78gg", "#+f7800", "#-f7800", "orange", "#fff", " #ff7800", "#ff7800 "})
            QVERIFY2(!parseGameColour(bad).has_value(), bad);
        QCOMPARE(gameColourText({255, 120, 0}), QStringLiteral("#ff7800"));
        QCOMPARE(gameColourText({0, 0, 0}), QStringLiteral("#000000"));
        QCOMPARE(gameColourText({1, 2, 10}), QStringLiteral("#01020a"));
    }

    void theKeysOfAProfileAreReadWithTheirColourInTheirOwnForm()
    {
        const auto parsed = parseGameKeys(profileOf("{'keys': ['w', 'A', 'left shift'], 'colour': '#00C8FF'}"));
        QVERIFY(parsed.has_value());
        const GameKeys keys = parsed.value_or(GameKeys{});
        const std::vector<std::string> names{"W", "A", "Left Shift"};
        QCOMPARE(keys.keys, names);
        QVERIFY(keys.colour == (Rgb{0, 200, 255}));
    }

    void withoutAColourTheDefaultOneIsUsed()
    {
        const auto parsed = parseGameKeys(profileOf("{'keys': ['W']}"));
        QVERIFY(parsed.has_value());
        QVERIFY(parsed.value_or(GameKeys{}).colour == galleon::keyboard::DefaultGameColour);
    }

    void nothingThatIsNotAValidSettingIsEverHalfRead()
    {
        for (const char *bad : {
                 "{}",                                              // no keys
                 "{'title': 'x'}",                                  // no keys
                 "{'keys': []}",                                    // empty
                 "{'keys': 'W'}",                                   // not a list
                 "{'keys': {'0': 'W'}}",                            // not a list
                 "{'keys': [1, 2]}",                                // not strings
                 "{'keys': ['W', 2]}",                              // one that is not
                 "{'keys': ['W', null]}",
                 "{'keys': ['Banana']}",                            // unknown
                 "{'keys': ['W', 'w']}",                            // twice
                 "{'keys': ['W', 'A', 'S', 'D', 'Q', 'E', 'R', 'F', 'T', 'G', 'Z', 'X', 'C', 'V', 'B', 'N', 'M']}", // 17
                 "{'keys': ['WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW']}", // longer than a name
                 "{'keys': ['W'], 'colour': 'orange'}",             // a colour that is not one
                 "{'keys': ['W'], 'colour': 255}",
                 "{'keys': ['W'], 'colour': null}",
                 "{'keys': ['W'], 'colour': ''}"})
            QVERIFY2(!parseGameKeys(profileOf(bad)).has_value(), bad);
    }

    void sixteenKeysAreRead()
    {
        const auto parsed = parseGameKeys(profileOf("{'keys': ['A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P']}"));
        QVERIFY(parsed.has_value());
        QCOMPARE(int(parsed.value_or(GameKeys{}).keys.size()), 16);
    }

    void whatIsWrittenIsReadBackTheSame()
    {
        GameKeys keys;
        keys.keys = {"W", "A", "S", "D"};
        keys.colour = {10, 20, 30};
        const QVariantMap encoded = encodeGameKeys(keys);
        QCOMPARE(encoded.value("colour").toString(), QStringLiteral("#0a141e"));
        QCOMPARE(encoded.value("keys").toStringList(), (QStringList{"W", "A", "S", "D"}));
        const auto back = parseGameKeys(encoded);
        QVERIFY(back.has_value());
        QVERIFY(back.value_or(GameKeys{}) == keys);
    }

    void theEffectOfAProfileIsTheFileNameOfAnEffectOfTheLibraryAndNothingElse()
    {
        QCOMPARE(parseGameEffect(profileOf(QStringLiteral("{'effect': 'ocean.keys-fx'}"))).value_or(QString()), QStringLiteral("ocean.keys-fx"));
        QCOMPARE(parseGameEffect(profileOf(QStringLiteral("{'effect': 'ocean-2.keys-fx'}"))).value_or(QString()), QStringLiteral("ocean-2.keys-fx"));
        for (const char *bad : {"{}", "{'effect': 3}", "{'effect': ''}", "{'effect': 'active.keys-fx'}", "{'effect': '../ocean.keys-fx'}",
                                "{'effect': '/home/x/ocean.keys-fx'}", "{'effect': 'C:\\\\x.keys-fx'}", "{'effect': 'a/b.keys-fx'}", "{'effect': 'Ocean.keys-fx'}",
                                "{'effect': 'ocean.json'}", "{'effect': 'ocean.keys-fx\\n'}", "{'effect': ['ocean.keys-fx']}", "{'effect': null}"})
            QVERIFY2(!parseGameEffect(profileOf(QString::fromLatin1(bad))).has_value(), bad);
    }
    void aGameWithAnEffectAndNoKeysKeepsItsEffect()
    {
        const QVariantMap clean = sanitizeGameProfiles(profileOf(QStringLiteral(
            "{'a.exe': {'title': 'A', 'effect': 'ocean.keys-fx'},"
            " 'b.exe': {'title': 'B', 'keys': ['Banana'], 'effect': 'embers.keys-fx'}}")));
        QCOMPARE(parseGameEffect(clean.value("a.exe").toMap()).value_or(QString()), QStringLiteral("ocean.keys-fx"));
        QVERIFY(!parseGameKeys(clean.value("a.exe").toMap()).has_value()); // the effect does not need keys
        // Bad keys cost the keys, never the effect: the two settings are independent.
        QVERIFY(!clean.value("b.exe").toMap().contains("keys"));
        QCOMPARE(parseGameEffect(clean.value("b.exe").toMap()).value_or(QString()), QStringLiteral("embers.keys-fx"));
    }
    void anEffectThatIsNotAFileNameOfTheLibraryIsLostAloneWithTheRestKept()
    {
        const QVariantMap clean = sanitizeGameProfiles(profileOf(QStringLiteral(
            "{'a.exe': {'title': 'A', 'image': '/a.png', 'keys': ['W'], 'colour': '#ff0000', 'effect': '../../x/ocean.keys-fx'}}")));
        const QVariantMap profile = clean.value("a.exe").toMap();
        QVERIFY(!profile.contains("effect"));
        QCOMPARE(profile.value("title").toString(), QStringLiteral("A"));
        QCOMPARE(profile.value("image").toString(), QStringLiteral("/a.png"));
        QVERIFY(parseGameKeys(profile).has_value());
    }
    void theEffectOfARunningGameIsFoundByItsExecutableThenByItsTitle()
    {
        const QVariantMap profiles = profileOf(QStringLiteral(
            "{'launcher.exe': {'title': 'Doom Eternal', 'effect': 'embers.keys-fx'},"
            " 'doom.exe': {'title': 'Doom Eternal'},"
            " 'own.exe': {'title': 'Doom Eternal', 'effect': 'aurora.keys-fx'},"
            " 'other.exe': {'title': 'Other', 'effect': 'calm.keys-fx'}}"));
        QCOMPARE(gameEffectForRunning(profiles, "C:\\Games\\Own.EXE", "Doom Eternal").value_or(QString()), QStringLiteral("aurora.keys-fx")); // its own first
        QCOMPARE(gameEffectForRunning(profiles, "doom.exe", "DOOM - Eternal").value_or(QString()), QStringLiteral("embers.keys-fx")); // else the same title
        QVERIFY(!gameEffectForRunning(profiles, "unknown.exe", "").has_value()); // no title: nothing is guessed
        QVERIFY(!gameEffectForRunning(profiles, "unknown.exe", "Not a game of the file").has_value());
    }
    void aProfileHoldingOnlyAnEffectIsNotEmpty()
    {
        QVERIFY(isEmptyGameProfile({}));
        QVERIFY(isEmptyGameProfile(profileOf(QStringLiteral("{'keys': []}"))));
        QVERIFY(!isEmptyGameProfile(profileOf(QStringLiteral("{'effect': 'ocean.keys-fx'}"))));
        QVERIFY(!isEmptyGameProfile(profileOf(QStringLiteral("{'title': 'A'}"))));
        QVERIFY(!isEmptyGameProfile(profileOf(QStringLiteral("{'keys': ['W']}"))));
    }
    void aProfileWithBadKeysKeepsItsTitleAndImageAndLosesTheKeys()
    {
        const QVariantMap profiles = profileOf(QStringLiteral(
            "{'good.exe': {'title': 'Good', 'image': '/a.png', 'keys': ['W', 'A'], 'colour': '#ff0000'},"
            " 'bad.exe':  {'title': 'Bad', 'image': '/b.png', 'keys': ['Banana'], 'colour': '#00ff00'},"
            " 'lonely.exe': {'title': 'Lonely', 'colour': '#0000ff'},"
            " 'text.exe': 'not a profile',"
            " 'plain.exe': {'title': 'Plain'}}"));
        const QVariantMap clean = sanitizeGameProfiles(profiles);
        QVERIFY(parseGameKeys(clean.value("good.exe").toMap()).has_value());
        QCOMPARE(clean.value("good.exe").toMap().value("title").toString(), QStringLiteral("Good"));
        const QVariantMap bad = clean.value("bad.exe").toMap();
        QCOMPARE(bad.value("title").toString(), QStringLiteral("Bad"));
        QCOMPARE(bad.value("image").toString(), QStringLiteral("/b.png"));
        QVERIFY(!bad.contains("keys"));
        QVERIFY(!bad.contains("colour"));
        QVERIFY(!clean.value("lonely.exe").toMap().contains("colour")); // a colour with no keys is nothing
        QCOMPARE(clean.value("lonely.exe").toMap().value("title").toString(), QStringLiteral("Lonely"));
        QVERIFY(!clean.contains("text.exe")); // not a map: dropped
        QCOMPARE(clean.value("plain.exe").toMap().value("title").toString(), QStringLiteral("Plain"));
    }

    void aClickAddsAKeyThatIsNotThereAndTakesAwayOneThatIs()
    {
        const auto added = toggledGameKey({"W"}, "a");
        QCOMPARE(added.keys, (QStringList{"W", "A"})); // the name is kept in its own form
        QVERIFY(added.problem.isEmpty());
        const auto removed = toggledGameKey({"W", "A"}, "W");
        QCOMPARE(removed.keys, (QStringList{"A"}));
        QVERIFY(toggledGameKey({"W"}, "w").keys.isEmpty()); // the capitals do not matter
    }

    void aClickOnAnUnknownNameOrAFullListChangesNothingAndSaysWhy()
    {
        const QStringList some{"W", "A"};
        const auto unknown = toggledGameKey(some, "NoSuchKey");
        QCOMPARE(unknown.keys, some);
        QVERIFY(!unknown.problem.isEmpty());
        QVERIFY(!toggledGameKey(some, QString(40, 'x')).problem.isEmpty());
        QStringList full;
        for (const char *name : {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P"})
            full.push_back(name);
        const auto tooMany = toggledGameKey(full, "Q");
        QCOMPARE(tooMany.keys, full);
        QVERIFY(!tooMany.problem.isEmpty());
        QCOMPARE(toggledGameKey(full, "P").keys.size(), 15); // a full list can still lose one
    }

    void theFpsPresetAndTheNameOfACapComeFromTheTables()
    {
        QCOMPARE(fpsGameKeyNames(), (QStringList{"W", "A", "S", "D"}));
        QCOMPARE(gameKeyNameOfUsage(0x1A), QStringLiteral("W")); // HID usage of the physical W
        QVERIFY(gameKeyNameOfUsage(-1).isEmpty());
        QVERIFY(gameKeyNameOfUsage(0x10000).isEmpty());
        QVERIFY(gameKeyNameOfUsage(0xFE00).isEmpty());
    }

    void aGameWithSeveralExecutablesIsOneEntryOfTheMenu()
    {
        const QVariantMap profiles{{"neurohell.exe", QVariantMap{{"title", "NeuroHell"}}},
                                   {"neurohell-win64-shipping.exe", QVariantMap{{"title", "neurohell "}}}, // the capitals and the blanks do not matter
                                   {"launcher.exe", QVariantMap{{"title", "NeuroHell"}}},
                                   {"cs2.exe", QVariantMap{{"title", "Counter-Strike 2"}}}};
        const auto menu = gameMenuEntries(profiles, {}, {});
        QCOMPARE(menu.size(), 2);
        QCOMPARE(menu[0].label, QStringLiteral("Counter-Strike 2")); // sorted by name
        QCOMPARE(menu[1].processes, (QStringList{"launcher.exe", "neurohell-win64-shipping.exe", "neurohell.exe"}));
        QVERIFY(!menu[1].running);
    }

    void aProfileWithoutATitleStandsAloneUnderItsExecutable()
    {
        const auto menu = gameMenuEntries({{"game.exe", QVariantMap{{"keys", QVariantList{"W"}}}}, {"other.exe", QVariantMap{}}}, {}, {});
        QCOMPARE(menu.size(), 2);
        QCOMPARE(menu[0].label, QStringLiteral("game.exe"));
        QCOMPARE(menu[0].processes, (QStringList{"game.exe"}));
    }

    void theGameThatRunsJoinsItsEntryOrBecomesOne()
    {
        const QVariantMap profiles{{"neurohell.exe", QVariantMap{{"title", "NeuroHell"}}}};
        // a new executable of a game that is known by its title: the same entry, now running
        auto menu = gameMenuEntries(profiles, "C:\\Games\\NeuroHell-Win64-Shipping.EXE", "NeuroHell");
        QCOMPARE(menu.size(), 1);
        QVERIFY(menu[0].running);
        QCOMPARE(menu[0].processes, (QStringList{"neurohell-win64-shipping.exe", "neurohell.exe"}));
        // a game that has no profile at all: an entry of its own, so that it can be chosen
        menu = gameMenuEntries(profiles, "cs2.exe", "Counter-Strike 2");
        QCOMPARE(menu.size(), 2);
        QCOMPARE(menu[0].label, QStringLiteral("Counter-Strike 2"));
        QVERIFY(menu[0].running);
        QVERIFY(!menu[1].running);
        // without a title it is known by its executable
        menu = gameMenuEntries({}, "mystery.exe", {});
        QCOMPARE(menu.size(), 1);
        QCOMPARE(menu[0].label, QStringLiteral("mystery.exe"));
        // nothing runs: nothing is added
        QCOMPARE(gameMenuEntries(profiles, {}, "NeuroHell").size(), 1);
        QVERIFY(!gameMenuEntries(profiles, {}, "NeuroHell")[0].running);
    }

    void anInstalledGameIsAnEntryEvenBeforeItsFirstLaunchAndNeverTwice()
    {
        const QVariantMap profiles{{"neurohell.exe", QVariantMap{{"title", "NeuroHell"}}}};
        const auto menu = gameMenuEntries(profiles, {}, {}, {"Hades", " hades ", "neurohell", "", "Celeste"});
        QCOMPARE(menu.size(), 3); // Celeste, Hades, NeuroHell: the title that has a profile is not repeated, nor the blanks and the capitals
        QCOMPARE(menu[0].label, QStringLiteral("Celeste"));
        QVERIFY(menu[0].processes.isEmpty()); // no executable known yet
        QCOMPARE(menu[2].processes, (QStringList{"neurohell.exe"}));
    }

    void theSameGameWrittenDifferentlyIsOneEntryAndFindsItsKeys()
    {
        // the launcher writes "Medal of Honor: Allied Assault", the program is "Medal Of Honor - Allied Assault"
        const QVariantMap keys{{"keys", QVariantList{"W"}}, {"colour", "#00ff00"}, {"title", "Medal of Honor: Allied Assault"}};
        const QVariantMap profiles{{gameTitleProfileKey("Medal of Honor: Allied Assault"), keys}};
        const auto entries = gameMenuEntries(profiles, "medal of honor - allied assault", "Medal Of Honor Allied Assault",
                                             {"Medal of Honor: Allied Assault"});
        QCOMPARE(entries.size(), 1);
        QVERIFY(entries.first().running);
        QVERIFY(gameKeysForRunning(profiles, "medal of honor - allied assault", "Medal Of Honor Allied Assault").has_value());
        QVERIFY(!gameKeysForRunning(profiles, "other", "Medal of Honor: Spearhead").has_value());
    }
    void theKeysOfATitleAreFoundByAnyExecutableOfTheGameThatRuns()
    {
        const QVariantMap keys{{"keys", QVariantList{"W", "A"}}, {"colour", "#00ff00"}};
        QVariantMap byTitle = keys;
        byTitle["title"] = "Hades";
        QVariantMap own = keys;
        own["keys"] = QVariantList{"Space"};
        own["title"] = "Hades";
        const QVariantMap profiles{{gameTitleProfileKey("Hades"), byTitle}, {"hades.exe", QVariantMap{{"title", "Hades"}}}};
        // the executable has no keys of its own: those of the title
        const auto found = gameKeysForRunning(profiles, "C:\\Games\\Hades.exe", " HADES ");
        if (!found) {
            QFAIL("the keys of the title were not found");
            return;
        }
        QCOMPARE(found->keys, (std::vector<std::string>{"W", "A"}));
        // without the title of the game that runs there is nothing to find it by
        QVERIFY(!gameKeysForRunning(profiles, "hades.exe", {}).has_value());
        QVERIFY(!gameKeysForRunning(profiles, "other.exe", "Another game").has_value());
        // the keys of the executable come first
        QVariantMap withOwn = profiles;
        withOwn["hades.exe"] = own;
        const auto first = gameKeysForRunning(withOwn, "hades.exe", "Hades");
        if (!first) {
            QFAIL("the keys of the executable were not found");
            return;
        }
        QCOMPARE(first->keys, (std::vector<std::string>{"Space"}));
    }

    void theKeyOfAGameKnownByItsTitleCannotBeCutAtASlash()
    {
        QCOMPARE(gameTitleProfileKey(" Fate/Grand Order "), QStringLiteral("game:fategrandorder"));
        QCOMPARE(gameTitleProfileKey("A\\B"), QStringLiteral("game:ab"));
        QCOMPARE(gameProfileKey(gameTitleProfileKey("Fate/Grand Order")), QStringLiteral("game:fategrandorder")); // survives gameProfileKey
    }
};

QTEST_APPLESS_MAIN(TestGameKeysConfig)
#include "test_gamekeysconfig.moc"
