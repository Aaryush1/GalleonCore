// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The colour of one point of an SVG texture: shapes, order, opacity, strokes, gradients and transforms. Pure, no file.
#include <galleon/keyboard/SvgImage.h>

#include "SvgSamples.h"

#include <QTest>

#include <cmath>
#include <limits>

using namespace galleon::keyboard;

namespace {

SvgImage image(const char *svg)
{
    auto parsed = SvgImage::parse(svg);
    if (!parsed)
        qFatal("a sample picture was refused");
    return *parsed;
}

bool near(double actual, double wanted, double tolerance = 1.5)
{
    return std::fabs(actual - wanted) <= tolerance;
}

} // namespace

class TestSvgImage : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aTextureThatDoesNotPassTheCheckCannotBeDrawn()
    {
        QVERIFY(!SvgImage::parse(svgsamples::Script));
        QVERIFY(!SvgImage::parse(""));
        QVERIFY(SvgImage::parse(svgsamples::RedSquareInTheMiddle));
    }

    void aShapeColoursOnlyTheInsideOfIt()
    {
        const SvgImage picture = image(svgsamples::RedSquareInTheMiddle);
        const SvgPixel inside = picture.sample(0.5, 0.5);
        QVERIFY(near(inside.red, 255) && near(inside.green, 0) && near(inside.blue, 0));
        QCOMPARE(inside.alpha, 1.0);
        QCOMPARE(picture.sample(0.1, 0.1).alpha, 0.0);
        QCOMPARE(picture.sample(0.9, 0.5).alpha, 0.0);
        QCOMPARE(picture.shapeCount(), std::size_t{1});
    }

    void aShapeIsBlackUnlessItSaysOtherwise()
    {
        const SvgPixel pixel = image(svgsamples::DefaultFillIsBlack).sample(0.5, 0.5);
        QCOMPARE(pixel.alpha, 1.0);
        QVERIFY(near(pixel.red + pixel.green + pixel.blue, 0));
        QCOMPARE(image(svgsamples::NoFill).sample(0.5, 0.5).alpha, 0.0);
    }

    void aLaterShapeIsOverAnEarlierOne()
    {
        const SvgImage picture = image(svgsamples::RedThenBlueOver);
        QVERIFY(near(picture.sample(0.5, 0.5).blue, 255));
        QVERIFY(near(picture.sample(0.5, 0.5).red, 0));
        QVERIFY(near(picture.sample(0.05, 0.05).red, 255));
    }

    void anOpacityMakesAShapeLessPresent()
    {
        const SvgPixel pixel = image(svgsamples::HalfOpaque).sample(0.5, 0.5);
        QVERIFY(near(pixel.alpha, 0.5, 0.01));
        QVERIFY(near(pixel.red, 255)); // the colour is not dimmed: its alpha is
    }

    void aStrokeIsAsWideAsItSays()
    {
        const SvgImage picture = image(svgsamples::StrokedLine);
        QCOMPARE(picture.sample(0.5, 0.5).alpha, 1.0);
        QCOMPARE(picture.sample(0.5, 0.54).alpha, 1.0); // 4 from the line, half the width is 5
        QCOMPARE(picture.sample(0.5, 0.57).alpha, 0.0);
        QVERIFY(near(picture.sample(0.5, 0.5).green, 255));
    }

    void aLinearGradientGoesFromOneStopToTheNext()
    {
        const SvgImage picture = image(svgsamples::HorizontalGradient);
        QVERIFY(near(picture.sample(0.0, 0.5).red, 255) && near(picture.sample(0.0, 0.5).blue, 0));
        QVERIFY(near(picture.sample(1.0, 0.5).red, 0) && near(picture.sample(1.0, 0.5).blue, 255));
        QVERIFY(near(picture.sample(0.5, 0.5).red, 127.5) && near(picture.sample(0.5, 0.5).blue, 127.5));
        QVERIFY(near(picture.sample(0.25, 0.9).red, 191.25)); // the same at any height
    }

    void aRadialGradientGoesFromTheCentreOut()
    {
        const SvgImage picture = image(svgsamples::RadialGradient);
        QVERIFY(near(picture.sample(0.5, 0.5).red, 255));
        QVERIFY(near(picture.sample(0.0, 0.5).red, 0));
        QVERIFY(near(picture.sample(0.75, 0.5).red, 127.5));
    }

    void aGradientCanReflect()
    {
        // from x = 0 to 50 in the picture: black to white, then back
        const SvgImage picture = image(svgsamples::ReflectedGradient);
        QVERIFY(near(picture.sample(0.25, 0.5).red, 127.5));
        QVERIFY(near(picture.sample(0.5, 0.5).red, 255));
        QVERIFY(near(picture.sample(0.75, 0.5).red, 127.5));
        QVERIFY(near(picture.sample(1.0, 0.5).red, 0));
    }

    void aTransformMovesAndScalesWhatItHolds()
    {
        const SvgImage moved = image(svgsamples::MovedSquare);
        QCOMPARE(moved.sample(0.25, 0.5).alpha, 0.0);
        QCOMPARE(moved.sample(0.75, 0.5).alpha, 1.0);
        const SvgImage scaled = image(svgsamples::ScaledSquare); // 10 x 10 scaled by 5 covers 50 x 50
        QCOMPARE(scaled.sample(0.25, 0.25).alpha, 1.0);
        QCOMPARE(scaled.sample(0.75, 0.75).alpha, 0.0);
    }

    void aPathFillsItsOutline()
    {
        const SvgImage triangle = image(svgsamples::Triangle);
        QCOMPARE(triangle.sample(0.2, 0.2).alpha, 1.0);
        QCOMPARE(triangle.sample(0.8, 0.8).alpha, 0.0);
        const SvgImage curve = image(svgsamples::Curve);
        QCOMPARE(curve.sample(0.5, 0.5).alpha, 1.0); // under the middle of the arch
        QCOMPARE(curve.sample(0.5, 0.05).alpha, 1.0); // the top of the arch is at the top of the picture
        QCOMPARE(curve.sample(0.1, 0.2).alpha, 0.0);  // beside the arch: at that place it is lower than this
    }

    void theEvenOddRuleLeavesAHole()
    {
        const SvgImage ring = image(svgsamples::RingWithAHole);
        QCOMPARE(ring.sample(0.1, 0.1).alpha, 1.0);
        QCOMPARE(ring.sample(0.5, 0.5).alpha, 0.0);
    }

    void theLastPointOfThePictureShowsWhatIsAtTheEnd()
    {
        // a LED at the very end of the keyboard is at u = 1 or v = 1
        const SvgImage picture = image(svgsamples::HorizontalGradient);
        QCOMPARE(picture.sample(1.0, 1.0).alpha, 1.0);
        QCOMPARE(picture.sample(0.0, 0.0).alpha, 1.0);
    }

    void aPointThatIsNotANumberOrIsOutsideIsHandledNotTrusted()
    {
        const SvgImage picture = image(svgsamples::DefaultFillIsBlack);
        QCOMPARE(picture.sample(std::nan(""), 0.5).alpha, 0.0);
        QCOMPARE(picture.sample(0.5, std::numeric_limits<double>::infinity()).alpha, 0.0);
        QCOMPARE(picture.sample(-5.0, 7.0).alpha, 1.0); // held at the edge of the picture
    }
};

QTEST_APPLESS_MAIN(TestSvgImage)
#include "test_svgimage.moc"
