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
};

QTEST_APPLESS_MAIN(TestGameKeysConfig)
#include "test_gamekeysconfig.moc"
