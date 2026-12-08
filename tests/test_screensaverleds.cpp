// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <ScreensaverLeds.h>

#include <QtTest>

#include <cmath>
#include <vector>

using galleon::keyboard::KeysFxLedColours;
using galleon::keyboard::LedPosition;
using galleon::keyboard::Rgb;

namespace {

// A frame made of the colour `left` on its left half and `right` on its right half.
std::vector<std::uint8_t> halves(int width, int height, Rgb left, Rgb right)
{
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const Rgb &c = x < width / 2 ? left : right;
            const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3U;
            rgb[at] = c.red;
            rgb[at + 1] = c.green;
            rgb[at + 2] = c.blue;
        }
    }
    return rgb;
}

// Three LEDs in a row 300 mm wide: left, middle, right (LED numbers 0, 1 and 2).
std::vector<LedPosition> placesInARow()
{
    return {{0, 0.0, 0.0}, {1, 150.0, 0.0}, {2, 300.0, 0.0}};
}

// The colour of one LED of an answer that must exist.
Rgb ledOf(const std::optional<KeysFxLedColours> &colours, std::size_t led)
{
    if (!colours.has_value()) {
        QTest::qFail("there is no answer", __FILE__, __LINE__);
        return {};
    }
    return colours.value().at(led);
}

KeysFxLedColours all(Rgb colour)
{
    KeysFxLedColours colours;
    colours.fill(colour);
    return colours;
}

} // namespace

class TestScreensaverLeds : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void eachLedTakesTheAverageColourOfItsZoneOfTheImage()
    {
        const auto rgb = halves(200, 100, {255, 0, 0}, {0, 0, 255});
        const auto colours = galleond::zoneColours({200, 100, rgb}, placesInARow());
        QVERIFY(colours);
        QCOMPARE(ledOf(colours, 0), (Rgb{255, 0, 0})); // the left of the keyboard is the left of the image
        QCOMPARE(ledOf(colours, 2), (Rgb{0, 0, 255}));
    }

    void aZoneOnTheEdgeBetweenTwoColoursMixesThem()
    {
        const auto rgb = halves(200, 100, {200, 0, 0}, {0, 0, 200});
        const auto colours = galleond::zoneColours({200, 100, rgb}, placesInARow());
        QVERIFY(colours);
        const Rgb middle = ledOf(colours, 1);
        QVERIFY2(middle.red > 40 && middle.red < 160 && middle.blue > 40 && middle.blue < 160, "the middle LED sees both halves");
    }

    void aLedWithNoPlaceStaysBlack()
    {
        const std::vector<std::uint8_t> rgb(std::size_t{200} * 100 * 3, 255);
        const auto colours = galleond::zoneColours({200, 100, rgb}, placesInARow());
        QVERIFY(colours);
        QCOMPARE(ledOf(colours, 0), (Rgb{255, 255, 255}));
        QCOMPARE(ledOf(colours, 3), (Rgb{0, 0, 0}));
        QCOMPARE(ledOf(colours, 145), (Rgb{0, 0, 0}));
    }

    void aPlaceBeyondTheFrameOfTheLiveLightingIsIgnored()
    {
        const std::vector<std::uint8_t> rgb(std::size_t{10} * 10 * 3, 255);
        const std::vector<LedPosition> places = {{0, 0.0, 0.0}, {60000, 5.0, 5.0}};
        QVERIFY(galleond::zoneColours({10, 10, rgb}, places));
    }

    void anImageThatDoesNotFitItsBytesIsRefusedNotReadPastItsEnd()
    {
        const std::vector<std::uint8_t> rgb(std::size_t{200} * 100 * 3, 9);
        QVERIFY(!galleond::zoneColours({200, 100, std::span(rgb).first(rgb.size() - 1)}, placesInARow())); // one byte short
        QVERIFY(!galleond::zoneColours({200, 101, rgb}, placesInARow()));                                    // the size says more than there is
        QVERIFY(!galleond::zoneColours({0, 100, rgb}, placesInARow()));
        QVERIFY(!galleond::zoneColours({200, -1, rgb}, placesInARow()));
        QVERIFY(!galleond::zoneColours({200, 100, {}}, placesInARow()));
        const std::vector<std::uint8_t> wide(static_cast<std::size_t>(galleond::MaxFrameSide + 1) * 3U, 1);
        QVERIFY(!galleond::zoneColours({galleond::MaxFrameSide + 1, 1, wide}, placesInARow())); // too wide, though the bytes match its size
        QVERIFY(!galleond::zoneColours({1, galleond::MaxFrameSide + 1, wide}, placesInARow())); // too high
        QVERIFY(!galleond::zoneColours({200, 100, rgb}, {}));                       // no place at all
    }

    void aKeyboardWithOneColumnOfLedsStillGetsAnAnswer()
    {
        const std::vector<std::uint8_t> rgb(std::size_t{50} * 50 * 3, 77);
        const std::vector<LedPosition> column = {{0, 10.0, 0.0}, {1, 10.0, 100.0}};
        const auto colours = galleond::zoneColours({50, 50, rgb}, column);
        QVERIFY(colours);
        QCOMPARE(ledOf(colours, 0), (Rgb{77, 77, 77}));
    }

    void theFirstColoursShownAreTheTargetAndThenTheyGlideTowardsANewOne()
    {
        galleond::LedSmoother smoother({.glideSeconds = 1.0, .variation = 0.0});
        QCOMPARE(smoother.step(all({200, 0, 0}), 0.0).at(5), (Rgb{200, 0, 0}));
        const Rgb soon = smoother.step(all({0, 0, 200}), 0.1).at(5);
        QVERIFY2(soon.red > 150 && soon.blue < 60, "a short time later it is still mostly the old colour");
        const Rgb later = smoother.step(all({0, 0, 200}), 8.0).at(5);
        QVERIFY2(later.red < 5 && later.blue > 195, "given time it reaches the new colour");
    }

    void withNoVariationTheColoursDoNotDrift()
    {
        galleond::LedSmoother smoother({.glideSeconds = 0.1, .variation = 0.0});
        const auto first = smoother.step(all({120, 60, 30}), 0.0);
        QCOMPARE(smoother.step(all({120, 60, 30}), 3.7).at(9), first.at(9));
    }

    void withVariationTheColoursDriftAroundTheTargetButNeverFarFromIt()
    {
        galleond::LedSmoother smoother({.glideSeconds = 0.1, .variation = 0.2});
        int changes = 0;
        Rgb before = smoother.step(all({100, 100, 100}), 0.0).at(7);
        for (int i = 1; i <= 200; ++i) {
            const Rgb now = smoother.step(all({100, 100, 100}), i * 0.25).at(7);
            QVERIFY2(now.red >= 79 && now.red <= 121, "within the variation around 100");
            changes += now == before ? 0 : 1;
            before = now;
        }
        QVERIFY2(changes > 20, "it does move, so a loop is never the same twice");
    }

    void theDriftIsTheSameForTheSameSeedAndDifferentForAnother()
    {
        galleond::LedSmoother a({.glideSeconds = 0.1, .variation = 0.3, .seed = 7});
        galleond::LedSmoother b({.glideSeconds = 0.1, .variation = 0.3, .seed = 7});
        galleond::LedSmoother other({.glideSeconds = 0.1, .variation = 0.3, .seed = 8});
        bool different = false;
        for (int i = 0; i < 40; ++i) {
            const double t = i * 0.5;
            const auto fromA = a.step(all({100, 100, 100}), t);
            QCOMPARE(b.step(all({100, 100, 100}), t), fromA);
            different = different || other.step(all({100, 100, 100}), t) != fromA;
        }
        QVERIFY(different);
    }

    void twoLedsDoNotDriftInStep()
    {
        galleond::LedSmoother smoother({.glideSeconds = 0.1, .variation = 0.3});
        bool apart = false;
        for (int i = 0; i < 40 && !apart; ++i) {
            const auto colours = smoother.step(all({100, 100, 100}), i * 0.5);
            apart = colours.at(10) != colours.at(11);
        }
        QVERIFY(apart);
    }

    void aDarkLedStaysDarkWhateverTheVariation()
    {
        galleond::LedSmoother smoother({.variation = 0.5});
        for (int i = 0; i < 20; ++i)
            QCOMPARE(smoother.step(all({0, 0, 0}), i * 0.7).at(3), (Rgb{0, 0, 0}));
    }

    void aTimeThatIsNotANumberOrGoesBackChangesNothing()
    {
        galleond::LedSmoother smoother({.variation = 0.0});
        const auto shown = smoother.step(all({10, 20, 30}), 5.0);
        QCOMPARE(smoother.step(all({200, 200, 200}), std::nan("")), shown);
        QCOMPARE(smoother.step(all({200, 200, 200}), 4.0), shown);
        QVERIFY(smoother.step(all({200, 200, 200}), 60.0).at(0).red > 150); // and it goes on afterwards
    }

    void settingsOutsideTheirRangeAreBroughtBackInside()
    {
        const galleond::LedSmoother smoother({.glideSeconds = -3, .variation = 9.0, .driftPeriodSeconds = std::nan("")});
        QVERIFY(smoother.settings().glideSeconds > 0.0);
        QVERIFY(smoother.settings().variation <= 0.5);
        QVERIFY(std::isfinite(smoother.settings().driftPeriodSeconds));
    }

    void resetShowsTheNextTargetAtOnce()
    {
        galleond::LedSmoother smoother({.glideSeconds = 5.0, .variation = 0.0});
        static_cast<void>(smoother.step(all({255, 0, 0}), 0.0));
        smoother.reset();
        QCOMPARE(smoother.step(all({0, 255, 0}), 0.1).at(0), (Rgb{0, 255, 0}));
    }

    void atMostTheAskedNumberOfImagesAreLetThroughEachSecond()
    {
        galleond::RateGate gate(8.0);
        int through = 0;
        for (int i = 0; i < 1000; ++i) // a 60 images a second video, for a few seconds
            through += gate.due(i / 60.0) ? 1 : 0;
        QVERIFY2(through >= 8 * 16 - 8 && through <= 8 * 17, qPrintable(QString::number(through))); // about 133 in 16.7 s
    }

    void theFirstImageAlwaysGoesThroughAndAClockThatGoesBackStartsAgain()
    {
        galleond::RateGate gate(8.0);
        QVERIFY(gate.due(100.0));
        QVERIFY(!gate.due(100.01));
        QVERIFY(gate.due(50.0)); // the clock was set back
        QVERIFY(!gate.due(50.01));
        QVERIFY(!gate.due(std::nan("")));
        gate.reset();
        QVERIFY(gate.due(50.02));
    }

    void aRateOutsideItsRangeNeverLetsEverythingThrough()
    {
        galleond::RateGate gate(1.0e9);
        int through = 0;
        for (int i = 0; i < 1000; ++i)
            through += gate.due(i * 0.001) ? 1 : 0; // a thousand images in one second
        QVERIFY2(through <= 40, qPrintable(QString::number(through)));
    }
};

QTEST_APPLESS_MAIN(TestScreensaverLeds)
#include "test_screensaverleds.moc"
