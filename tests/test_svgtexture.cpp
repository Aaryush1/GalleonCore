// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The strict check of an SVG texture: what is on the list is accepted, and every kind of active or external content is refused, each for its own reason.
#include <galleon/keyboard/SvgTexture.h>

#include "SvgSamples.h"

#include <QTest>

#include <string>

using namespace galleon::keyboard;

namespace {

std::string wrap(const std::string &inside)
{
    return svgsamples::wrapped(inside);
}

SvgTextureError errorOf(const std::string &svg)
{
    return checkSvgTexture(svg).error;
}

} // namespace

class TestSvgTexture : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aTextureOnTheListIsAccepted()
    {
        const std::string svg = wrap(
            "<defs><linearGradient id=\"sky\" x1=\"0\" y1=\"0\" x2=\"100%\" y2=\"0\" gradientUnits=\"userSpaceOnUse\">"
            "<stop offset=\"0\" stop-color=\"#102\"/><stop offset=\"50%\" stop-color=\"#ff8800\" stop-opacity=\"0.5\"/></linearGradient>"
            "<radialGradient id=\"sun\" cx=\"50%\" cy=\"50%\" r=\"50%\"><stop offset=\"1\" stop-color=\"#fff\"/></radialGradient></defs>"
            "<g transform=\"translate(2 3) rotate(10, 5, 5) scale(1.5)\" opacity=\"0.9\">"
            "<rect x=\"0\" y=\"0\" width=\"100\" height=\"40\" fill=\"url(#sky)\"/>"
            "<circle cx=\"50\" cy=\"20\" r=\"10\" fill=\"url(#sun)\" stroke=\"none\"/>"
            "<ellipse cx=\"5\" cy=\"5\" rx=\"3\" ry=\"2\" fill=\"#abc\"/>"
            "<line x1=\"0\" y1=\"0\" x2=\"10\" y2=\"10\" stroke=\"#000\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
            "<polyline points=\"0,0 10,10 20,0\" fill=\"none\" stroke=\"#fff\"/>"
            "<polygon points=\"0 0 10 0 10 10\" fill=\"#123456\" fill-rule=\"evenodd\"/>"
            "<path d=\"M0 0 L10 0 H20 V10 C1 2 3 4 5 6 S1 2 3 4 Q1 2 3 4 T5 6 Z m1,1 2,2\" fill=\"#0f0\"/>"
            "</g>");
        QCOMPARE(errorOf(svg), SvgTextureError::Ok);
        QVERIFY(checkSvgTexture(svg).ok());
    }

    void anEmptyOrOversizedTextureIsRefused()
    {
        QCOMPARE(errorOf(""), SvgTextureError::Empty);
        QCOMPARE(errorOf(wrap(std::string(MaxSvgTextureBytes, ' '))), SvgTextureError::TooBig);
    }

    void scriptsAndEventsAreRefused()
    {
        QCOMPARE(errorOf(wrap("<script>alert(1)</script>")), SvgTextureError::ElementNotAllowed);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" onload=\"alert(1)\"/>")), SvgTextureError::EventAttribute);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 1\" onload=\"x()\"/>"), SvgTextureError::EventAttribute);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" onclick=\"x()\"/>")), SvgTextureError::EventAttribute);
    }

    void activeAndForeignElementsAreRefused()
    {
        const auto names = {"foreignObject", "image", "use", "style", "text", "animate", "set", "animateTransform", "a", "iframe", "filter", "mask", "pattern", "symbol", "switch", "title", "metadata"};
        for (const char *name : names) {
            const std::string svg = wrap(std::string("<") + name + "/>");
            QVERIFY2(errorOf(svg) == SvgTextureError::ElementNotAllowed, name);
        }
    }

    void externalReferencesAreRefused()
    {
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" href=\"http://example.org/x\"/>")), SvgTextureError::ExternalReference);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" xlink:href=\"x\"/>")), SvgTextureError::Namespace);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" fill=\"url(http://example.org/x#a)\"/>")), SvgTextureError::ExternalReference);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" fill=\"url(data:image/png;base64,AA)\"/>")), SvgTextureError::ExternalReference);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" fill=\"url(#a) red\"/>")), SvgTextureError::ExternalReference);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" style=\"@import url(x)\"/>")), SvgTextureError::AttributeNotAllowed);
    }

    void declarationsCommentsAndEntitiesAreRefused()
    {
        const std::string body = wrap("");
        QCOMPARE(errorOf("<?xml version=\"1.0\"?>" + body), SvgTextureError::ForbiddenMarkup);
        QCOMPARE(errorOf("<!DOCTYPE svg>" + body), SvgTextureError::ForbiddenMarkup);
        QCOMPARE(errorOf("<!DOCTYPE svg [<!ENTITY a \"b\">]>" + body), SvgTextureError::ForbiddenMarkup);
        QCOMPARE(errorOf(wrap("<!-- hello -->")), SvgTextureError::ForbiddenMarkup);
        QCOMPARE(errorOf(wrap("<![CDATA[x]]>")), SvgTextureError::ForbiddenMarkup);
        QCOMPARE(errorOf(wrap("<?php echo 1 ?>")), SvgTextureError::ForbiddenMarkup);
        QCOMPARE(errorOf(wrap("<rect width=\"1&#49;\" height=\"1\"/>")), SvgTextureError::Entity);
        QCOMPARE(errorOf(wrap("&lt;")), SvgTextureError::Entity);
    }

    void aBillionLaughsDocumentIsRefused()
    {
        const std::string bomb = svgsamples::entityBomb();
        QVERIFY(errorOf(bomb) != SvgTextureError::Ok);
        QCOMPARE(errorOf(bomb), SvgTextureError::Entity);
    }

    void textBetweenElementsIsRefused()
    {
        QCOMPARE(errorOf(wrap("hello")), SvgTextureError::TextContent);
        QCOMPARE(errorOf(wrap("<g>hello</g>")), SvgTextureError::TextContent);
        QCOMPARE(errorOf("junk " + wrap("")), SvgTextureError::TextContent);
    }

    void nonAsciiAndControlCharactersAreRefused()
    {
        QCOMPARE(errorOf(wrap("<g id=\"caf\xC3\xA9\"/>")), SvgTextureError::BadCharacter);
        QCOMPARE(errorOf(wrap(std::string("<g/>") + '\0')), SvgTextureError::BadCharacter);
        QCOMPARE(errorOf(wrap(std::string("<g/>") + '\x1B')), SvgTextureError::BadCharacter);
        QCOMPARE(errorOf("\xEF\xBB\xBF" + wrap("")), SvgTextureError::BadCharacter);
    }

    void namespacesAndEditorMetadataAreRefused()
    {
        QCOMPARE(errorOf(wrap("<sodipodi:namedview/>")), SvgTextureError::Namespace);
        QCOMPARE(errorOf(wrap("<g inkscape:label=\"x\"/>")), SvgTextureError::Namespace);
        QCOMPARE(errorOf("<svg xmlns:xlink=\"http://www.w3.org/1999/xlink\" viewBox=\"0 0 1 1\"/>"), SvgTextureError::Namespace);
        QCOMPARE(errorOf("<svg xmlns=\"http://evil.example/\" viewBox=\"0 0 1 1\"/>"), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g data-x=\"1\"/>")), SvgTextureError::AttributeNotAllowed);
        QCOMPARE(errorOf(wrap("<g class=\"a\"/>")), SvgTextureError::AttributeNotAllowed);
        QCOMPARE(errorOf(wrap("<g style=\"fill:red\"/>")), SvgTextureError::AttributeNotAllowed);
    }

    void theRootMustBeAnSvgWithAViewBox()
    {
        QCOMPARE(errorOf("<g/>"), SvgTextureError::NotSvg);
        QCOMPARE(errorOf("<svg/>"), SvgTextureError::NotSvg);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 0 10\"/>"), SvgTextureError::BadValue);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 10 -10\"/>"), SvgTextureError::BadValue);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 10 10\"/>"), SvgTextureError::Ok);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 10 10\"/><svg viewBox=\"0 0 10 10\"/>"), SvgTextureError::Malformed);
    }

    void badlyFormedTagsAreRefused()
    {
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 1\">"), SvgTextureError::Malformed);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 1\"></g>"), SvgTextureError::Malformed);
        QCOMPARE(errorOf(wrap("<g>")), SvgTextureError::Malformed);
        QCOMPARE(errorOf(wrap("<rect width=1 height=\"1\"/>")), SvgTextureError::Malformed);
        QCOMPARE(errorOf(wrap("<rect width=\"1\"height=\"1\"/>")), SvgTextureError::Malformed);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\"")), SvgTextureError::Malformed);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\"/")), SvgTextureError::Malformed);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 1\"/>trailing"), SvgTextureError::TextContent);
        QCOMPARE(errorOf("<"), SvgTextureError::Malformed);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 <1\"/>"), SvgTextureError::Malformed);
    }

    void elementsOnlyGoWhereTheyMakeSense()
    {
        QCOMPARE(errorOf(wrap("<stop offset=\"0\" stop-color=\"#000\"/>")), SvgTextureError::ElementMisplaced);
        QCOMPARE(errorOf(wrap("<linearGradient id=\"a\"/>")), SvgTextureError::ElementMisplaced);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\"><g/></rect>")), SvgTextureError::ElementMisplaced);
        QCOMPARE(errorOf(wrap("<defs><rect width=\"1\" height=\"1\"/></defs>")), SvgTextureError::ElementMisplaced);
        QCOMPARE(errorOf(wrap("<g><defs/></g>")), SvgTextureError::ElementMisplaced);
        QCOMPARE(errorOf(wrap("<svg viewBox=\"0 0 1 1\"/>")), SvgTextureError::ElementMisplaced);
    }

    void repeatedAttributesAndIdsAreRefused()
    {
        QCOMPARE(errorOf(wrap("<rect width=\"1\" width=\"2\" height=\"1\"/>")), SvgTextureError::DuplicateAttribute);
        QCOMPARE(errorOf(wrap("<g id=\"a\"/><g id=\"a\"/>")), SvgTextureError::UnknownReference);
    }

    void colourOnlyTakesTheListedForms()
    {
        for (const char *colour : {"red", "rgb(1,2,3)", "currentColor", "#12", "#12345", "#gggggg", "transparent", "#ff00ff00", "hsl(1,2%,3%)", ""}) {
            const std::string svg = svgsamples::rectFilled(colour);
            QVERIFY2(errorOf(svg) == SvgTextureError::BadValue, colour);
        }
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" fill=\"#ABC\"/>")), SvgTextureError::Ok);
        QCOMPARE(errorOf(wrap("<defs><linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"none\"/></linearGradient></defs>")), SvgTextureError::BadValue);
    }

    void aGradientReferenceMustFindAGradient()
    {
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" fill=\"url(#nope)\"/>")), SvgTextureError::UnknownReference);
        QCOMPARE(errorOf(wrap("<g id=\"a\"/><rect width=\"1\" height=\"1\" fill=\"url(#a)\"/>")), SvgTextureError::UnknownReference);
        QCOMPARE(errorOf(wrap("<rect width=\"1\" height=\"1\" fill=\"url(#g)\"/><defs><linearGradient id=\"g\"/></defs>")), SvgTextureError::Ok);
    }

    void numbersFollowTheStrictGrammar()
    {
        for (const char *number : {"inf", "nan", "NaN", "Infinity", "0x10", "1e", "1e999", "1e7", "--1", "1..2", ".", "+", "1,5", "1 2", "", "12345678901234567890123456"}) {
            const std::string svg = svgsamples::rectAt(number);
            QVERIFY2(errorOf(svg) == SvgTextureError::BadValue, number);
        }
        for (const char *number : {"0", "-1", "+1", ".5", "5.", "1e2", "-1.5E-3", "1000000"}) {
            const std::string svg = svgsamples::rectAt(number);
            QVERIFY2(errorOf(svg) == SvgTextureError::Ok, number);
        }
        QCOMPARE(errorOf(wrap("<rect width=\"-1\" height=\"1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<rect width=\"1px\" height=\"1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<rect width=\"1%\" height=\"1\"/>")), SvgTextureError::BadValue);
    }

    void opacitiesAndWordsAreBounded()
    {
        QCOMPARE(errorOf(wrap("<g opacity=\"1.5\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g opacity=\"-0.1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g stroke-width=\"1001\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g fill-rule=\"nonsense\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g stroke-linecap=\"x\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g stroke-linejoin=\"x\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 1\" preserveAspectRatio=\"xMinYMin\"/>"), SvgTextureError::BadValue);
        QCOMPARE(errorOf("<svg viewBox=\"0 0 1 1\" version=\"2.0\"/>"), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<defs><linearGradient id=\"g\" spreadMethod=\"x\"/></defs>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<defs><linearGradient id=\"g\"><stop offset=\"2\" stop-color=\"#000\"/></linearGradient></defs>")), SvgTextureError::BadValue);
    }

    void transformsAreAShortListOfKnownFunctions()
    {
        QCOMPARE(errorOf(wrap("<g transform=\"matrix(1 0 0 1 0 0)\"/>")), SvgTextureError::Ok);
        QCOMPARE(errorOf(wrap("<g transform=\"skewX(10) skewY(5)\"/>")), SvgTextureError::Ok);
        QCOMPARE(errorOf(wrap("<g transform=\"matrix(1 0 0 1 0)\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g transform=\"scale()\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g transform=\"rotate(1 2)\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g transform=\"evil(1)\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g transform=\"translate(1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g transform=\"\"/>")), SvgTextureError::BadValue);
        std::string many;
        for (int i = 0; i < 9; ++i)
            many += "scale(1) ";
        QCOMPARE(errorOf(wrap("<g transform=\"" + many + "\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<g transform=\"" + std::string(300, ' ') + "scale(1)\"/>")), SvgTextureError::BadValue);
    }

    void pointsNeedPairsOfNumbers()
    {
        QCOMPARE(errorOf(wrap("<polygon points=\"1 2 3\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<polygon points=\"\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<polygon points=\"1,2,\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<polygon points=\"1,2 3,x\"/>")), SvgTextureError::BadValue);
    }

    void pathDataHasNoArcsAndKeepsItsArity()
    {
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 A5 5 0 0 1 10 10\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 a5 5 0 0 1 10 10\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"L0 0\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 L1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 C1 2 3 4 5\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 Z 1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 L\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0, L1 1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0,0 L1,\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M 0 0 X 1 1\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 L1 1 2 2 3\"/>")), SvgTextureError::BadValue);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 L1 1 2 2 3 3 4 4\"/>")), SvgTextureError::Ok);
        QCOMPARE(errorOf(wrap("<path d=\"M10-5L1.5.5z\"/>")), SvgTextureError::Ok);
    }

    void tooDeepTooManyElementsAndTooManyNumbersAreRefused()
    {
        std::string deep;
        for (std::size_t i = 0; i < MaxSvgDepth; ++i) // svg is level 1, so this makes MaxSvgDepth + 1 levels
            deep += "<g>";
        for (std::size_t i = 0; i < MaxSvgDepth; ++i)
            deep += "</g>";
        QCOMPARE(errorOf(wrap(deep)), SvgTextureError::TooDeep);

        std::string shallow;
        for (std::size_t i = 0; i + 1 < MaxSvgDepth; ++i)
            shallow += "<g>";
        for (std::size_t i = 0; i + 1 < MaxSvgDepth; ++i)
            shallow += "</g>";
        QCOMPARE(errorOf(wrap(shallow)), SvgTextureError::Ok);

        std::string many;
        for (std::size_t i = 0; i < MaxSvgElements; ++i)
            many += "<g/>";
        QCOMPARE(errorOf(wrap(many)), SvgTextureError::TooManyElements);

        // 12000 numbers fit in one attribute (24 KB), so three paths go past the 30000 of the whole texture.
        std::string path = "M0 0 L";
        for (std::size_t i = 0; i < 12000; ++i)
            path += "1 ";
        const std::string onePath = "<path d=\"" + path + "\"/>";
        QCOMPARE(errorOf(wrap(onePath + onePath)), SvgTextureError::Ok);
        QCOMPARE(errorOf(wrap(onePath + onePath + onePath)), SvgTextureError::TooManyNumbers);
        QCOMPARE(errorOf(wrap("<path d=\"M0 0 L" + std::string(MaxSvgAttributeBytes, ' ') + "\"/>")), SvgTextureError::TooBig);
    }

    void everyErrorHasAShortTextThatCarriesNothingOfTheTexture()
    {
        for (int e = 0; e <= static_cast<int>(SvgTextureError::TooManyNumbers); ++e) {
            const std::string text = svgTextureErrorText(static_cast<SvgTextureError>(e));
            QVERIFY(!text.empty());
            QVERIFY(text.size() < 100);
        }
    }
};

QTEST_APPLESS_MAIN(TestSvgTexture)
#include "test_svgtexture.moc"
