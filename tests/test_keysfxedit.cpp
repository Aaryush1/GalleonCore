// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The changes the effect editor makes, one at a time: each one keeps the effect valid or is refused with a reason and changes nothing.
#include "KeysFxEdit.h"

#include "SvgSamples.h"

#include <QTest>

using namespace galleond;
using namespace galleon::keyboard;

class TestKeysFxEdit : public QObject
{
    Q_OBJECT

private:
    static KeysFx start()
    {
        KeysFx effect;
        effect.name = "Test";
        effect.duration = 10.0;
        effect.keyframes = {{0.0, {0, 0, 100}, KeysFxBlend::Fade}, {5.0, {0, 0, 200}, KeysFxBlend::Step}};
        return effect;
    }
    static void mustPass(const KeysFx &effect)
    {
        QCOMPARE(check(effect).error, KeysFxError::Ok);
    }

private Q_SLOTS:
    void aNameIsKeptOnlyIfItIsPlainAsciiWithinTheLimit()
    {
        KeysFx effect = start();
        QCOMPARE(setKeysFxName(effect, "Ocean 2"), QString());
        QCOMPARE(effect.name, std::string("Ocean 2"));
        QVERIFY(!setKeysFxName(effect, "").isEmpty());
        QVERIFY(!setKeysFxName(effect, "caf\xc3\xa9").isEmpty());
        QVERIFY(!setKeysFxName(effect, std::string(MaxKeysFxNameBytes + 1, 'a')).isEmpty());
        QCOMPARE(effect.name, std::string("Ocean 2")); // refused: unchanged
    }

    void theDurationStaysWithinTheLimitsAndNeverEndsBeforeTheLastKeyframe()
    {
        KeysFx effect = start();
        QCOMPARE(setKeysFxDuration(effect, 20.04), QString());
        QCOMPARE(effect.duration, 20.0); // a tenth of a second
        QVERIFY(!setKeysFxDuration(effect, 0.0).isEmpty());
        QVERIFY(!setKeysFxDuration(effect, MaxKeysFxSeconds + 1.0).isEmpty());
        QVERIFY(!setKeysFxDuration(effect, std::nan("")).isEmpty());
        QVERIFY(!setKeysFxDuration(effect, 4.0).isEmpty()); // the last keyframe is at 5
        QCOMPARE(setKeysFxDuration(effect, 5.0), QString()); // at the very end is allowed
        QCOMPARE(effect.duration, 5.0);
        mustPass(effect);
    }

    void aNewKeyframeComesOneSecondAfterTheLastOneAsACopyAndStopsAtTheEnd()
    {
        KeysFx effect = start();
        QCOMPARE(addKeysFxKeyframe(effect), QString());
        QCOMPARE(effect.keyframes.size(), std::size_t{3});
        QCOMPARE(effect.keyframes.back().at, 6.0);
        QCOMPARE(effect.keyframes.back().colour, (Rgb{0, 0, 200}));
        QCOMPARE(effect.keyframes.back().blend, KeysFxBlend::Step);
        mustPass(effect);
        effect.duration = 6.5;
        QCOMPARE(addKeysFxKeyframe(effect), QString());
        QCOMPARE(effect.keyframes.back().at, 6.5); // not past the end
        QVERIFY(!addKeysFxKeyframe(effect).isEmpty()); // no room left
        QCOMPARE(effect.keyframes.size(), std::size_t{4});
        mustPass(effect);
    }

    void keyframesAreLimitedInNumber()
    {
        KeysFx effect = start();
        effect.duration = MaxKeysFxSeconds;
        while (effect.keyframes.size() < MaxKeysFxKeyframes && effect.keyframes.back().at + 0.1 < effect.duration) {
            effect.keyframes.emplace_back(effect.keyframes.back().at + 0.5, Rgb{1, 2, 3}, KeysFxBlend::Step);
        }
        effect.keyframes.resize(std::min(effect.keyframes.size(), MaxKeysFxKeyframes));
        while (effect.keyframes.size() < MaxKeysFxKeyframes)
            effect.keyframes.emplace_back(effect.keyframes.back().at + 0.1, Rgb{1, 2, 3}, KeysFxBlend::Step);
        QVERIFY(!addKeysFxKeyframe(effect).isEmpty());
        QCOMPARE(effect.keyframes.size(), MaxKeysFxKeyframes);
    }

    void theFirstKeyframeStaysAtZeroAndCannotBeRemovedAndTheLastOneStandingStays()
    {
        KeysFx effect = start();
        QVERIFY(!removeKeysFxKeyframe(effect, 0).isEmpty());
        QVERIFY(!setKeysFxKeyframeTime(effect, 0, 1.0).isEmpty());
        QCOMPARE(removeKeysFxKeyframe(effect, 1), QString());
        QCOMPARE(effect.keyframes.size(), std::size_t{1});
        QVERIFY(!removeKeysFxKeyframe(effect, 0).isEmpty());
        QVERIFY(!removeKeysFxKeyframe(effect, 7).isEmpty());
        mustPass(effect);
    }

    void aKeyframeTimeStaysBetweenItsNeighboursAndBeforeTheEnd()
    {
        KeysFx effect = start();
        QCOMPARE(addKeysFxKeyframe(effect), QString()); // 0, 5, 6
        QVERIFY(!setKeysFxKeyframeTime(effect, 1, 0.0).isEmpty()); // not on the one before
        QVERIFY(!setKeysFxKeyframeTime(effect, 1, 6.0).isEmpty()); // not on the one after
        QVERIFY(!setKeysFxKeyframeTime(effect, 2, 10.5).isEmpty()); // not after the end
        QVERIFY(!setKeysFxKeyframeTime(effect, 2, std::nan("")).isEmpty());
        QCOMPARE(setKeysFxKeyframeTime(effect, 1, 5.57), QString());
        QCOMPARE(effect.keyframes[1].at, 5.6); // rounded to a tenth
        QCOMPARE(setKeysFxKeyframeTime(effect, 2, 10.0), QString()); // the last at the very end
        mustPass(effect);
    }

    void aColourIsWrittenExactlyAndABlendIsAChoice()
    {
        KeysFx effect = start();
        QCOMPARE(setKeysFxKeyframeColour(effect, 1, "#ff8000"), QString());
        QCOMPARE(effect.keyframes[1].colour, (Rgb{255, 128, 0}));
        QVERIFY(!setKeysFxKeyframeColour(effect, 1, "ff8000").isEmpty());
        QVERIFY(!setKeysFxKeyframeColour(effect, 1, "#f80").isEmpty());
        QVERIFY(!setKeysFxKeyframeColour(effect, 9, "#ff8000").isEmpty());
        QCOMPARE(effect.keyframes[1].colour, (Rgb{255, 128, 0}));
        QCOMPARE(setKeysFxKeyframeFade(effect, 1, true), QString());
        QCOMPARE(effect.keyframes[1].blend, KeysFxBlend::Fade);
        QCOMPARE(setKeysFxKeyframeFade(effect, 1, false), QString());
        QCOMPARE(effect.keyframes[1].blend, KeysFxBlend::Step);
        QVERIFY(!setKeysFxKeyframeFade(effect, 9, true).isEmpty());
    }

    void theGlowIsAddedChangedAndRemovedWithoutTouchingTheOtherInstructions()
    {
        KeysFx effect = start();
        QCOMPARE(setKeysFxRipple(effect, true, "#00ff00", 300.0, 40.0, 1.2), QString());
        QCOMPARE(setKeysFxGlow(effect, true, "#ff0000"), QString());
        QCOMPARE(effect.instructions.size(), std::size_t{2});
        QCOMPARE(effect.instructions[1].reaction, KeysFxReaction::Glow);
        QCOMPARE(setKeysFxGlow(effect, true, "#0000ff"), QString()); // changed, not added again
        QCOMPARE(effect.instructions.size(), std::size_t{2});
        QCOMPARE(effect.instructions[1].colour, (Rgb{0, 0, 255}));
        QVERIFY(!setKeysFxGlow(effect, true, "blue").isEmpty());
        QCOMPARE(setKeysFxGlow(effect, false, QString()), QString());
        QCOMPARE(effect.instructions.size(), std::size_t{1});
        QCOMPARE(effect.instructions[0].reaction, KeysFxReaction::Ripple); // the ripple stayed
        QCOMPARE(setKeysFxGlow(effect, false, QString()), QString()); // nothing to remove is not an error
        mustPass(effect);
    }

    void theRippleHasItsSettingsCheckedAndOnlyTheFirstOneIsChanged()
    {
        KeysFx effect = start();
        QVERIFY(!setKeysFxRipple(effect, true, "#00ff00", 20.0, 40.0, 1.2).isEmpty()); // too slow
        QVERIFY(!setKeysFxRipple(effect, true, "#00ff00", 800.0, 40.0, 1.2).isEmpty()); // a width under a tenth of the speed
        QVERIFY(!setKeysFxRipple(effect, true, "#00ff00", 300.0, 40.0, 9.0).isEmpty());
        QVERIFY(effect.instructions.empty()); // nothing was added by a refusal
        QCOMPARE(setKeysFxRipple(effect, true, "#00ff00", 300.0, 40.0, 1.2), QString());
        KeysFxInstruction second;
        second.reaction = KeysFxReaction::Ripple;
        second.colour = {9, 9, 9};
        effect.instructions.push_back(second); // a second ripple that came from a file
        QCOMPARE(setKeysFxRipple(effect, true, "#ff00ff", 500.0, 60.0, 1.0), QString());
        QCOMPARE(effect.instructions[0].colour, (Rgb{255, 0, 255}));
        QCOMPARE(effect.instructions[0].ripple.speed, 500.0);
        QCOMPARE(effect.instructions[1].colour, (Rgb{9, 9, 9})); // the other one is kept as it is
        QCOMPARE(setKeysFxRipple(effect, false, QString(), 0, 0, 0), QString());
        QCOMPARE(effect.instructions.size(), std::size_t{1});
        QCOMPARE(effect.instructions[0].colour, (Rgb{9, 9, 9}));
        mustPass(effect);
    }

    void instructionsAreLimitedInNumber()
    {
        KeysFx effect = start();
        KeysFxInstruction ripple;
        ripple.reaction = KeysFxReaction::Ripple;
        effect.instructions.assign(MaxKeysFxInstructions, ripple);
        QVERIFY(!setKeysFxGlow(effect, true, "#ffffff").isEmpty());
        QCOMPARE(effect.instructions.size(), MaxKeysFxInstructions);
    }

    void aProblemIsNamedForAnEffectThatDoesNotPassTheChecks()
    {
        KeysFx effect = start();
        QVERIFY(keysFxProblem(effect).isEmpty());
        effect.keyframes.clear();
        QVERIFY(!keysFxProblem(effect).isEmpty());
        effect = start();
        effect.keyframes[0].at = 1.0;
        QVERIFY(keysFxProblem(effect).contains("first"));
    }

    void everyEditThatIsAcceptedLeavesAnEffectThatPassesTheChecks()
    {
        KeysFx effect = start();
        for (int step = 0; step < 200; ++step) {
            switch (step % 7) {
            case 0: static_cast<void>(addKeysFxKeyframe(effect)); break;
            case 1: static_cast<void>(setKeysFxKeyframeTime(effect, static_cast<std::size_t>(step % 5), (step % 13) * 0.7)); break;
            case 2: static_cast<void>(removeKeysFxKeyframe(effect, static_cast<std::size_t>(step % 4))); break;
            case 3: static_cast<void>(setKeysFxDuration(effect, (step % 17) * 3.3)); break;
            case 4: static_cast<void>(setKeysFxRipple(effect, step % 2 == 0, "#123456", 100.0 + step, 30.0 + step % 50, 0.5 + (step % 5) * 0.4)); break;
            case 5: static_cast<void>(setKeysFxGlow(effect, step % 3 != 0, "#abcdef")); break;
            default: static_cast<void>(setKeysFxKeyframeFade(effect, static_cast<std::size_t>(step % 4), step % 2 == 0)); break;
            }
            mustPass(effect);
        }
    }

    void aTexturesIdComesFromTheNameOfItsFileAndIsNeverTakenTwice()
    {
        KeysFx effect = start();
        QCOMPARE(keysFxTextureIdFor("Sunset Over The Sea!.svg", effect), std::string("sunset-over-the"));  // at most 16 characters, no "-" at the end
        QCOMPARE(keysFxTextureIdFor("  --a__b--  ", effect), std::string("a-b"));
        QCOMPARE(keysFxTextureIdFor("\xc3\xa9\xc3\xa8", effect), std::string("texture")); // nothing plain is left
        QCOMPARE(keysFxTextureIdFor("", effect), std::string("texture"));
        std::string id;
        QCOMPARE(addKeysFxTexture(effect, "sky", svgsamples::Simple, &id), QString());
        QCOMPARE(id, std::string("sky"));
        QCOMPARE(addKeysFxTexture(effect, "SKY", svgsamples::Simple, &id), QString());
        QCOMPARE(id, std::string("sky-2"));
        QCOMPARE(addKeysFxTexture(effect, "a-very-long-name-sky", svgsamples::Simple, &id), QString());
        QCOMPARE(addKeysFxTexture(effect, "a-very-long-name-sky", svgsamples::Simple, &id), QString());
        QVERIFY(isValidKeysFxTextureId(id));
        mustPass(effect);
    }

    void aTextureThatIsNotOnTheListIsRefusedWithAReasonAndTheEffectIsUnchanged()
    {
        KeysFx effect = start();
        const KeysFx before = effect;
        const QString why = addKeysFxTexture(effect, "evil", R"(<svg viewBox="0 0 1 1"><script/></svg>)");
        QVERIFY(why.contains("cannot be used"));
        QVERIFY(why.contains("element that is not allowed"));
        QVERIFY(addKeysFxTexture(effect, "empty", "").contains("empty"));
        QVERIFY(effect == before);
    }

    void anEffectHasAtMostFourTexturesAndAtMost128KiBOfThem()
    {
        KeysFx effect = start();
        for (int i = 0; i < 4; ++i)
            QCOMPARE(addKeysFxTexture(effect, "t" + std::to_string(i), svgsamples::Simple), QString());
        QVERIFY(addKeysFxTexture(effect, "fifth", svgsamples::Simple).contains("at most 4"));
        QCOMPARE(effect.textures.size(), std::size_t{4});

        KeysFx big = start();
        const std::string pad(MaxKeysFxTextureBytes / 2 + 1, ' ');
        const std::string svg = "<svg viewBox=\"0 0 1 1\">" + pad + "</svg>";
        QCOMPARE(addKeysFxTexture(big, "one", svg), QString());
        QVERIFY(addKeysFxTexture(big, "two", svg).contains("128 KiB"));
        QCOMPARE(big.textures.size(), std::size_t{1});
    }

    void aTextureIsOnlyRemovedWhenNoColourShowsIt()
    {
        KeysFx effect = start();
        QCOMPARE(addKeysFxTexture(effect, "sky", svgsamples::Simple), QString());
        QCOMPARE(addKeysFxTexture(effect, "sea", svgsamples::Simple), QString());
        QCOMPARE(setKeysFxKeyframeTexture(effect, 1, "sea"), QString());
        mustPass(effect);
        const QString why = removeKeysFxTexture(effect, 1);
        QVERIFY(why.contains("colour number 2"));
        QCOMPARE(effect.textures.size(), std::size_t{2});
        QCOMPARE(removeKeysFxTexture(effect, 0), QString()); // "sky" is shown by nothing
        QCOMPARE(effect.textures.front().id, std::string("sea"));
        QVERIFY(!removeKeysFxTexture(effect, 5).isEmpty());
        QCOMPARE(setKeysFxKeyframeTexture(effect, 1, ""), QString());
        QVERIFY(effect.keyframes[1].texture.empty());
        QVERIFY(!setKeysFxKeyframeTexture(effect, 1, "gone").isEmpty());
        QVERIFY(!setKeysFxKeyframeTexture(effect, 9, "sea").isEmpty());
        mustPass(effect);
    }

    void editingNeverDropsTheTexturesOrWhatAKeyframeNames()
    {
        KeysFx effect = start();
        effect.textures = {{"sky", svgsamples::Simple}};
        effect.keyframes[1].texture = "sky";
        mustPass(effect);
        const std::vector<KeysFxTexture> textures = effect.textures;
        QCOMPARE(setKeysFxName(effect, "Renamed"), QString());
        QCOMPARE(setKeysFxDuration(effect, 8.0), QString());
        QCOMPARE(setKeysFxKeyframeColour(effect, 1, "#102030"), QString());
        QCOMPARE(setKeysFxKeyframeFade(effect, 1, true), QString());
        QCOMPARE(setKeysFxKeyframeTime(effect, 1, 6.0), QString());
        QCOMPARE(addKeysFxKeyframe(effect), QString());
        QVERIFY(effect.textures == textures);
        QCOMPARE(effect.keyframes[1].texture, std::string("sky"));
        mustPass(effect);
        // the last keyframe that names it is removed: the texture stays in the file, an unused texture is not an error
        QCOMPARE(removeKeysFxKeyframe(effect, 1), QString());
        QVERIFY(effect.textures == textures);
        mustPass(effect);
    }
};

QTEST_APPLESS_MAIN(TestKeysFxEdit)
#include "test_keysfxedit.moc"
