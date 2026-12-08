// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <ShownState.h>

#include <QtTest>

using bosun::KeyboardSource;
using bosun::shownState;

class TestShownState : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theKeyboardIsTheFirmwaresWhileTheLiveLightingIsOff()
    {
        for (const bool effect : {false, true}) {
            const auto shown = shownState({QStringLiteral("off"), effect, 3, 0});
            QCOMPARE(shown.source, KeyboardSource::CorsairMode); // a chosen effect does not play while the lighting is off
            QVERIFY(!shown.lightingOn);
            QVERIFY(!shown.keysShowDrawing);
        }
    }

    void theAppearanceDrivesTheKeysUntilAnEffectIsChosen()
    {
        QCOMPARE(shownState({QStringLiteral("holding"), false, 3, 0}).source, KeyboardSource::Appearance);
        QCOMPARE(shownState({QStringLiteral("holding"), true, 3, 0}).source, KeyboardSource::CustomEffect);
    }

    void theDrawingIsTheRealStateOnlyWhileGalleondHoldsTheKeys()
    {
        for (const QString state : {"starting", "listening", "taking", "yielded", "something-new"}) {
            const auto shown = shownState({state, false, 3, 0});
            QVERIFY2(shown.lightingOn, qPrintable(state)); // on in some phase...
            QVERIFY2(!shown.keysShowDrawing, qPrintable(state)); // ...but not showing the drawing yet or any more
            QCOMPARE(shown.source, KeyboardSource::Appearance);
        }
        QVERIFY(shownState({QStringLiteral("holding"), false, 3, 0}).keysShowDrawing);
    }

    void aStateGalleondDoesNotKnowNeverClaimsTheFirmwareDrivesTheKeys()
    {
        QVERIFY(shownState({QString(), false, 0, 0}).lightingOn); // like DaemonStatus::lightingActive: only "off" is off
        QVERIFY(shownState({QStringLiteral("OFF"), false, 0, 0}).lightingOn);
    }

    void theModuleStaysOnTheLastThemeLookedAtInsideTheList()
    {
        QCOMPARE(shownState({QStringLiteral("off"), false, 5, 2}).themeIndex, 2);
        QCOMPARE(shownState({QStringLiteral("off"), false, 3, 7}).themeIndex, 2); // the list got shorter: the last one
        QCOMPARE(shownState({QStringLiteral("off"), false, 3, -1}).themeIndex, -1);
        QCOMPARE(shownState({QStringLiteral("off"), false, 3, -5}).themeIndex, -1); // never a negative index
        QCOMPARE(shownState({QStringLiteral("off"), false, 0, 0}).themeIndex, -1); // no theme, nothing shown
    }

    void everySourceHasItsOwnNameForQml()
    {
        QCOMPARE(bosun::sourceName(KeyboardSource::CorsairMode), QStringLiteral("corsair"));
        QCOMPARE(bosun::sourceName(KeyboardSource::Appearance), QStringLiteral("appearance"));
        QCOMPARE(bosun::sourceName(KeyboardSource::CustomEffect), QStringLiteral("effect"));
    }
};

QTEST_APPLESS_MAIN(TestShownState)
#include "test_shownstate.moc"
