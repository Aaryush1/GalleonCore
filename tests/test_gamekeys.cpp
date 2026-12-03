// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The keys that the game mode lights for a game: a fixed, bounded setting that is checked before anything uses it, and that reads no key press.
#include <galleon/keyboard/GameKeys.h>
#include <galleon/keyboard/KeySignals.h>

#include <QTest>

#include <map>

using namespace galleon::keyboard;

namespace {

// A key map that is a plain table: each key has the LED that the test gives it, and the others have none (not measured).
std::function<std::optional<std::uint16_t>(HidUsage)> mapOf(const std::map<std::string, std::uint16_t> &leds)
{
    return [leds](HidUsage usage) -> std::optional<std::uint16_t> {
        const std::optional<const char *> name = keyName(usage);
        if (!name)
            return std::nullopt;
        const auto found = leds.find(*name);
        return found == leds.end() ? std::nullopt : std::optional<std::uint16_t>(found->second);
    };
}

GameKeys keysOf(std::vector<std::string> names)
{
    GameKeys keys;
    keys.keys = std::move(names);
    return keys;
}

} // namespace

class TestGameKeys : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theFpsPresetIsExactlyTheFourPhysicalKeysOfMovementAndIsValid()
    {
        const std::vector<std::string> expected{"W", "A", "S", "D"};
        QCOMPARE(fpsKeys(), expected);
        QCOMPARE(int(check(keysOf(fpsKeys())).error), int(GameKeysError::Ok));
    }

    void aSettingWithNoKeyIsRefused()
    {
        QCOMPARE(int(check(keysOf({})).error), int(GameKeysError::Empty));
    }

    void aSettingIsBoundedAndSixteenKeysAreAllowedButNotSeventeen()
    {
        std::vector<std::string> names;
        for (const char *name : {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P"})
            names.emplace_back(name);
        QCOMPARE(int(names.size()), MaxGameKeys);
        QCOMPARE(int(check(keysOf(names)).error), int(GameKeysError::Ok));
        names.emplace_back("Q");
        QCOMPARE(int(check(keysOf(names)).error), int(GameKeysError::TooMany));
    }

    void aNameThatIsNotInTheTableIsRefusedAndNamed()
    {
        const GameKeysCheck found = check(keysOf({"W", "Banana", "S"}));
        QCOMPARE(int(found.error), int(GameKeysError::UnknownKey));
        QCOMPARE(found.key, std::string("Banana"));
        // Nothing is tolerated that is not a whole name: no spaces trimmed, no part of a name.
        QCOMPARE(int(check(keysOf({" W"})).error), int(GameKeysError::UnknownKey));
        QCOMPARE(int(check(keysOf({"Wasd"})).error), int(GameKeysError::UnknownKey));
        QCOMPARE(int(check(keysOf({""})).error), int(GameKeysError::UnknownKey));
    }

    void theSamePhysicalKeyTwiceIsRefusedWhateverTheCapitals()
    {
        const GameKeysCheck found = check(keysOf({"W", "A", "w"}));
        QCOMPARE(int(found.error), int(GameKeysError::DuplicateKey));
        QCOMPARE(found.key, std::string("w"));
    }

    void theLedsAreTheOnesOfTheKeyMapInTheOrderOfTheKeys()
    {
        const auto map = mapOf({{"W", 26}, {"A", 4}, {"S", 22}, {"D", 7}});
        const std::optional<ResolvedGameKeys> found = resolveGameKeys(keysOf(fpsKeys()), map);
        QVERIFY(found.has_value());
        const ResolvedGameKeys resolved = found.value_or(ResolvedGameKeys{});
        const std::vector<std::uint16_t> expected{26, 4, 22, 7};
        QCOMPARE(resolved.leds, expected);
        QVERIFY(resolved.unmeasured.empty());
    }

    void aKeyWhoseLightIsNotMeasuredIsReportedAndTheOthersStillLight()
    {
        const auto map = mapOf({{"W", 26}, {"A", 4}, {"D", 7}}); // S has no LED yet
        const std::optional<ResolvedGameKeys> found = resolveGameKeys(keysOf(fpsKeys()), map);
        QVERIFY(found.has_value());
        const ResolvedGameKeys resolved = found.value_or(ResolvedGameKeys{});
        const std::vector<std::uint16_t> leds{26, 4, 7};
        const std::vector<std::string> unmeasured{"S"};
        QCOMPARE(resolved.leds, leds);
        QCOMPARE(resolved.unmeasured, unmeasured);
    }

    void twoKeysOfOneLedGiveThatLedOnce()
    {
        const auto map = mapOf({{"W", 26}, {"A", 26}});
        const std::optional<ResolvedGameKeys> found = resolveGameKeys(keysOf({"W", "A"}), map);
        QVERIFY(found.has_value());
        const ResolvedGameKeys resolved = found.value_or(ResolvedGameKeys{});
        const std::vector<std::uint16_t> expected{26};
        QCOMPARE(resolved.leds, expected);
    }

    void nothingIsLitForASettingThatIsNotValidOrWithoutAKeyMap()
    {
        const auto map = mapOf({{"W", 26}});
        QVERIFY(!resolveGameKeys(keysOf({}), map).has_value());
        QVERIFY(!resolveGameKeys(keysOf({"W", "Banana"}), map).has_value());
        QVERIFY(!resolveGameKeys(keysOf({"W", "w"}), map).has_value());
        QVERIFY(!resolveGameKeys(keysOf({"W"}), nullptr).has_value());
    }

    void theReservedClientNameIsAValidNameForTheSignalBoardAndTheSettingFitsIt()
    {
        QVERIFY(isValidClientName(GameSignalClient));
        // The keys of a game fit what one client of the board may hold, so the board never refuses them for their number.
        QVERIFY(MaxGameKeys <= MaxSignalsPerClient);
    }

    void theDefaultColourIsOrangeLikeTheExamplesOfTheSignalTool()
    {
        QCOMPARE(int(DefaultGameColour.red), 255);
        QCOMPARE(int(DefaultGameColour.green), 120);
        QCOMPARE(int(DefaultGameColour.blue), 0);
        QVERIFY(GameKeys{}.colour == DefaultGameColour);
    }
};

QTEST_APPLESS_MAIN(TestGameKeys)
#include "test_gamekeys.moc"
