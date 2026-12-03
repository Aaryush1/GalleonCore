// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// What the game mode asks the lighting for, alone: which keys are lit when, and when nothing is sent. No keyboard, no screen.
#include "GameKeysLighting.h"

#include <QTest>

#include <string>
#include <vector>

namespace {

using galleon::keyboard::GameKeys;
using galleon::keyboard::Rgb;

struct Calls
{
    std::vector<std::string> lit; // "key:r,g,b" in the order asked for
    int cleared = 0;
    QString refusal;              // what the lighting answers to every key
};

galleond::GameKeysLighting make(Calls &calls)
{
    return {
        [&calls](const QString &key, int red, int green, int blue) {
            calls.lit.push_back(key.toStdString() + ":" + std::to_string(red) + "," + std::to_string(green) + "," + std::to_string(blue));
            return calls.refusal;
        },
        [&calls] { ++calls.cleared; }};
}

GameKeys wasd()
{
    return GameKeys{{"W", "A", "S", "D"}, Rgb{255, 120, 0}};
}

} // namespace

class TestGameKeysLighting : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theKeysOfAGameAreLitOneByOneInTheColourOfTheGame()
    {
        Calls calls;
        auto game = make(calls);
        game.show(wasd());
        QCOMPARE(calls.lit, (std::vector<std::string>{"W:255,120,0", "A:255,120,0", "S:255,120,0", "D:255,120,0"}));
        QCOMPARE(calls.cleared, 1); // what was lit before is taken away first
    }

    void theSameKeysAskedAgainSendNothing()
    {
        Calls calls;
        auto game = make(calls);
        game.show(wasd());
        game.show(wasd());
        QCOMPARE(calls.lit.size(), std::size_t{4});
        QCOMPARE(calls.cleared, 1);
    }

    void whenTheGameEndsEverythingItLitIsTakenAwayAndNothingIsLit()
    {
        Calls calls;
        auto game = make(calls);
        game.show(wasd());
        game.show(std::nullopt);
        QCOMPARE(calls.cleared, 2);
        QCOMPARE(calls.lit.size(), std::size_t{4});
    }

    void noGameAtAllSendsNothing()
    {
        Calls calls;
        auto game = make(calls);
        game.show(std::nullopt);
        QCOMPARE(calls.cleared, 0);
        QVERIFY(calls.lit.empty());
    }

    void changedKeysReplaceTheOldOnesInsteadOfAddingToThem()
    {
        Calls calls;
        auto game = make(calls);
        game.show(wasd());
        calls.lit.clear();
        game.show(GameKeys{{"Space"}, Rgb{0, 255, 0}});
        QCOMPARE(calls.cleared, 2);
        QCOMPARE(calls.lit, (std::vector<std::string>{"Space:0,255,0"}));
    }

    void aSettingThatIsNotValidLightsNothing()
    {
        Calls calls;
        auto game = make(calls);
        game.show(GameKeys{{"W", "W"}, Rgb{255, 120, 0}}); // a key twice: a file edited by hand
        game.show(GameKeys{{"NoSuchKey"}, Rgb{255, 120, 0}});
        game.show(GameKeys{{}, Rgb{255, 120, 0}});
        QVERIFY(calls.lit.empty());
    }

    void keysTheLightingRefusedAreShownAgainWhenTheLightingComesBack()
    {
        Calls calls;
        calls.refusal = QStringLiteral("The lighting is off.");
        auto game = make(calls);
        game.show(wasd()); // refused: the lighting was off when the game started
        calls.refusal.clear();
        calls.lit.clear();
        game.showAgain(); // the lighting was switched on
        QCOMPARE(calls.lit.size(), std::size_t{4});
    }

    void showingAgainWithoutAGameDoesNothing()
    {
        Calls calls;
        auto game = make(calls);
        game.showAgain();
        game.show(wasd());
        game.show(std::nullopt);
        calls.lit.clear();
        const int cleared = calls.cleared;
        game.showAgain();
        QVERIFY(calls.lit.empty());
        QCOMPARE(calls.cleared, cleared);
    }
};

QTEST_GUILESS_MAIN(TestGameKeysLighting)
#include "test_gamekeyslighting.moc"
