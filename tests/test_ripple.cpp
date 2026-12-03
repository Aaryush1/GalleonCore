// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The ripple, pure engine: how much of a wave is on each LED, what the board keeps (a LED and a time, bounded, for a limited time) and how it is
// drawn over a frame with the glow's own function. Nothing here reads a key press; these tests hold the limits that keep the board from becoming a
// record of what was typed.
#include <galleon/keyboard/ReactiveGlow.h>
#include <galleon/keyboard/Ripple.h>

#include <QTest>

#include <cmath>
#include <limits>

using namespace galleon::keyboard;

namespace {

constexpr Rgb DarkBlue{0, 0, 60};
constexpr Rgb LightBlue{80, 160, 255};

// Ten LEDs in a row, 20 mm apart: LED i is at x = 20 i.
std::vector<LedPosition> row()
{
    std::vector<LedPosition> positions;
    positions.reserve(10);
    for (int i = 0; i < 10; ++i)
        positions.push_back({static_cast<std::uint16_t>(i), 20.0 * i, 0.0});
    return positions;
}

double shareOf(const std::vector<LedShare> &wave, int led)
{
    for (const LedShare &entry : wave) {
        if (entry.led == led)
            return entry.share;
    }
    return 0.0;
}

int strongest(const std::vector<LedShare> &wave)
{
    int best = -1;
    double most = 0.0;
    for (const LedShare &entry : wave) {
        if (entry.share > most) {
            most = entry.share;
            best = entry.led;
        }
    }
    return best;
}

LiveFrame frameOf(Rgb colour)
{
    LiveFrame frame{};
    frame[0] = 0x12;
    for (std::size_t led = 0; led < LiveLedCount; ++led) {
        frame.at(2 + 3 * led) = colour.red;
        frame.at(3 + 3 * led) = colour.green;
        frame.at(4 + 3 * led) = colour.blue;
    }
    return frame;
}

Rgb pixel(const LiveFrame &frame, std::size_t led)
{
    return {frame.at(2 + 3 * led), frame.at(3 + 3 * led), frame.at(4 + 3 * led)};
}

} // namespace

class TestRipple : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aSpeedGivesValidSettingsAndAFastOneWidensTheRing()
    {
        const RippleSettings defaults;
        QVERIFY(rippleSettingsForSpeed(300.0) == defaults);
        const RippleSettings slow = rippleSettingsForSpeed(100.0);
        QCOMPARE(slow.speed, 100.0);
        QCOMPARE(slow.width, defaults.width); // the width is only widened when it has to be
        const RippleSettings fast = rippleSettingsForSpeed(1000.0);
        QCOMPARE(fast.speed, 1000.0);
        QCOMPARE(fast.width, 100.0);
        for (const double speed : {50.0, 400.0, 401.0, 800.0, 1000.0})
            QVERIFY(isValidRippleSettings(rippleSettingsForSpeed(speed)));
    }

    void aSpeedBeyondItsBoundsGivesTheDefaults()
    {
        const RippleSettings defaults;
        for (const double speed : {0.0, -5.0, 49.9, 1000.1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
            QVERIFY(rippleSettingsForSpeed(speed) == defaults);
    }

    void theDefaultSettingsAreValidAndTheBoundsAreHeld()
    {
        QVERIFY(isValidRippleSettings({}));
        QVERIFY(!isValidRippleSettings({49.0, 40.0, 1.0}));
        QVERIFY(!isValidRippleSettings({1001.0, 150.0, 1.0}));
        QVERIFY(!isValidRippleSettings({300.0, 9.0, 1.0}));
        QVERIFY(!isValidRippleSettings({300.0, 151.0, 1.0}));
        QVERIFY(!isValidRippleSettings({300.0, 40.0, 0.2}));
        QVERIFY(!isValidRippleSettings({300.0, 40.0, 3.1}));
        QVERIFY(!isValidRippleSettings({std::nan(""), 40.0, 1.0}));
        QVERIFY(!isValidRippleSettings({300.0, 40.0, std::numeric_limits<double>::infinity()}));
    }

    void aRingThatWouldCrossALedBetweenTwoImagesIsNotValid()
    {
        QVERIFY(isValidRippleSettings({300.0, 30.0, 1.0}));   // 30 mm: exactly twice what it travels in one image
        QVERIFY(!isValidRippleSettings({300.0, 29.0, 1.0}));  // narrower than that
        QVERIFY(!isValidRippleSettings({1000.0, 99.0, 1.0})); // the fastest ring needs 100 mm
        QVERIFY(isValidRippleSettings({1000.0, 100.0, 1.0}));
    }

    void aWaveIsFullAtTheKeyAtThePressAndGoneAtTheEndOfItsDuration()
    {
        const RippleSettings settings;
        QCOMPARE(rippleShare(0.0, 0.0, settings), 1.0);
        QCOMPARE(rippleShare(0.0, settings.duration, settings), 0.0);
        QCOMPARE(rippleShare(0.0, 9.0, settings), 0.0);
    }

    void theRingIsAtTheDistanceSpeedTimesAgeAndFadesAcrossItsWidth()
    {
        const RippleSettings settings; // 300 mm/s, 40 mm, 1.2 s
        const double age = 0.2;        // the ring is at 60 mm
        const double left = (1.0 - age / settings.duration) * (1.0 - age / settings.duration);
        QVERIFY(std::fabs(rippleShare(60.0, age, settings) - left) < 1e-12);               // on the ring: all of what is left of the time
        QVERIFY(std::fabs(rippleShare(80.0, age, settings) - 0.5 * left) < 1e-12);         // 20 mm off the ring: half (raised cosine at half the width)
        QCOMPARE(rippleShare(60.0 + settings.width, age, settings), 0.0);                  // a whole width away: nothing
        QCOMPARE(rippleShare(0.0, age, settings), 0.0);                                    // the key itself, once the ring has gone by
    }

    void anAgeOrADistanceThatMakesNoSenseIsHandledWithoutAnError()
    {
        const RippleSettings settings;
        QCOMPARE(rippleShare(0.0, -1.0, settings), 1.0);                                   // an age before the press counts as just pressed
        QCOMPARE(rippleShare(0.0, std::nan(""), settings), 1.0);
        QCOMPARE(rippleShare(-5.0, 0.0, settings), 0.0);                                   // a distance below zero is no distance
        QCOMPARE(rippleShare(std::nan(""), 0.0, settings), 0.0);
        QCOMPARE(rippleShare(0.0, 0.0, {1.0, 1.0, 1.0}), 1.0);                             // settings that are not valid count as the defaults
    }

    void theRingSpreadsOutwardFromTheKeyAsTimePasses()
    {
        RippleBoard board;
        QVERIFY(board.touch(0, 0.0));
        const std::vector<LedPosition> positions = row();
        const RippleSettings settings;
        QCOMPARE(strongest(board.shares(positions, 0.0, settings)), 0);  // at the press: the key
        QCOMPARE(strongest(board.shares(positions, 0.2, settings)), 3);  // 60 mm
        QCOMPARE(strongest(board.shares(positions, 0.4, settings)), 6);  // 120 mm
        QCOMPARE(strongest(board.shares(positions, 0.6, settings)), 9);  // 180 mm
    }

    void theWaveFadesAsItGoesAndIsAllGoneAtTheEnd()
    {
        RippleBoard board;
        QVERIFY(board.touch(0, 0.0));
        const std::vector<LedPosition> positions = row();
        const RippleSettings settings;
        const double early = shareOf(board.shares(positions, 0.2, settings), 3);
        const double late = shareOf(board.shares(positions, 0.5, settings), 7); // the ring is at 150 mm, LED 7 is at 140 mm: close to it
        QVERIFY(early > late);
        QVERIFY(late > 0.0);
        QVERIFY(board.shares(positions, settings.duration, settings).empty());
    }

    void severalWavesOnOneLedAddUpAsLightDoesAndNeverPassOne()
    {
        RippleBoard board;
        QVERIFY(board.touch(0, 0.0)); // x = 0
        QVERIFY(board.touch(2, 0.0)); // x = 40
        const std::vector<LedPosition> positions = row();
        const RippleSettings settings;
        const std::vector<LedShare> both = board.shares(positions, 0.0, settings);
        // LED 1 (x = 20) is 20 mm from each key: each wave gives it the same share, and two lights add as 1 - (1 - a)^2, not as a + a.
        const double one = rippleShare(20.0, 0.0, settings);
        QVERIFY(std::fabs(one - 0.5) < 1e-12);
        QVERIFY(std::fabs(shareOf(both, 1) - (1.0 - (1.0 - one) * (1.0 - one))) < 1e-12);
        QVERIFY(std::fabs(shareOf(both, 1) - 0.75) < 1e-12);
        // Two keys pressed at once and a LED that is a pressed key itself: full, and nothing is above one.
        QVERIFY(std::fabs(shareOf(both, 0) - 1.0) < 1e-12);
        for (const LedShare &entry : both)
            QVERIFY(entry.share > 0.0 && entry.share <= 1.0);
    }

    void theBoardIsBoundedAndTheOldestWaveIsDroppedWhenItIsFull()
    {
        RippleBoard board;
        for (std::uint16_t led = 0; led < MaxRipples + 4; ++led)
            QVERIFY(board.touch(led, 0.01 * led));
        QCOMPARE(board.size(), MaxRipples);
        // The first four were dropped: LED 0 has no wave of its own any more, LED 11 has.
        std::vector<LedPosition> positions;
        for (std::uint16_t led = 0; led < MaxRipples + 4; ++led)
            positions.push_back({led, 1000.0 * led, 0.0}); // far apart: no wave reaches another LED
        const std::vector<LedShare> wave = board.shares(positions, 0.12, RippleSettings{});
        QCOMPARE(shareOf(wave, 0), 0.0);
        QVERIFY(shareOf(wave, 11) > 0.0);
    }

    void touchingALedAgainReplacesItsWaveAndKeepsNoSequence()
    {
        RippleBoard board;
        QVERIFY(board.touch(3, 0.0));
        QVERIFY(board.touch(3, 5.0));
        QCOMPARE(board.size(), std::size_t{1}); // one entry: no count and no history of how many times it was pressed
        const std::vector<LedPosition> positions = row();
        QCOMPARE(strongest(board.shares(positions, 5.0, RippleSettings{})), 3); // the wave is the new one
    }

    void aLedBeyondTheFrameOrATimeThatIsNotANumberIsRefused()
    {
        RippleBoard board;
        QVERIFY(!board.touch(static_cast<std::uint16_t>(LiveLedCount), 0.0));
        QVERIFY(!board.touch(0, std::nan("")));
        QVERIFY(!board.touch(0, std::numeric_limits<double>::infinity()));
        QVERIFY(board.empty());
    }

    void aKeyWhoseLedHasNoPositionStartsNothing()
    {
        RippleBoard board;
        QVERIFY(board.touch(50, 0.0)); // LED 50 is not in the positions below
        QVERIFY(board.shares(row(), 0.0, RippleSettings{}).empty());
    }

    void theWaveIsGivenByIncreasingLedWithOnlyTheLedsThatHaveSomething()
    {
        RippleBoard board;
        QVERIFY(board.touch(5, 0.0));
        std::vector<LedPosition> positions = row();
        std::ranges::reverse(positions); // given in any order
        const std::vector<LedShare> wave = board.shares(positions, 0.0, RippleSettings{});
        QVERIFY(!wave.empty());
        for (std::size_t i = 1; i < wave.size(); ++i)
            QVERIFY(wave[i - 1].led < wave[i].led);
        for (const LedShare &entry : wave)
            QVERIFY(entry.share > 0.0);
    }

    void expireDropsTheFinishedWavesAndClearForgetsEverything()
    {
        RippleBoard board;
        QVERIFY(board.touch(0, 0.0));
        QVERIFY(board.touch(1, 1.0));
        board.expire(1.3, RippleSettings{}); // duration 1.2: the first is over, the second is not
        QCOMPARE(board.size(), std::size_t{1});
        board.expire(1.0 + 1e6, {1.0, 1.0, 1.0}); // not valid settings count as the defaults: nothing outlives MaxRippleSeconds
        QVERIFY(board.empty());
        QVERIFY(board.touch(2, 0.0));
        board.clear();
        QVERIFY(board.empty());
    }

    void theWaveIsDrawnOverTheFrameWithTheGlowsOwnFunction()
    {
        RippleBoard board;
        QVERIFY(board.touch(0, 0.0));
        const std::vector<LedShare> wave = board.shares(row(), 0.0, RippleSettings{});
        const LiveFrame drawn = withGlow(frameOf(DarkBlue), wave, LightBlue, LevelFull);
        QVERIFY(pixel(drawn, 0) == LightBlue);   // the key just pressed shows the colour of the wave
        QVERIFY(pixel(drawn, 9) == DarkBlue);    // a LED the wave has not reached is untouched
        QVERIFY(!(pixel(drawn, 1) == DarkBlue)); // a neighbour is on its way
        QVERIFY(!(pixel(drawn, 1) == LightBlue));
    }
};

QTEST_APPLESS_MAIN(TestRipple)
#include "test_ripple.moc"
