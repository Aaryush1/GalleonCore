// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The model of a keys effect: its limits, its checks, and the colour of its base through time. Pure, no file.
#include <galleon/keyboard/KeysFx.h>

#include "SvgSamples.h"

#include <QTest>

#include <limits>

using namespace galleon::keyboard;

namespace {

KeysFx twoColours()
{
    KeysFx effect;
    effect.name = "Two colours";
    effect.duration = 10.0;
    effect.loop = true;
    effect.keyframes = {{0.0, Rgb{0, 0, 100}, KeysFxBlend::Step}, {4.0, Rgb{200, 0, 0}, KeysFxBlend::Step}};
    return effect;
}

} // namespace

class TestKeysFx : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void anEffectWithinTheLimitsIsValid()
    {
        QCOMPARE(check(twoColours()).error, KeysFxError::Ok);
        KeysFx full = twoColours();
        full.keyframes.clear();
        for (std::size_t i = 0; i < MaxKeysFxKeyframes; ++i)
            full.keyframes.emplace_back(static_cast<double>(i) * 0.5, Rgb{1, 2, 3}, KeysFxBlend::Step);
        full.duration = MaxKeysFxSeconds;
        for (std::size_t i = 0; i < MaxKeysFxInstructions; ++i)
            full.instructions.push_back({KeysFxReaction::Glow, Rgb{9, 9, 9}, {}});
        QCOMPARE(check(full).error, KeysFxError::Ok);
    }

    void oneKeyframeTooManyRefusesTheWholeEffect()
    {
        KeysFx effect = twoColours();
        effect.keyframes.clear();
        for (std::size_t i = 0; i <= MaxKeysFxKeyframes; ++i)
            effect.keyframes.emplace_back(static_cast<double>(i) * 0.5, Rgb{}, KeysFxBlend::Step);
        QCOMPARE(check(effect).error, KeysFxError::TooManyKeyframes);
    }

    void oneInstructionTooManyRefusesTheWholeEffect()
    {
        KeysFx effect = twoColours();
        effect.instructions.assign(MaxKeysFxInstructions + 1, KeysFxInstruction{KeysFxReaction::Glow, Rgb{}, {}});
        QCOMPARE(check(effect).error, KeysFxError::TooManyInstructions);
    }

    void aDurationOutsideTheBoundsOrNotANumberIsRefused()
    {
        for (const double bad : {0.0, -1.0, MaxKeysFxSeconds + 0.001, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
            KeysFx effect = twoColours();
            effect.duration = bad;
            QCOMPARE(check(effect).error, KeysFxError::BadDuration);
        }
    }

    void keyframesMustStartAtZeroAndFollowEachOtherInTimeInsideTheDuration()
    {
        KeysFx effect = twoColours();
        effect.keyframes.front().at = 0.5;
        QCOMPARE(check(effect).error, KeysFxError::FirstKeyframeNotAtZero);
        effect = twoColours();
        effect.keyframes.emplace_back(4.0, Rgb{}, KeysFxBlend::Step); // the same instant twice
        QCOMPARE(check(effect).error, KeysFxError::KeyframesNotInOrder);
        QCOMPARE(check(effect).index, std::size_t{2});
        effect = twoColours();
        effect.keyframes.emplace_back(3.0, Rgb{}, KeysFxBlend::Step); // back in time
        QCOMPARE(check(effect).error, KeysFxError::KeyframesNotInOrder);
        effect = twoColours();
        effect.keyframes.emplace_back(std::numeric_limits<double>::quiet_NaN(), Rgb{}, KeysFxBlend::Step);
        QCOMPARE(check(effect).error, KeysFxError::KeyframesNotInOrder);
        effect = twoColours();
        effect.keyframes.emplace_back(10.5, Rgb{}, KeysFxBlend::Step); // after the end
        QCOMPARE(check(effect).error, KeysFxError::KeyframeAfterTheEnd);
        effect = twoColours();
        effect.keyframes.clear();
        QCOMPARE(check(effect).error, KeysFxError::NoKeyframes);
    }

    void aNameIsShortPlainAsciiAndNeverAPathOrAnAuthor()
    {
        QVERIFY(isValidKeysFxName("Ocean ripple"));
        QVERIFY(isValidKeysFxName(std::string(MaxKeysFxNameBytes, 'a')));
        QVERIFY(!isValidKeysFxName(""));
        QVERIFY(!isValidKeysFxName(std::string(MaxKeysFxNameBytes + 1, 'a')));
        QVERIFY(!isValidKeysFxName("line\nbreak"));
        QVERIFY(!isValidKeysFxName("caf\xC3\xA9")); // not ASCII
        QVERIFY(!isValidKeysFxName(std::string("nul\0byte", 8)));
    }

    void theSettingsOfARippleAreCheckedLikeEverywhereElse()
    {
        KeysFx effect = twoColours();
        const KeysFxInstruction ripple{KeysFxReaction::Ripple, Rgb{1, 1, 1}, RippleSettings{300.0, 40.0, 1.2}};
        effect.instructions = {ripple};
        QCOMPARE(check(effect).error, KeysFxError::Ok);
        effect.instructions[0].ripple.speed = 5000.0;
        QCOMPARE(check(effect).error, KeysFxError::BadRipple);
        effect.instructions[0].ripple = RippleSettings{1000.0, 10.0, 1.2}; // a ring thinner than a tenth of the speed would jump over a LED
        QCOMPARE(check(effect).error, KeysFxError::BadRipple);
        // the settings of a glow are not looked at: a glow has none
        effect.instructions[0].reaction = KeysFxReaction::Glow;
        QCOMPARE(check(effect).error, KeysFxError::Ok);
    }

    void aStepHoldsTheColourUntilTheNextKeyframe()
    {
        const KeysFx effect = twoColours();
        QCOMPARE(keysFxColourAt(effect, 0.0), (Rgb{0, 0, 100}));
        QCOMPARE(keysFxColourAt(effect, 3.99), (Rgb{0, 0, 100}));
        QCOMPARE(keysFxColourAt(effect, 4.0), (Rgb{200, 0, 0}));
        QCOMPARE(keysFxColourAt(effect, 9.99), (Rgb{200, 0, 0}));
    }

    void aFadeGoesInAStraightLineToTheNextKeyframe()
    {
        KeysFx effect = twoColours();
        effect.keyframes[0].blend = KeysFxBlend::Fade;
        QCOMPARE(keysFxColourAt(effect, 0.0), (Rgb{0, 0, 100}));
        QCOMPARE(keysFxColourAt(effect, 2.0), (Rgb{100, 0, 50})); // halfway
        QCOMPARE(keysFxColourAt(effect, 4.0), (Rgb{200, 0, 0}));
    }

    void aLoopingEffectStartsAgainAndTheLastFadeGoesBackToTheFirstKeyframe()
    {
        KeysFx effect = twoColours();
        effect.keyframes[1].blend = KeysFxBlend::Fade; // from 4 s to the end at 10 s: back to blue
        QCOMPARE(keysFxColourAt(effect, 4.0), (Rgb{200, 0, 0}));
        QCOMPARE(keysFxColourAt(effect, 7.0), (Rgb{100, 0, 50})); // halfway back
        QCOMPARE(keysFxColourAt(effect, 10.0), (Rgb{0, 0, 100}));  // one turn later: the start
        QCOMPARE(keysFxColourAt(effect, 14.0), (Rgb{200, 0, 0}));
    }

    void anEffectThatDoesNotLoopHoldsItsLastColourForEver()
    {
        KeysFx effect = twoColours();
        effect.loop = false;
        effect.keyframes[1].blend = KeysFxBlend::Fade; // nothing to fade to
        QCOMPARE(keysFxColourAt(effect, 7.0), (Rgb{200, 0, 0}));
        QCOMPARE(keysFxColourAt(effect, 5000.0), (Rgb{200, 0, 0}));
    }

    void aTimeThatIsNegativeOrNotANumberCountsAsTheStart()
    {
        const KeysFx effect = twoColours();
        QCOMPARE(keysFxColourAt(effect, -3.0), (Rgb{0, 0, 100}));
        QCOMPARE(keysFxColourAt(effect, std::numeric_limits<double>::quiet_NaN()), (Rgb{0, 0, 100}));
        QCOMPARE(keysFxColourAt(effect, std::numeric_limits<double>::infinity()), (Rgb{0, 0, 100}));
    }

    void anEffectThatIsNotValidIsBlackAndNeverReadsOutOfItsLists()
    {
        KeysFx effect = twoColours();
        effect.keyframes.clear();
        QCOMPARE(keysFxColourAt(effect, 1.0), (Rgb{}));
        effect = twoColours();
        effect.duration = -1.0;
        QCOMPARE(keysFxColourAt(effect, 1.0), (Rgb{}));
    }

    void aLastKeyframeAtTheVeryEndHasNothingLeftToFadeThrough()
    {
        KeysFx effect = twoColours();
        effect.keyframes[1].at = 10.0; // the end
        effect.keyframes[1].blend = KeysFxBlend::Fade;
        QCOMPARE(keysFxColourAt(effect, 9.5), (Rgb{0, 0, 100}));
        QCOMPARE(keysFxColourAt(effect, 10.0), (Rgb{0, 0, 100})); // wraps to the start
    }

    void theEffectReplacesTheBaseOnlyAndKeepsTheRetouchesAndTheLevel()
    {
        Appearance shown;
        shown.base = BaseType::Rainbow;
        shown.rainbowSpeed = 400;
        shown.level = 700;
        shown.retouches.push_back({59, Rgb{1, 2, 3}});
        const Appearance played = withKeysFxColour(shown, Rgb{10, 20, 30});
        QCOMPARE(played.base, BaseType::Uniform);
        QCOMPARE(played.colour, (Rgb{10, 20, 30}));
        QCOMPARE(played.rainbowSpeed, 0);
        QCOMPARE(played.level, 700);
        QCOMPARE(played.retouches, shown.retouches);
        QVERIFY(isValid(played));
    }

    void anEffectWithoutInstructionsAsksForNoLayerSoThePersonsOwnStyleStays()
    {
        QVERIFY(keysFxLayers(twoColours()).empty());
    }

    void aGlowAndARippleAreTwoLayersInTheOrderOfTheFile()
    {
        KeysFx effect = twoColours();
        KeysFxInstruction glow;
        glow.reaction = KeysFxReaction::Glow;
        glow.colour = Rgb{5, 6, 7};
        KeysFxInstruction ripple;
        ripple.reaction = KeysFxReaction::Ripple;
        ripple.colour = Rgb{8, 9, 10};
        ripple.ripple.speed = 250.0;
        effect.instructions = {glow, ripple};
        const auto layers = keysFxLayers(effect);
        QCOMPARE(layers.size(), std::size_t{2});
        if (layers.size() != 2)
            return;
        QCOMPARE(layers[0].colour, (Rgb{5, 6, 7}));
        QVERIFY(!layers[0].ripple.has_value());
        QCOMPARE(layers[1].colour, (Rgb{8, 9, 10}));
        const auto &ring = layers[1].ripple;
        if (!ring) {
            QFAIL("the second layer is not a ripple");
            return;
        }
        QCOMPARE(ring->speed, 250.0);
        effect.instructions = {ripple, glow};
        const auto reversed = keysFxLayers(effect);
        QVERIFY(reversed.size() == 2 && reversed[0].ripple.has_value() && !reversed[1].ripple.has_value());
    }

    void onlyTheFirstGlowAndTheFirstRippleAreKept()
    {
        KeysFx effect = twoColours();
        KeysFxInstruction glow;
        glow.reaction = KeysFxReaction::Glow;
        glow.colour = Rgb{1, 1, 1};
        KeysFxInstruction other = glow;
        other.colour = Rgb{2, 2, 2};
        effect.instructions = {glow, other, glow, other};
        const auto layers = keysFxLayers(effect);
        QCOMPARE(layers.size(), std::size_t{1});
        QCOMPARE(layers.front().colour, (Rgb{1, 1, 1}));
    }

    void texturesAreCheckedAsAWholeAndNoneIsValid()
    {
        const std::string svg = svgsamples::Simple;
        KeysFx effect = twoColours();
        QCOMPARE(check(effect).error, KeysFxError::Ok); // no texture: version 1 effects stay valid
        effect.textures = {{"sky", svg}, {"sea", svg}};
        effect.keyframes[0].texture = "sky";
        QCOMPARE(check(effect).error, KeysFxError::Ok);

        KeysFx bad = effect;
        bad.textures = {{"a", svg}, {"b", svg}, {"c", svg}, {"d", svg}, {"e", svg}};
        QCOMPARE(check(bad).error, KeysFxError::TooManyTextures);

        bad = effect;
        bad.keyframes[0].texture = "none-such";
        const KeysFxCheck unknown = check(bad);
        QCOMPARE(unknown.error, KeysFxError::UnknownTexture);
        QCOMPARE(unknown.index, std::size_t{0});

        for (const char *id : {"", "Sky", "a b", "a_b", "this-id-is-too-long"}) {
            bad = effect;
            bad.keyframes[0].texture.clear();
            bad.textures = {{id, svg}};
            QVERIFY2(check(bad).error == KeysFxError::BadTextureId, id);
        }
        bad = effect;
        bad.textures = {{"same", svg}, {"same", svg}};
        bad.keyframes[0].texture.clear();
        const KeysFxCheck twice = check(bad);
        QCOMPARE(twice.error, KeysFxError::BadTextureId);
        QCOMPARE(twice.index, std::size_t{1});

        bad = effect;
        bad.textures = {{"sky", svg}, {"evil", "<svg viewBox=\"0 0 1 1\"><script/></svg>"}};
        const KeysFxCheck active = check(bad);
        QCOMPARE(active.error, KeysFxError::BadTexture);
        QCOMPARE(active.index, std::size_t{1});
    }

    void theTexturesTogetherAreLimitedNotJustEachOne()
    {
        const std::string pad(MaxKeysFxTextureBytes / 3, ' ');
        const std::string svg = "<svg viewBox=\"0 0 1 1\">" + pad + "</svg>";
        KeysFx effect = twoColours();
        effect.textures = {{"a", svg}, {"b", svg}, {"c", svg}};
        QCOMPARE(check(effect).error, KeysFxError::TexturesTooBig);
        effect.textures.pop_back();
        QCOMPARE(check(effect).error, KeysFxError::Ok);
    }

    static std::vector<LedPosition> twoKeys() { return {{10, 0.0, 0.0}, {11, 400.0, 0.0}}; }

    static KeysFx halves(KeysFxBlend blend)
    {
        KeysFx effect;
        effect.name = "Halves";
        effect.duration = 10.0;
        effect.loop = true;
        effect.textures = {{"halves", svgsamples::LeftRedRightBlue}, {"red", svgsamples::RedSquareInTheMiddle}};
        effect.keyframes.emplace_back(0.0, Rgb{0, 0, 0}, blend, "halves");
        effect.keyframes.emplace_back(5.0, Rgb{0, 90, 0}, KeysFxBlend::Step);
        return effect;
    }

    void anEffectWithNoTextureHasNoLooksAndKeepsItsOneColour()
    {
        QVERIFY(!keysFxLooks(twoColours(), twoKeys()));
        KeysFx unused = twoColours();
        unused.textures = {{"halves", svgsamples::LeftRedRightBlue}}; // a texture that no keyframe names is not drawn
        QVERIFY(!keysFxLooks(unused, twoKeys()));
        QVERIFY(!keysFxLooks(halves(KeysFxBlend::Step), {})); // no position: nothing to draw on
        KeysFx bad = halves(KeysFxBlend::Step);
        bad.keyframes[0].texture = "none-such";
        QVERIFY(!keysFxLooks(bad, twoKeys()));
    }

    void aLookIsTheKeyframeColourWithItsTextureOverIt()
    {
        const auto looks = keysFxLooks(halves(KeysFxBlend::Step), twoKeys()).value_or(std::vector<KeysFxLedColours>{});
        QVERIFY(!looks.empty());
        QCOMPARE(looks.size(), std::size_t{2});
        QCOMPARE(looks.at(0).at(10), (Rgb{255, 0, 0}));  // the left key is in the red half...
        QCOMPARE(looks.at(0).at(11), (Rgb{0, 0, 255}));  // ...the right key in the blue one
        QCOMPARE(looks.at(1).at(10), (Rgb{0, 90, 0}));   // no texture: the colour of the keyframe, on every LED
        QCOMPARE(looks.at(1).at(11), (Rgb{0, 90, 0}));
        QCOMPARE(looks.at(0).at(12), (Rgb{0, 0, 0}));    // a LED without a position keeps the colour of the keyframe
    }

    void whereATextureDrawsNothingTheKeyframeColourShows()
    {
        KeysFx effect = halves(KeysFxBlend::Step);
        effect.keyframes[0].texture = "red"; // a red square in the middle of the picture only
        effect.keyframes[0].colour = Rgb{7, 8, 9};
        const std::vector<LedPosition> three{{10, 0.0, 0.0}, {11, 200.0, 0.0}, {12, 400.0, 0.0}};
        const auto looks = keysFxLooks(effect, three).value_or(std::vector<KeysFxLedColours>{});
        QVERIFY(!looks.empty());
        QCOMPARE(looks.at(0).at(10), (Rgb{7, 8, 9}));
        QCOMPARE(looks.at(0).at(11), (Rgb{255, 0, 0}));
        QCOMPARE(looks.at(0).at(12), (Rgb{7, 8, 9}));
    }

    void aFadeMixesTwoLooksKeyByKeyAndAStepHoldsOne()
    {
        const KeysFx fading = halves(KeysFxBlend::Fade);
        const auto looks = keysFxLooks(fading, twoKeys()).value_or(std::vector<KeysFxLedColours>{});
        QVERIFY(!looks.empty());
        const KeysFxLedColours half = keysFxLedColoursAt(fading, looks, 2.5); // half way from the first look to the second
        QCOMPARE(half.at(10), (Rgb{128, 45, 0}));
        QCOMPARE(half.at(11), (Rgb{0, 45, 128}));
        QCOMPARE(keysFxLedColoursAt(fading, looks, 0.0).at(10), (Rgb{255, 0, 0}));
        const KeysFx stepping = halves(KeysFxBlend::Step);
        const auto held = keysFxLooks(stepping, twoKeys()).value_or(std::vector<KeysFxLedColours>{});
        QVERIFY(!held.empty());
        QCOMPARE(keysFxLedColoursAt(stepping, held, 2.5).at(10), (Rgb{255, 0, 0}));
        QCOMPARE(keysFxLedColoursAt(stepping, held, 5.0).at(10), (Rgb{0, 90, 0}));
    }

    void aFadeBetweenPicturesGoesStraightThroughTheWholeSliceWithoutStopOrJump()
    {
        // four pictures, 1.5 s each, looping: 0 -> 1 -> 2 -> 3 -> 0
        KeysFx effect;
        effect.name = "Four";
        effect.duration = 6.0;
        effect.loop = true;
        effect.textures = {{"a", svgsamples::LeftRedRightBlue}, {"b", svgsamples::RedSquareInTheMiddle}};
        for (std::size_t i = 0; i < 4; ++i)
            effect.keyframes.emplace_back(1.5 * static_cast<double>(i), Rgb{0, 0, 0}, KeysFxBlend::Fade, i % 2 == 0 ? "a" : "b");
        for (std::size_t slice = 0; slice < 4; ++slice) {
            for (const double share : {0.0, 0.25, 0.5, 0.75}) {
                const KeysFxSegment segment = keysFxSegmentAt(effect, 1.5 * (static_cast<double>(slice) + share));
                QCOMPARE(segment.from, slice);
                QCOMPARE(segment.to, (slice + 1) % 4); // the last one fades into the first
                QVERIFY(qAbs(segment.share - share) < 1e-9);
            }
        }
        // just before a keyframe the share is almost 1; at it, the next slice starts at 0: continuous, no jump
        QVERIFY(keysFxSegmentAt(effect, 1.4999).share > 0.999);
        QCOMPARE(keysFxSegmentAt(effect, 1.5).share, 0.0);
    }

    void theLooksAndTheOneColourChangeAtTheSameMoments()
    {
        // an effect with a texture whose keyframes have no picture over them plays the same as the plain colour
        KeysFx effect = halves(KeysFxBlend::Fade);
        effect.keyframes[0].texture = "red";
        effect.keyframes[0].colour = Rgb{0, 0, 40};
        const auto looks = keysFxLooks(effect, std::vector<LedPosition>{{10, 0.0, 0.0}, {11, 400.0, 0.0}}).value_or(std::vector<KeysFxLedColours>{});
        QVERIFY(!looks.empty());
        for (const double seconds : {0.0, 1.0, 2.5, 5.0, 7.5, 9.9, 12.0}) {
            const KeysFxLedColours colours = keysFxLedColoursAt(effect, looks, seconds);
            QCOMPARE(colours.at(10), keysFxColourAt(effect, seconds)); // the two ends are outside the little red square
        }
    }

    void looksThatAreNotOnePerKeyframeGiveBlack()
    {
        const KeysFx effect = halves(KeysFxBlend::Step);
        const std::vector<KeysFxLedColours> wrong(1);
        QCOMPARE(keysFxLedColoursAt(effect, wrong, 1.0).at(10), (Rgb{}));
        QCOMPARE(keysFxLedColoursAt(effect, {}, 1.0).at(10), (Rgb{}));
    }

    void anEffectAsAppearanceKeepsTheRetouchesAndTheLevel()
    {
        Appearance shown;
        shown.level = 500;
        shown.retouches = {{3, Rgb{1, 2, 3}}};
        KeysFxLedColours colours;
        colours.fill(Rgb{9, 9, 9});
        const Appearance result = withKeysFxLedColours(shown, colours);
        QCOMPARE(result.base, BaseType::Texture);
        QCOMPARE(result.level, 500);
        QCOMPARE(result.retouches.size(), std::size_t{1});
        QCOMPARE(result.perLed.at(5), (Rgb{9, 9, 9}));
    }

    void aTextureNeverChangesTheColourOfTheBase()
    {
        // Textures are not played yet: the colour of the base is the one of the keyframes, with or without them.
        const KeysFx plain = twoColours();
        KeysFx textured = plain;
        textured.textures = {{"sky", svgsamples::Simple}};
        textured.keyframes[0].texture = "sky";
        for (const double seconds : {0.0, 1.0, 4.0, 7.5, 12.0})
            QCOMPARE(keysFxColourAt(textured, seconds), keysFxColourAt(plain, seconds));
    }
};

QTEST_APPLESS_MAIN(TestKeysFx)
#include "test_keysfx.moc"
